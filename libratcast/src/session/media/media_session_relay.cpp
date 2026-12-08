#include "media_session_stream.h"

#include <algorithm>
#include <tuple>

#include "wire/message.h"

namespace ratcast {

using media_session_detail::in_time;
using media_session_detail::log_notes;
using media_session_detail::notify;

namespace {

/// The copies of the streams through an uplink are short when each gets less
/// than this of the most its stream may take: the sender then hands viewers
/// to relays, until they are not or a single copy is left.
constexpr double kShort = 0.75;

}  // namespace

// ── Relaying ────────────────────────────────────────────────────────────────

Result<void> MediaSession::relay_through(StreamId stream_id, const PeerId& viewer,
                                         std::optional<PeerId> relay) {
    const std::shared_ptr<OutgoingStream> stream = find_outgoing(stream_id);
    if (!stream) return fail(Errc::InvalidArgument);
    std::vector<std::pair<PeerId, Buffer>> told;
    bool ask = false;
    {
        std::lock_guard lock(stream->mutex);
        OutgoingStream& s = *stream;
        Copy* copy = s.subscriber_of(viewer);
        if (!copy) return fail(Errc::InvalidArgument);
        std::shared_ptr<PeerState> through;
        if (relay) {
            const Copy* by = s.subscriber_of(*relay);
            if (!by || *relay == viewer) return fail(Errc::InvalidArgument);
            // No loop: the relay's own frames may not come through the viewer.
            for (const Copy* up = by; up && up->relay; up = s.subscriber_of(up->relay->id)) {
                if (up->relay->id == viewer) return fail(Errc::InvalidArgument);
            }
            through = by->peer;
        }
        ask = s.move(*copy, std::move(through), told) && !s.stands_alone() &&
              ask_keyframe(s, clock_.now());
    }
    for (const auto& [peer, message] : told) network_.send_reliable(peer, message);
    if (ask) notify(handlers_.keyframe_needed, stream_id);
    return {};
}

void MediaSession::arrange(OutgoingStream& stream) {
    if (!config_.relays) return;
    const Forwarders forwarders = this->forwarders();
    std::vector<std::pair<PeerId, Buffer>> told;
    if (config_.window_forwarder && !config_.prefer_direct_window) {
        bool window = false;
        {
            std::lock_guard lock(stream.mutex);
            window = stream.description.label == "window";
            if (window) {
                const auto acceptable = [&](const auto& peer) {
                    return peer->is_forwarder() && config_.window_forwarder(peer->id);
                };
                std::shared_ptr<PeerState> server;
                for (const Copy& copy : stream.fanout.copies) {
                    if (copy.direct() && acceptable(copy.peer) &&
                        stream.passed_on_by(*copy.peer) != 0) {
                        server = copy.peer;
                        break;
                    }
                }
                if (!server) {
                    const auto found = std::ranges::find_if(forwarders, acceptable);
                    if (found != forwarders.end()) server = *found;
                }
                if (!server) return;
                const Timestamp now = clock_.now();
                std::vector<PeerId> viewers;
                for (const Copy& copy : stream.fanout.copies) {
                    // This server is the only permitted route. Its uplink report
                    // limits bitrate via path feedback, but cannot veto the route.
                    if (!copy.peer->is_forwarder() && copy.relay != server &&
                        (!copy.retry_forwarder_at || now >= *copy.retry_forwarder_at)) {
                        viewers.push_back(copy.peer->id);
                    }
                }
                if (!viewers.empty() && !stream.subscriber_of(server->id))
                    stream.fanout.copies.emplace_back(server);
                if (!viewers.empty()) stream.subscriber_of(server->id)->forward_list_sent_at = now;
                for (const PeerId& viewer : viewers) {
                    Copy* copy = stream.subscriber_of(viewer);
                    copy->retry_forwarder_at.reset();
                    stream.move(*copy, server, told);
                }
            }
        }
        if (window) {
            for (const auto& [peer, message] : told) network_.send_reliable(peer, message);
            return;
        }
    }
    const bool direct_window = config_.prefer_direct_window && config_.window_forwarder &&
                               stream.description.label == "window";
    const auto only_server =
        direct_window ? config_.window_forwarder : std::function<bool(const PeerId&)>{};
    const auto uplink = uplink_capacity();
    bool ask = false;
    if (!forwarders.empty() || direct_window) {
        // Carried by a server anyway: through its forwarder, one copy for all
        // of them where each would take one through the same server, and no
        // later for it — so whatever the round trips, which are not yet known
        // as viewers first subscribe. Asked of the network outside the
        // stream's lock.
        std::vector<PeerId> viewers;
        {
            std::lock_guard lock(stream.mutex);
            if (!stream.relayable()) return;
            for (const Copy& copy : stream.fanout.copies) {
                if ((direct_window || copy.direct()) && !copy.peer->is_forwarder())
                    viewers.push_back(copy.peer->id);
            }
        }
        std::vector<PeerId> carried;
        for (const PeerId& peer : viewers) {
            if (network_.relayed(peer)) carried.push_back(peer);
        }
        std::lock_guard lock(stream.mutex);
        OutgoingStream& s = stream;
        const Timestamp now = clock_.now();
        for (const PeerId& peer : viewers) {
            const bool through_transport_relay = std::ranges::find(carried, peer) != carried.end();
            Copy* viewer = s.subscriber_of(peer);
            if (!viewer) continue;
            if (viewer->retry_forwarder_at && now >= *viewer->retry_forwarder_at)
                viewer->retry_forwarder_at.reset();
            if (!through_transport_relay) {
                if (direct_window && !uplink && viewer->relay)
                    ask = s.move(*viewer, nullptr, told) || ask;
                continue;
            }
            if (!viewer->direct() || s.passed_on_by(*viewer->peer) != 0 ||
                (viewer->retry_forwarder_at && now < *viewer->retry_forwarder_at)) {
                continue;
            }
            viewer->retry_forwarder_at.reset();
            if (std::shared_ptr<PeerState> forwarder = s.relay_for(
                    *viewer, forwarders, /*new_forwarder=*/true, /*carried=*/true, only_server)) {
                s.move(*s.subscriber_of(peer), std::move(forwarder), told);
            }
        }
        ask = ask && !s.stands_alone() && ask_keyframe(s, now);
    }
    if (uplink) {
        double weight = copies().weight;
        std::lock_guard lock(stream.mutex);
        OutgoingStream& s = stream;
        if (s.relayable()) {
            const double most = s.rate->limits().max;
            while (weight > 0 && double(*uplink) * SharedUplink::kCopies / weight < kShort) {
                const std::optional<int> taken = s.hand_off(forwarders, told, only_server);
                if (!taken) break;
                weight -= most * *taken;
            }
        }
    }
    for (const auto& [peer, message] : told) network_.send_reliable(peer, message);
    if (ask) notify(handlers_.keyframe_needed, stream.description.id);
}

void MediaSession::arrange_all() {
    for (const auto& [id, stream] : outgoing_streams()) arrange(*stream);
}

void MediaSession::tell_uplink(std::optional<uint64_t> capacity) {
    const Buffer message = wire::encode_control(wire::Uplink{capacity});
    for (const PeerId& peer : connected_peers()) network_.send_reliable(peer, message);
}

void MediaSession::relieve(const PeerId& relay) {
    if (!config_.relays) return;
    const std::shared_ptr<PeerState> state = find_peer(relay);
    if (!state) return;
    const Forwarders forwarders = this->forwarders();
    for (const auto& [id, stream] : outgoing_streams()) {
        const std::optional<uint64_t> uplink = uplink_capacity();
        const double weight = copies().weight;
        std::vector<std::pair<PeerId, Buffer>> told;
        bool ask = false;
        {
            std::lock_guard lock(stream->mutex);
            OutgoingStream& s = *stream;
            if (config_.window_forwarder && s.description.label == "window" &&
                (!config_.prefer_direct_window || config_.window_forwarder(relay))) {
                continue;
            }
            if (!s.relayable()) continue;
            Copy* viewer = s.last_leaf(state.get());
            if (!viewer) continue;
            // Back to this node, where its uplink has room for one more copy;
            // to another relay otherwise, if there is one.
            const double most = s.rate->limits().max;
            const bool room =
                !uplink || double(*uplink) * SharedUplink::kCopies / (weight + most) >= kShort;
            std::shared_ptr<PeerState> to;
            const PeerId moved = viewer->peer->id;
            if (!room) {
                to = s.relay_for(*viewer, forwarders, /*new_forwarder=*/true);
                if (!to) continue;
            }
            ask = s.move(*s.subscriber_of(moved), std::move(to), told) &&
                  ask_keyframe(s, clock_.now());
        }
        for (const auto& [peer, message] : told) network_.send_reliable(peer, message);
        if (ask) notify(handlers_.keyframe_needed, id);
    }
}

void MediaSession::on_uplink(const PeerId& peer, std::optional<uint64_t> capacity) {
    const std::shared_ptr<PeerState> state = find_peer(peer);
    if (!state) return;
    const bool was_full =
        state->uplink_full.exchange(capacity.has_value(), std::memory_order_relaxed);
    if (was_full != capacity.has_value() && config_.window_forwarder &&
        config_.window_forwarder(peer)) {
        LOG_INFO("session", "screen relay " << peer.short_hex() << " reported "
                                            << capacity.value_or(0)
                                            << " bit/s shared uplink (0 means no limit)");
    }
    if (capacity) {
        relieve(peer);
    } else {
        arrange_all();  // one more relay with room
    }
}

void MediaSession::on_forward(const PeerId& sender, const wire::Forward& forward) {
    const std::shared_ptr<IncomingStream> stream = find_incoming(sender, forward.stream);
    if (!stream) return;  // withdrawn while it was on its way
    // Only to the viewers this node is connected to; of the others the sender
    // hears.
    std::vector<std::shared_ptr<PeerState>> viewers;
    for (const PeerId& viewer : forward.viewers) {
        if (viewer == sender) continue;
        if (std::shared_ptr<PeerState> state = find_peer(viewer)) {
            viewers.push_back(std::move(state));
        } else {
            network_.send_reliable(sender,
                                   wire::encode_control(wire::CannotReach{forward.stream, viewer}));
        }
    }
    if (!viewers.empty() && stream->relay_slot.load(std::memory_order_relaxed) == 0) {
        std::unique_lock lock(mutex_);
        if (stream->relay_slot.load(std::memory_order_relaxed) == 0)
            stream->relay_slot.store(take_slot(), std::memory_order_relaxed);
    }

    std::unique_lock lock(stream->mutex);
    Fanout& relayed = stream->relayed;
    if (config_.forwarder && viewers.empty() != !stream->subscribed) {
        // A forwarder takes a stream as it is handed viewers of it — its
        // sender sends it the frames already — and lets go as it is left
        // none, which its sender knows.
        stream->subscribed = !viewers.empty();
        stream->tracker.reset(clock_.now());
        if (!stream->subscribed) {
            relayed.copies.clear();
            lock.unlock();
            network_.send_reliable(sender, wire::encode_control(wire::Unsubscribe{forward.stream}));
            return;
        }
    }
    if (!stream->subscribed) {
        // Its sender hands them on as it hears this node no longer watches.
        relayed.copies.clear();
        return;
    }
    stream->relayed_most = forward.most;
    // Those it already passes the stream on to go on as they were.
    std::vector<Copy> copies;
    for (std::shared_ptr<PeerState>& viewer : viewers) {
        const auto listed = [&](const Copy& copy) { return copy.peer == viewer; };
        if (std::ranges::any_of(copies, listed)) continue;
        const Copy* had = relayed.find(viewer->id);
        copies.push_back(had ? *had : Copy(std::move(viewer)));
    }
    relayed.copies = std::move(copies);
}

void MediaSession::on_forwarder(const PeerId& peer) {
    const std::shared_ptr<PeerState> state = find_peer(peer);
    if (!state || state->forwarder.exchange(true)) return;
    arrange_all();  // one more relay, always with room
}

void MediaSession::on_cannot_reach(const PeerId& relay, const wire::CannotReach& cannot) {
    const std::shared_ptr<OutgoingStream> stream = find_outgoing(cannot.stream);
    if (!stream) return;
    std::vector<std::pair<PeerId, Buffer>> told;
    bool ask = false;
    {
        std::lock_guard lock(stream->mutex);
        OutgoingStream& s = *stream;
        Copy* copy = s.subscriber_of(cannot.viewer);
        if (!copy || !copy->relay || copy->relay->id != relay) return;
        if (config_.window_forwarder && s.description.label == "window" &&
            config_.window_forwarder(relay))
            copy->retry_forwarder_at = clock_.now() + std::chrono::seconds(1);
        else
            copy->not_through.push_back(relay);
        ask = s.move(*copy, nullptr, told) && ask_keyframe(s, clock_.now());
    }
    for (const auto& [peer, message] : told) network_.send_reliable(peer, message);
    arrange(*stream);  // through another, where the uplink is short
    if (ask) notify(handlers_.keyframe_needed, cannot.stream);
}

void MediaSession::on_relayed_path(const PeerId& relay, const wire::RelayedPath& report) {
    const std::shared_ptr<OutgoingStream> stream = find_outgoing(report.stream);
    if (!stream) return;
    std::optional<uint32_t> bitrate;
    std::vector<std::string> notes;
    bool too_far = false;
    bool forwarder = false;
    {
        std::lock_guard lock(stream->mutex);
        OutgoingStream& s = *stream;
        Copy* copy = s.rate ? s.subscriber_of(report.viewer) : nullptr;
        const Copy* through = s.subscriber_of(relay);
        // From the relay its frames go through, while they do.
        if (!copy || !through || !copy->relay || copy->relay->id != relay) return;
        const Timestamp now = clock_.now();
        if (report.backpressured || report.signal.expired) copy->relay_congestion = now;
        copy->backpressured = copy->backpressured || report.backpressured;
        copy->relayed_rtt = report.signal.rtt - report.signal.queue_rise;
        const bool fixed = config_.window_forwarder && !config_.prefer_direct_window &&
                           s.description.label == "window";
        too_far = !fixed && !in_time(s.reach(*through), *copy->relayed_rtt, s.description.lifetime);
        forwarder = through->peer->is_forwarder();
        copy->forwarding_budget = forwarder ? report.forwarding_budget : std::nullopt;
        bitrate = s.follow(*copy, report.signal, std::nullopt, now);
        notes.swap(s.notes);
    }
    log_notes(notes);
    if (bitrate) notify(handlers_.bitrate_changed, report.stream, *bitrate);
    // Its frames cannot arrive in time that way: as if the relay could not
    // reach it at all — unless it is a forwarder whose server carries the
    // viewer anyway, its frames that way however sent.
    if (too_far && !(forwarder && network_.relayed(report.viewer)))
        on_cannot_reach(relay, wire::CannotReach{report.stream, report.viewer});
}

}  // namespace ratcast
