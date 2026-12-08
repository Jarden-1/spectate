#include "media_session_stream.h"

#include "wire/frame_codec.h"

namespace ratcast {

using media_session_detail::live_tag;
using media_session_detail::notify;

void MediaSession::on_frame(const PeerId& origin, const PeerId& from,
                            std::span<const uint8_t> message, std::optional<Timestamp> deadline) {
    const Result<wire::FrameHeader> header = wire::read_frame_header(message);
    if (!header) {
        rejected_.fetch_add(1, std::memory_order_relaxed);
        return;
    }
    const std::shared_ptr<IncomingStream> stream = find_incoming(origin, header->info.stream);
    if (!stream) return;  // withdrawn while the frame was in flight

    // Without a deadline from the network (TCP), a frame passed on gets its
    // lifetime again, from when it is reckoned to have left the node it came
    // from.
    const bool relays = stream->relay_slot.load(std::memory_order_relaxed) != 0;
    const std::shared_ptr<PeerState> sender = relays && !deadline ? find_peer(from) : nullptr;
    const Timestamp now = clock_.now();
    std::lock_guard delivery(stream->delivery);
    {
        std::lock_guard lock(stream->mutex);
        if (!stream->subscribed) return;
        stream->bytes += message.size();
        if (!stream->relayed.copies.empty()) {
            Duration left = deadline ? *deadline - now : stream->description.lifetime;
            if (sender) left -= sender->rtt() / 2;
            pass_on(origin, *stream, header->info, message, left, now);
        }
        if (config_.forwarder) return;  // passed on, and that is all
        std::optional<Buffer> payload = open(origin, from, *header, message);
        if (!payload) {
            stream->unopened += 1;
            return;
        }
        if (header->sealed) stream->opened += 1;
        stream->tracker.push(EncodedFrame{header->info, std::move(*payload)}, now);
    }
    deliver_ready(origin, header->info.stream, *stream, now);
}

void MediaSession::pass_on(const PeerId& origin, IncomingStream& stream, const FrameInfo& info,
                           std::span<const uint8_t> message, Duration left, Timestamp now) {
    Fanout& relayed = stream.relayed;
    const MediaKind kind = stream.description.kind();
    bool want_keyframe = false;
    if (left <= Duration::zero()) {
        want_keyframe = relayed.miss(info, kind != MediaKind::Video);
    } else {
        const uint64_t tag =
            kind == MediaKind::Video
                ? live_tag(stream.relay_slot.load(std::memory_order_relaxed), info.number)
                : 0;
        want_keyframe = *relayed.send(
            network_, info, kind, left, tag, now,
            [&]() -> Result<Buffer> { return wire::encode_relayed_frame(origin, message); });
    }
    if (want_keyframe) ask_keyframe_for_relayed(origin, info.stream, stream, now);
}

void MediaSession::ask_keyframe_for_relayed(const PeerId& origin, StreamId id,
                                            IncomingStream& stream, Timestamp now) {
    if (stream.keyframe_asked && now - *stream.keyframe_asked < config_.min_keyframe_interval) {
        return;  // the next frame that needs one asks again
    }
    stream.keyframe_asked = now;
    network_.send_reliable(origin, wire::encode_control(wire::KeyframeRequest{id}));
}

// Hand on every frame the tracker has ready, then ask for a keyframe if the
// stream cannot be decoded. Called with `stream.delivery` held.
void MediaSession::deliver_ready(const PeerId& peer, StreamId id, IncomingStream& stream,
                                 Timestamp now) {
    for (;;) {
        std::optional<EncodedFrame> frame;
        bool want_keyframe = false;
        std::optional<std::string> note;
        {
            std::lock_guard lock(stream.mutex);
            frame = stream.tracker.pop();
            if (!frame) {
                want_keyframe = stream.subscribed && stream.tracker.want_keyframe(now);
                note = stream.note_freezes(peer, now);
            }
        }
        if (note) LOG_INFO("session", *note);
        if (!frame) {
            if (want_keyframe) {
                network_.send_reliable(peer, wire::encode_control(wire::KeyframeRequest{id}));
            }
            return;
        }
        notify(handlers_.frame_received, peer, std::move(*frame));
    }
}

void MediaSession::on_announce(const PeerId& peer, StreamDescription description) {
    const FrameTracker::Config config = tracker_config(description);
    std::shared_ptr<IncomingStream> stream;
    {
        std::unique_lock lock(mutex_);
        auto& slot = incoming_[StreamKey{peer, description.id}];
        if (!slot) {
            slot = std::make_shared<IncomingStream>(description, config);
            lock.unlock();
            notify(handlers_.stream_announced, peer, description);
            return;
        }
        stream = slot;
    }
    {
        std::lock_guard lock(stream->mutex);
        stream->description = description;
        stream->tracker.reconfigure(config);
    }
    notify(handlers_.stream_announced, peer, description);
}

void MediaSession::on_withdraw(const PeerId& peer, StreamId stream) {
    {
        std::unique_lock lock(mutex_);
        if (incoming_.erase(StreamKey{peer, stream}) == 0) return;
    }
    notify(handlers_.stream_withdrawn, peer, stream);
}

}  // namespace ratcast
