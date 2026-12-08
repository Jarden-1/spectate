#include "ratcast/session/media_session.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <mutex>
#include <string>
#include <tuple>
#include <unordered_set>
#include <utility>
#include <vector>

#include "media_session_sealing.h"
#include "media_session_stream.h"
#include "session/sframe.h"
#include "wire/control_codec.h"
#include "wire/frame_codec.h"
#include "wire/message.h"

#include "librats/util/logger.h"

namespace ratcast {

using media_session_detail::bitrate_text;
using media_session_detail::kNumberMask;
using media_session_detail::kSlotShift;
using media_session_detail::live_tag;
using media_session_detail::log_notes;
using media_session_detail::notify;

namespace {

using namespace std::chrono_literals;

/// A stalled viewer may have reconnected to the fixed forwarder without
/// reconnecting to the sender. Coalesce route refreshes across its viewers.
constexpr Duration kForwardRefreshInterval = 2s;

}  // namespace

size_t MediaSession::StreamKeyHash::operator()(const StreamKey& key) const noexcept {
    return PeerId::Hash{}(key.peer) ^ (size_t{key.stream} * 0x9E3779B97F4A7C15ull);
}

MediaSession::MediaSession(MediaNetwork& network, Clock& clock, SessionHandlers handlers,
                           SessionConfig config)
    : network_(network),
      clock_(clock),
      handlers_(std::move(handlers)),
      config_(config),
      chat_(config.chat_kept),
      capture_clock_(config.capture_clock ? *config.capture_clock : clock),
      sealing_(std::make_unique<Sealing>()) {
    if (config_.seal) sealing_->current = sealing_->make(clock_.now());
}

MediaSession::~MediaSession() = default;

// ── Lookups ─────────────────────────────────────────────────────────────────

std::shared_ptr<MediaSession::OutgoingStream> MediaSession::find_outgoing(StreamId stream) const {
    std::shared_lock lock(mutex_);
    const auto it = outgoing_.find(stream);
    return it == outgoing_.end() ? nullptr : it->second;
}

std::shared_ptr<MediaSession::IncomingStream> MediaSession::find_incoming(const PeerId& peer,
                                                                          StreamId stream) const {
    std::shared_lock lock(mutex_);
    const auto it = incoming_.find(StreamKey{peer, stream});
    return it == incoming_.end() ? nullptr : it->second;
}

std::shared_ptr<MediaSession::PeerState> MediaSession::peer_state(const PeerId& peer) {
    {
        std::shared_lock lock(mutex_);
        if (const auto it = peers_.find(peer); it != peers_.end()) return it->second;
    }
    // A message can overtake the connection event that announces its peer.
    std::unique_lock lock(mutex_);
    auto& state = peers_[peer];
    if (!state) state = std::make_shared<PeerState>(peer);
    return state;
}

std::shared_ptr<MediaSession::PeerState> MediaSession::find_peer(const PeerId& peer) const {
    std::shared_lock lock(mutex_);
    const auto it = peers_.find(peer);
    return it == peers_.end() ? nullptr : it->second;
}

std::vector<std::pair<StreamId, std::shared_ptr<MediaSession::OutgoingStream>>>
MediaSession::outgoing_streams() const {
    std::shared_lock lock(mutex_);
    return {outgoing_.begin(), outgoing_.end()};
}

uint16_t MediaSession::take_slot() {
    const uint16_t slot = next_slot_;
    if (++next_slot_ == 0) next_slot_ = 1;
    return slot;
}

MediaSession::Forwarders MediaSession::forwarders() const {
    std::shared_lock lock(mutex_);
    Forwarders forwarders;
    for (const auto& [id, state] : peers_) {
        if (state->is_forwarder()) forwarders.push_back(state);
    }
    return forwarders;
}

std::vector<PeerId> MediaSession::connected_peers() const {
    std::shared_lock lock(mutex_);
    std::vector<PeerId> peers;
    peers.reserve(peers_.size());
    for (const auto& [id, state] : peers_) peers.push_back(id);
    return peers;
}

FrameTracker::Config MediaSession::tracker_config(const StreamDescription& description) const {
    return FrameTracker::Config{
        .patience = description.lifetime,
        .keyframe_retry = config_.keyframe_retry,
        .max_pending = config_.max_pending_frames,
        .in_order = description.kind() == MediaKind::Video,
    };
}

// ── Streams this node sends ─────────────────────────────────────────────────

Result<void> MediaSession::add_stream(const StreamDescription& description,
                                      std::optional<BitrateLimits> bitrate) {
    if (!is_valid(description) || (bitrate && !is_valid(*bitrate))) {
        return fail(Errc::InvalidArgument);
    }

    std::vector<PeerId> peers;
    {
        std::unique_lock lock(mutex_);
        if (outgoing_.contains(description.id)) return fail(Errc::InvalidArgument);
        outgoing_.emplace(description.id,
                          std::make_shared<OutgoingStream>(description, bitrate, take_slot()));
        // Taken under the same lock as the insertion: a peer connecting
        // concurrently is either listed here or sees the stream itself.
        for (const auto& [id, state] : peers_) peers.push_back(id);
    }

    const Buffer announce = wire::encode_control(wire::Announce{description});
    for (const PeerId& peer : peers) network_.send_reliable(peer, announce);
    return {};
}

Result<void> MediaSession::update_stream(const StreamDescription& description,
                                         std::optional<BitrateLimits> bitrate) {
    if (!is_valid(description) || (bitrate && !is_valid(*bitrate)))
        return fail(Errc::InvalidArgument);
    const std::shared_ptr<OutgoingStream> stream = find_outgoing(description.id);
    if (!stream) return fail(Errc::InvalidArgument);
    std::optional<uint32_t> target;
    {
        std::lock_guard lock(stream->mutex);
        if (bitrate && !stream->rate) return fail(Errc::InvalidArgument);
        stream->description = description;
        if (bitrate) target = stream->rate->set_limits(*bitrate);
    }
    if (target) notify(handlers_.bitrate_changed, description.id, *target);

    const Buffer announce = wire::encode_control(wire::Announce{description});
    for (const PeerId& peer : connected_peers()) network_.send_reliable(peer, announce);
    return {};
}

void MediaSession::remove_stream(StreamId stream) {
    std::vector<PeerId> peers;
    {
        std::unique_lock lock(mutex_);
        if (outgoing_.erase(stream) == 0) return;
        for (const auto& [id, state] : peers_) peers.push_back(id);
    }
    const Buffer withdraw = wire::encode_control(wire::Withdraw{stream});
    for (const PeerId& peer : peers) network_.send_reliable(peer, withdraw);
}

Result<void> MediaSession::send_frame(StreamId stream_id, FrameInfo info, MutableBuffer payload) {
    const std::shared_ptr<OutgoingStream> stream = find_outgoing(stream_id);
    if (!stream) return fail(Errc::InvalidArgument);
    info.stream = stream_id;
    if (!wire::is_encodable(info)) return fail(Errc::InvalidArgument);
    // With room for a relay to pass it on, sealed.
    if (wire::frame_header_size(info) + payload.size() + wire::kRelayedFrameOverhead +
            (config_.seal ? sframe::kMaxOverhead : 0) >
        network_.max_live_message()) {
        return fail(Errc::InvalidArgument);
    }

    const Timestamp now = clock_.now();
    bool ask = false;
    {
        std::lock_guard lock(stream->mutex);
        OutgoingStream& s = *stream;
        if (s.last_number && info.number <= *s.last_number) return fail(Errc::InvalidArgument);
        s.last_number = info.number;

        s.stats.frames += 1;
        if (info.keyframe) {
            s.stats.keyframes += 1;
            s.last_keyframe_sent = now;
            s.keyframe_wanted = false;
        }
        const Copy* only = nullptr;
        if (config_.window_forwarder && !config_.prefer_direct_window &&
            s.description.label == "window") {
            const auto server = std::ranges::find_if(s.fanout.copies, [&](const Copy& copy) {
                return copy.direct() && copy.peer->is_forwarder() &&
                       s.passed_on_by(*copy.peer) != 0 && config_.window_forwarder(copy.peer->id);
            });
            if (server == s.fanout.copies.end()) return {};
            only = &*server;
        }
        // What became of a frame that stands alone changes nothing.
        const uint64_t tag = s.stands_alone() ? 0 : live_tag(s.slot, info.number);
        // Encoded on first use — sealed behind its header, which is left to
        // read — once for every subscriber, never when none can use it.
        const Result<bool> want_keyframe = s.fanout.send(
            network_, info, s.description.kind(), s.description.lifetime, tag, now,
            [&]() -> Result<Buffer> {
                if (!config_.seal) return wire::encode_frame(info, std::move(payload));
                std::array<uint8_t, wire::kMaxFrameHeaderSize> header;
                const std::span metadata(header.data(), wire::frame_header_size(info));
                wire::write_frame_header(info, /*sealed=*/true, metadata);
                const auto [key, ctr] = sealing_->take(now);
                return wire::encode_frame(info, key.seal(ctr, metadata, payload.bytes()),
                                          /*sealed=*/true);
            },
            only);
        if (!want_keyframe) return fail(want_keyframe.error());
        ask = *want_keyframe && ask_keyframe(s, now);
    }
    if (ask) notify(handlers_.keyframe_needed, stream_id);
    return {};
}

// Whether to tell the encoder now. Within min_keyframe_interval of the last
// keyframe asked for or sent, the request is held for tick() instead.
bool MediaSession::ask_keyframe(OutgoingStream& stream, Timestamp now) {
    const std::optional<Timestamp> since =
        std::max(stream.last_keyframe_asked, stream.last_keyframe_sent);
    if (since && now - *since < config_.min_keyframe_interval) {
        stream.keyframe_wanted = true;
        return false;
    }
    stream.keyframe_wanted = false;
    stream.last_keyframe_asked = now;
    stream.stats.keyframes_asked += 1;
    return true;
}

std::optional<uint64_t> MediaSession::uplink_capacity() const {
    std::lock_guard lock(uplink_mutex_);
    return uplink_.capacity();
}

MediaSession::Copies MediaSession::copies() const {
    std::vector<std::shared_ptr<OutgoingStream>> streams;
    std::vector<std::shared_ptr<IncomingStream>> relayed;
    {
        std::shared_lock lock(mutex_);
        for (const auto& [id, stream] : outgoing_) streams.push_back(stream);
        for (const auto& [key, stream] : incoming_) {
            if (stream->relay_slot.load(std::memory_order_relaxed) != 0) relayed.push_back(stream);
        }
    }
    Copies copies;
    const auto add = [&](const Fanout& fanout, double most) {
        for (const Copy& copy : fanout.copies) {
            if (!copy.direct()) continue;  // through another's uplink
            copies.weight += most;
            copies.paths[copy.peer->id] += most;
        }
    };
    for (const auto& stream : streams) {
        std::lock_guard lock(stream->mutex);
        if (stream->rate) add(stream->fanout, stream->rate->limits().max);
    }
    for (const auto& stream : relayed) {
        std::lock_guard lock(stream->mutex);
        add(stream->relayed, stream->relayed_most);
    }
    return copies;
}

std::optional<double> MediaSession::Copies::per_most(std::optional<uint64_t> uplink) const {
    if (!uplink || weight <= 0 || paths.size() < 2) return std::nullopt;
    return double(*uplink) * SharedUplink::kCopies / weight;
}

std::vector<PeerId> MediaSession::viewers(StreamId stream_id) const {
    std::vector<PeerId> viewers;
    const std::shared_ptr<OutgoingStream> stream = find_outgoing(stream_id);
    if (!stream) return viewers;
    std::lock_guard lock(stream->mutex);
    for (const Copy& copy : stream->fanout.copies) {
        if (!copy.peer->is_forwarder()) viewers.push_back(copy.peer->id);
    }
    return viewers;
}

std::optional<OutgoingStreamStats> MediaSession::outgoing_stats(StreamId stream_id) const {
    const std::shared_ptr<OutgoingStream> stream = find_outgoing(stream_id);
    if (!stream) return std::nullopt;
    std::lock_guard lock(stream->mutex);
    OutgoingStreamStats stats = stream->stats;
    const Fanout& fanout = stream->fanout;
    // Relay path reports normally arrive during the transport's path sampling.
    // Stop using a congestion observation if the relay goes quiet.
    const auto recent = clock_.now() - std::chrono::milliseconds(1500);
    for (const Copy& copy : fanout.copies) {
        if (copy.peer->is_forwarder()) continue;
        const bool relay_congested = copy.relay_congestion && *copy.relay_congestion >= recent;
        stats.viewer_paths.push_back({.next_hop = copy.relay ? copy.relay->id : copy.peer->id,
                                      .relay_congested = relay_congested});
    }
    stats.subscribers = stats.viewer_paths.size();
    stats.relayed = static_cast<size_t>(
        std::ranges::count_if(fanout.copies, [](const Copy& copy) { return !copy.direct(); }));
    stats.messages = fanout.messages;
    stats.bytes = fanout.bytes;
    stats.awaiting_keyframe = fanout.awaiting_keyframe;
    stats.backpressure_drops = fanout.held_back;
    if (stream->rate) stats.bitrate = stream->rate->target();
    return stats;
}

// ── Streams peers send ──────────────────────────────────────────────────────

Result<void> MediaSession::subscribe(const PeerId& peer, StreamId stream_id) {
    const std::shared_ptr<IncomingStream> stream = find_incoming(peer, stream_id);
    if (!stream) return fail(Errc::InvalidArgument);
    {
        std::lock_guard lock(stream->mutex);
        if (stream->subscribed) return {};
        stream->subscribed = true;
        stream->tracker.reset(clock_.now());
        stream->freezes = {};
    }
    network_.send_reliable(peer, wire::encode_control(wire::Subscribe{stream_id}));
    return {};
}

void MediaSession::unsubscribe(const PeerId& peer, StreamId stream_id) {
    const std::shared_ptr<IncomingStream> stream = find_incoming(peer, stream_id);
    if (!stream) return;
    {
        std::lock_guard lock(stream->mutex);
        if (!stream->subscribed) return;
        stream->subscribed = false;
        stream->tracker.reset(clock_.now());  // let go of frames held for it
        stream->relayed.copies.clear();       // its sender hands them on, hearing of it
    }
    network_.send_reliable(peer, wire::encode_control(wire::Unsubscribe{stream_id}));
}

void MediaSession::request_keyframe(const PeerId& peer, StreamId stream_id) {
    const std::shared_ptr<IncomingStream> stream = find_incoming(peer, stream_id);
    if (!stream) return;
    {
        std::lock_guard lock(stream->mutex);
        if (!stream->subscribed) return;
        stream->tracker.invalidate(clock_.now());  // tick() repeats the request until one comes
    }
    network_.send_reliable(peer, wire::encode_control(wire::KeyframeRequest{stream_id}));
}

std::optional<IncomingStreamStats> MediaSession::incoming_stats(const PeerId& peer,
                                                                StreamId stream_id) const {
    const std::shared_ptr<IncomingStream> stream = find_incoming(peer, stream_id);
    if (!stream) return std::nullopt;
    std::lock_guard lock(stream->mutex);
    const Fanout& relayed = stream->relayed;
    return IncomingStreamStats{
        .subscribed = stream->subscribed,
        .bytes = stream->bytes,
        .frames = stream->tracker.stats(),
        .relaying_to = relayed.copies.size(),
        .relayed_messages = relayed.messages,
        .relayed_bytes = relayed.bytes,
        .relay_held_back = relayed.held_back,
        .opened = stream->opened,
        .unopened = stream->unopened,
    };
}

std::vector<OfferedStream> MediaSession::offered() const {
    std::vector<std::pair<PeerId, std::shared_ptr<IncomingStream>>> streams;
    {
        std::shared_lock lock(mutex_);
        streams.reserve(incoming_.size());
        for (const auto& [key, stream] : incoming_) streams.emplace_back(key.peer, stream);
    }
    std::vector<OfferedStream> offered;
    offered.reserve(streams.size());
    for (const auto& [peer, stream] : streams) {
        std::lock_guard lock(stream->mutex);
        offered.push_back({peer, stream->description});
    }
    std::ranges::sort(offered, [](const OfferedStream& a, const OfferedStream& b) {
        return a.peer < b.peer || (a.peer == b.peer && a.description.id < b.description.id);
    });
    return offered;
}

// ── Network events ──────────────────────────────────────────────────────────

void MediaSession::on_peer_connected(const PeerId& peer) {
    {
        std::unique_lock lock(mutex_);
        auto& state = peers_[peer];
        if (!state) state = std::make_shared<PeerState>(peer);
    }
    announce_all(peer);
}

void MediaSession::on_peer_rerouted(const PeerId& peer) {
    announce_all(peer);
    give_key(peer, /*again=*/true);
    std::vector<std::pair<StreamId, std::shared_ptr<IncomingStream>>> streams;
    {
        std::shared_lock lock(mutex_);
        for (const auto& [key, stream] : incoming_) {
            if (key.peer == peer) streams.emplace_back(key.stream, stream);
        }
    }
    // A subscription the peer has already is no news to it.
    for (const auto& [id, stream] : streams) {
        std::unique_lock lock(stream->mutex);
        const bool subscribed = stream->subscribed;
        lock.unlock();
        if (subscribed) network_.send_reliable(peer, wire::encode_control(wire::Subscribe{id}));
    }
    // What the peer passes on of this node's streams.
    if (const std::shared_ptr<PeerState> relay = find_peer(peer)) {
        for (const auto& [id, stream] : outgoing_streams()) {
            std::unique_lock lock(stream->mutex);
            const auto& copies = stream->fanout.copies;
            if (std::ranges::none_of(copies, [&](const Copy& c) { return c.relay == relay; })) {
                continue;
            }
            const Buffer forward = stream->forward_message(*relay);
            lock.unlock();
            network_.send_reliable(peer, forward);
        }
    }
    // What this node needs of the peer's share, and the delay the peer's
    // viewers play this node's at.
    if (const std::shared_ptr<PeerState> state = find_peer(peer)) {
        std::lock_guard lock(state->in_step_mutex);
        if (state->in_step) {
            state->in_step->told.reset();
            tell_need(*state);
        }
    }
    if (config_.prefer_direct_window) arrange_all();
    std::lock_guard lock(viewers_mutex_);
    if (viewers_.plays(peer) && viewers_.delay()) tell_delay({peer});
}

void MediaSession::announce_all(const PeerId& peer) {
    std::vector<std::shared_ptr<OutgoingStream>> streams;
    {
        std::shared_lock lock(mutex_);
        streams.reserve(outgoing_.size());
        for (const auto& [id, stream] : outgoing_) streams.push_back(stream);
    }
    for (const auto& stream : streams) {
        std::unique_lock lock(stream->mutex);
        wire::Announce announce{stream->description};
        lock.unlock();
        network_.send_reliable(peer, wire::encode_control(announce));
    }
    if (const std::optional<uint64_t> uplink = uplink_capacity()) {
        network_.send_reliable(peer, wire::encode_control(wire::Uplink{uplink}));
    }
    if (config_.forwarder) network_.send_reliable(peer, wire::encode_control(wire::Forwarder{}));
    {
        std::lock_guard lock(presence_mutex_);
        if (presence_) {
            network_.send_reliable(peer, wire::encode_control(wire::PresenceUpdate{*presence_}));
        }
    }
    // Asked of a server too, which does not answer: who is one may not be
    // known yet.
    if (!config_.forwarder) network_.send_reliable(peer, wire::encode_control(wire::ChatAsk{}));
}

bool MediaSession::entitled(const PeerId& peer) const {
    const std::shared_ptr<PeerState> state = find_peer(peer);
    if (state && state->is_forwarder()) return false;
    return !config_.entitled || config_.entitled(peer);
}

void MediaSession::on_peer_disconnected(const PeerId& peer) {
    std::vector<std::pair<StreamId, std::shared_ptr<OutgoingStream>>> streams;
    std::vector<std::shared_ptr<IncomingStream>> relayed;
    std::vector<StreamId> withdrawn;
    {
        std::unique_lock lock(mutex_);
        peers_.erase(peer);
        presences_.erase(peer);
        for (auto it = incoming_.begin(); it != incoming_.end();) {
            if (it->first.peer == peer) {
                withdrawn.push_back(it->first.stream);
                it = incoming_.erase(it);
            } else {
                if (it->second->relay_slot.load(std::memory_order_relaxed) != 0)
                    relayed.push_back(it->second);
                ++it;
            }
        }
        for (const auto& [id, stream] : outgoing_) streams.emplace_back(id, stream);
    }
    // Nothing more to pass on to it; its sender hands it on, hearing of it.
    for (const auto& stream : relayed) {
        std::lock_guard lock(stream->mutex);
        std::erase_if(stream->relayed.copies,
                      [&](const Copy& copy) { return copy.peer->id == peer; });
    }
    {
        std::lock_guard lock(uplink_mutex_);
        uplink_.forget(peer);
        ceilings_.erase(peer);  // the network forgot it too
    }
    rekey_without(peer, clock_.now());
    {
        std::lock_guard lock(viewers_mutex_);
        if (viewers_.need(peer, std::nullopt, clock_.now())) tell_delay(viewers_.viewers());
    }
    for (const auto& [id, stream] : streams) drop_subscriber(id, *stream, peer);
    for (StreamId stream : withdrawn) notify(handlers_.stream_withdrawn, peer, stream);
}

void MediaSession::on_peer_writable(const PeerId& peer) {
    std::shared_lock lock(mutex_);
    if (const auto it = peers_.find(peer); it != peers_.end()) {
        it->second->blocked.store(false, std::memory_order_release);
    }
}

void MediaSession::on_peer_path(const PeerId& peer, const PathStats& sample) {
    const Timestamp now = clock_.now();
    std::shared_ptr<PeerState> state;
    std::vector<std::pair<StreamId, std::shared_ptr<OutgoingStream>>> streams;
    std::vector<std::pair<StreamKey, std::shared_ptr<IncomingStream>>> relayed;
    {
        std::shared_lock lock(mutex_);
        const auto it = peers_.find(peer);
        if (it == peers_.end()) return;
        state = it->second;
        for (const auto& [id, stream] : outgoing_) streams.emplace_back(id, stream);
        for (const auto& [key, stream] : incoming_) {
            if (stream->relay_slot.load(std::memory_order_relaxed) != 0)
                relayed.emplace_back(key, stream);
        }
    }
    state->rtt_us.store(sample.srtt_us, std::memory_order_relaxed);
    PathSignal signal;
    {
        std::lock_guard lock(state->path_mutex);
        signal = state->path.update(sample, now);
    }
    state->least_rtt_us.store(static_cast<uint32_t>((signal.rtt - signal.queue_rise).count()),
                              std::memory_order_relaxed);

    // The rate-controlled streams sent to the peer share its path, each in
    // proportion to the most it may take: this node's own, and those it
    // passes on.
    double most = 0;
    bool overused = false;
    std::erase_if(streams, [&](const auto& entry) {
        std::lock_guard lock(entry.second->mutex);
        OutgoingStream& s = *entry.second;
        const Copy* subscriber = s.rate ? s.direct_subscriber_of(peer) : nullptr;
        if (!subscriber) return true;
        most += s.rate->limits().max;
        overused = overused || subscriber->backpressured || s.rate->overused(signal);
        return false;
    });
    std::erase_if(relayed, [&](const auto& entry) {
        std::lock_guard lock(entry.second->mutex);
        IncomingStream& s = *entry.second;
        const Copy* copy = s.relayed_most > 0 ? s.relayed.find(peer) : nullptr;
        if (!copy) return true;
        most += s.relayed_most;
        overused = overused || copy->backpressured || overuses(signal, s.description.lifetime);
        return false;
    });
    if (streams.empty() && relayed.empty()) return;

    // And every path that carries copies goes through this node's uplink.
    Copies all = copies();
    std::optional<uint64_t> uplink;
    bool found = false;
    bool news = false;
    {
        std::lock_guard lock(uplink_mutex_);
        const std::optional<uint64_t> before = uplink_.capacity();
        found = uplink_.update(peer, signal, overused, all.paths.size(), now);
        uplink = uplink_.capacity();
        news = found || (before && !uplink);
    }
    // The peers choosing relays hear of it; and copies through it go through
    // relays where they can.
    if (news) tell_uplink(uplink);
    if (found || (news && config_.prefer_direct_window)) {
        arrange_all();
        all = copies();
    }
    const std::optional<double> per_most = all.per_most(uplink);
    if (found && per_most) limit_to_uplink(*per_most);
    pace_to_uplink(all, uplink);
    for (const auto& [id, stream] : streams) {
        std::optional<uint32_t> bitrate;
        std::vector<std::string> notes;
        {
            std::lock_guard lock(stream->mutex);
            OutgoingStream& s = *stream;
            // Gone since, or unsubscribed: the others' parts stay as they were.
            Copy* subscriber = s.rate ? s.direct_subscriber_of(peer) : nullptr;
            if (!subscriber) continue;
            const double max = s.rate->limits().max;
            std::optional<uint64_t> part;
            if (per_most) part = static_cast<uint64_t>(*per_most * max);
            bitrate = s.follow(*subscriber, share_of(signal, max / most), part, now);
            notes.swap(s.notes);
        }
        log_notes(notes);
        if (bitrate) notify(handlers_.bitrate_changed, id, *bitrate);
    }
    // What this node passes on is rate-controlled where it is sent from: its
    // sender hears what the path says, of the stream's part of it.
    for (const auto& [key, stream] : relayed) {
        wire::RelayedPath report{.stream = key.stream, .viewer = peer};
        {
            std::lock_guard lock(stream->mutex);
            IncomingStream& s = *stream;
            Copy* copy = s.relayed.find(peer);
            if (!copy) continue;
            report.signal = share_of(signal, s.relayed_most / most);
            report.backpressured = std::exchange(copy->backpressured, false);
            if (per_most) {
                const auto part = static_cast<uint64_t>(*per_most * s.relayed_most);
                report.signal.capacity = std::min(report.signal.capacity.value_or(part), part);
            }
            if (config_.forwarder && config_.forwarding_budget_bps && all.weight > 0) {
                report.forwarding_budget = static_cast<uint64_t>(
                    double(config_.forwarding_budget_bps) * s.relayed_most / all.weight);
            }
        }
        network_.send_reliable(key.peer, wire::encode_control(report));
    }
}

void MediaSession::on_live_outcome(const PeerId& peer, uint64_t tag, bool delivered) {
    const auto slot = static_cast<uint16_t>(tag >> kSlotShift);
    const FrameNumber number = (tag & kNumberMask) - 1;
    StreamId id = 0;
    std::shared_ptr<OutgoingStream> stream;
    std::shared_ptr<IncomingStream> relayed;
    PeerId origin;
    {
        std::shared_lock lock(mutex_);
        const auto it = std::ranges::find_if(
            outgoing_, [&](const auto& entry) { return entry.second->slot == slot; });
        if (it != outgoing_.end()) {
            id = it->first;
            stream = it->second;
        } else {
            const auto passed = std::ranges::find_if(incoming_, [&](const auto& entry) {
                return entry.second->relay_slot.load(std::memory_order_relaxed) == slot;
            });
            if (passed == incoming_.end()) return;  // gone since
            origin = passed->first.peer;
            id = passed->first.stream;
            relayed = passed->second;
        }
    }
    if (relayed) {
        std::lock_guard lock(relayed->mutex);
        Copy* copy = relayed->relayed.find(peer);
        if (copy && relayed->relayed.settle(*copy, number, delivered)) {
            ask_keyframe_for_relayed(origin, id, *relayed, clock_.now());
        }
        return;
    }

    bool ask = false;
    {
        std::lock_guard lock(stream->mutex);
        OutgoingStream& s = *stream;
        Copy* subscriber = s.subscriber_of(peer);
        if (!subscriber) return;
        // Sooner than the receiver could say: it would ask only once a frame
        // after it arrived, a round trip later.
        ask = s.fanout.settle(*subscriber, number, delivered) && ask_keyframe(s, clock_.now());
    }
    if (ask) notify(handlers_.keyframe_needed, id);
}

void MediaSession::on_subscribe(const PeerId& peer, StreamId stream_id) {
    const std::shared_ptr<OutgoingStream> stream = find_outgoing(stream_id);
    if (!stream) return;  // withdrawn while the request was in flight
    std::shared_ptr<PeerState> state = peer_state(peer);
    give_key(peer);  // before its first frame

    bool ask = false;
    {
        std::lock_guard lock(stream->mutex);
        if (stream->subscriber_of(peer)) return;
        stream->fanout.copies.emplace_back(std::move(state));
    }
    // One more copy through an uplink known to be full: through a relay where
    // it is short, and down to fit before its keyframe is made, which would
    // otherwise be the one to overfill it.
    arrange(*stream);
    if (stream->rate) {
        if (const std::optional<double> per_most = copies().per_most(uplink_capacity()))
            limit_to_uplink(*per_most);
    }
    {
        std::lock_guard lock(stream->mutex);
        ask = !stream->stands_alone() && stream->subscriber_of(peer) &&
              ask_keyframe(*stream, clock_.now());
    }
    if (ask) notify(handlers_.keyframe_needed, stream_id);
}

void MediaSession::pace_to_uplink(const Copies& all, std::optional<uint64_t> uplink) {
    // A ceiling is told again only when it moved by more than this: every path
    // samples ten times a second, and the uplink and its parts seldom change.
    constexpr double kWorthTelling = 0.05;
    std::vector<std::pair<PeerId, uint64_t>> told;
    {
        std::lock_guard lock(uplink_mutex_);
        for (auto it = ceilings_.begin(); it != ceilings_.end();) {
            if (all.per_most(uplink) && all.paths.contains(it->first)) {
                ++it;
                continue;
            }
            told.emplace_back(it->first, 0);
            it = ceilings_.erase(it);
        }
        if (all.per_most(uplink)) {
            for (const auto& [id, weight] : all.paths) {
                const auto ceiling = static_cast<uint64_t>(double(*uplink) * weight / all.weight);
                uint64_t& was = ceilings_[id];
                if (was != 0 &&
                    std::abs(double(ceiling) - double(was)) <= double(was) * kWorthTelling)
                    continue;
                was = ceiling;
                told.emplace_back(id, ceiling);
            }
        }
    }
    for (const auto& [id, ceiling] : told) network_.set_send_ceiling(id, ceiling);
}

void MediaSession::limit_to_uplink(double per_most) {
    std::vector<std::pair<StreamId, std::shared_ptr<OutgoingStream>>> streams;
    {
        std::shared_lock lock(mutex_);
        for (const auto& [id, stream] : outgoing_) streams.emplace_back(id, stream);
    }
    for (const auto& [id, stream] : streams) {
        std::optional<uint32_t> bitrate;
        std::vector<std::string> notes;
        {
            std::lock_guard lock(stream->mutex);
            OutgoingStream& s = *stream;
            if (!s.rate || s.fanout.copies.empty()) continue;
            const uint32_t before = s.rate->target();
            const auto part = static_cast<uint64_t>(per_most * s.rate->limits().max);
            bitrate = s.count(s.rate->limit(part), before, clock_.now(), [&] {
                return "the uplink is full, its part of it " + bitrate_text(double(part));
            });
            notes.swap(s.notes);
        }
        log_notes(notes);
        if (bitrate) notify(handlers_.bitrate_changed, id, *bitrate);
    }
}

void MediaSession::on_unsubscribe(const PeerId& peer, StreamId stream_id) {
    if (const std::shared_ptr<OutgoingStream> stream = find_outgoing(stream_id))
        drop_subscriber(stream_id, *stream, peer);
}

void MediaSession::drop_subscriber(StreamId id, OutgoingStream& stream, const PeerId& peer) {
    std::optional<std::pair<PeerId, Buffer>> told;
    bool ask = false;
    std::optional<uint32_t> bitrate;
    {
        std::lock_guard lock(stream.mutex);
        OutgoingStream& s = stream;
        const Copy* copy = s.subscriber_of(peer);
        if (!copy) return;
        const std::shared_ptr<PeerState> gone = copy->peer;
        const std::shared_ptr<PeerState> relay = copy->relay;
        std::erase_if(s.fanout.copies, [&](const Copy& c) { return c.peer == gone; });
        // Those it passed the stream on to get it from here again.
        bool orphaned = false;
        for (Copy& c : s.fanout.copies) {
            if (c.relay != gone) continue;
            c.relay.reset();
            c.moved();
            orphaned = true;
        }
        ask = orphaned && !s.stands_alone() && ask_keyframe(s, clock_.now());
        if (relay) told.emplace(relay->id, s.forward_message(*relay));
        s.drop_idle_forwarders();
        bitrate = s.restart_if_unwatched();
    }
    if (told) network_.send_reliable(told->first, told->second);
    // Those left to this node go to another relay where its uplink is short.
    arrange(stream);
    if (ask) notify(handlers_.keyframe_needed, id);
    if (bitrate) notify(handlers_.bitrate_changed, id, *bitrate);
}

void MediaSession::on_keyframe_request(const PeerId& peer, StreamId stream_id) {
    const std::shared_ptr<OutgoingStream> stream = find_outgoing(stream_id);
    if (!stream) return;

    const Timestamp now = clock_.now();
    bool ask = false;
    {
        std::lock_guard lock(stream->mutex);
        OutgoingStream& s = *stream;
        // From a subscriber, whichever way its frames go, or from a relay for
        // one it passes them on to.
        Copy* subscriber = s.subscriber_of(peer);
        if (!subscriber) return;
        s.stats.keyframe_requests += 1;
        if (s.stands_alone()) return;  // every frame is a keyframe
        // Its first keyframe is on its way, and the network will say if it is
        // not: the receiver asks only because it has nothing yet.
        if (subscriber->joining) return;
        if (subscriber->relay && config_.window_forwarder && s.description.label == "window" &&
            config_.window_forwarder(subscriber->relay->id)) {
            Copy* relay = s.direct_subscriber_of(subscriber->relay->id);
            if (relay && (!relay->forward_list_sent_at ||
                          now - *relay->forward_list_sent_at >= kForwardRefreshInterval)) {
                relay->forward_list_sent_at = now;
                network_.send_reliable(relay->peer->id, s.forward_message(*relay->peer));
            }
        }
        // A request this soon after a keyframe was most likely sent before that
        // keyframe arrived. A receiver still unable to decode asks again after
        // keyframe_retry, by when this window has passed.
        if (!s.last_keyframe_sent || now - *s.last_keyframe_sent >= config_.min_keyframe_interval)
            ask = ask_keyframe(s, now);
    }
    if (ask) notify(handlers_.keyframe_needed, stream_id);
}

// ── Timer ───────────────────────────────────────────────────────────────────

void MediaSession::tick() {
    const Timestamp now = clock_.now();

    std::vector<std::pair<StreamId, std::shared_ptr<OutgoingStream>>> outgoing;
    std::vector<std::pair<StreamKey, std::shared_ptr<IncomingStream>>> incoming;
    std::vector<std::shared_ptr<PeerState>> blocked;
    std::vector<std::shared_ptr<PeerState>> peers;
    {
        std::shared_lock lock(mutex_);
        for (const auto& [id, stream] : outgoing_) outgoing.emplace_back(id, stream);
        for (const auto& [key, stream] : incoming_) incoming.emplace_back(key, stream);
        peers.reserve(peers_.size());
        for (const auto& [id, state] : peers_) {
            if (state->blocked.load(std::memory_order_acquire)) blocked.push_back(state);
            peers.push_back(state);
        }
    }

    for (const auto& state : peers) {
        std::lock_guard lock(state->in_step_mutex);
        if (state->in_step && now >= state->in_step->next_probe) probe_clock(*state, now);
    }
    {
        std::lock_guard lock(viewers_mutex_);
        if (viewers_.update(now)) tell_delay(viewers_.viewers());
    }

    // A queue filled only by sends the network had not taken up yet never
    // raises the writable event when it drains, so blocked peers are polled.
    for (const auto& state : blocked) {
        if (network_.writable(state->id)) state->blocked.store(false, std::memory_order_release);
    }

    for (const auto& [id, stream] : outgoing) {
        bool ask = false;
        bool retry = false;
        {
            std::lock_guard lock(stream->mutex);
            if (stream->keyframe_wanted) ask = ask_keyframe(*stream, now);
            if (config_.window_forwarder && stream->description.label == "window") {
                retry = std::ranges::any_of(stream->fanout.copies, [&](Copy& copy) {
                    return copy.retry_forwarder_at && now >= *copy.retry_forwarder_at;
                });
            }
        }
        if (retry) arrange(*stream);
        if (ask) notify(handlers_.keyframe_needed, id);
    }

    for (const auto& [key, stream] : incoming) {
        std::lock_guard delivery(stream->delivery);
        {
            std::lock_guard lock(stream->mutex);
            if (!stream->subscribed || config_.forwarder) continue;
            stream->tracker.update(now);
        }
        deliver_ready(key.peer, key.stream, *stream, now);
    }
}

uint64_t MediaSession::rejected_messages() const noexcept {
    return rejected_.load(std::memory_order_relaxed);
}

}  // namespace ratcast
