#include "ratcast/session/media_session.h"

#include <type_traits>
#include <utility>
#include <variant>

#include "media_session_sealing.h"
#include "wire/control_codec.h"
#include "wire/frame_codec.h"
#include "wire/message.h"

namespace ratcast {

void MediaSession::on_message(const PeerId& peer, std::span<const uint8_t> message,
                              std::optional<Timestamp> deadline) {
    const Result<wire::MessageKind> kind = wire::peek_kind(message);
    if (!kind) {
        rejected_.fetch_add(1, std::memory_order_relaxed);
        return;
    }
    if (*kind == wire::MessageKind::Frame) {
        on_frame(peer, peer, message, deadline);
        return;
    }
    if (*kind == wire::MessageKind::RelayedFrame) {
        const Result<wire::RelayedFrame> relayed = wire::read_relayed_frame(message);
        if (!relayed) {
            rejected_.fetch_add(1, std::memory_order_relaxed);
            return;
        }
        on_frame(relayed->origin, peer, relayed->frame, deadline);
        return;
    }

    Result<wire::ControlMessage> control = wire::decode_control(message);
    if (!control) {
        rejected_.fetch_add(1, std::memory_order_relaxed);
        return;
    }
    std::visit(
        [&](auto&& m) {
            using Message = std::decay_t<decltype(m)>;
            if constexpr (std::is_same_v<Message, wire::Announce>) {
                on_announce(peer, std::move(m.description));
            } else if constexpr (std::is_same_v<Message, wire::Withdraw>) {
                on_withdraw(peer, m.stream);
            } else if constexpr (std::is_same_v<Message, wire::Subscribe>) {
                on_subscribe(peer, m.stream);
            } else if constexpr (std::is_same_v<Message, wire::Unsubscribe>) {
                on_unsubscribe(peer, m.stream);
            } else if constexpr (std::is_same_v<Message, wire::PresenceUpdate>) {
                on_presence(peer, std::move(m.presence));
            } else if constexpr (std::is_same_v<Message, wire::ClockProbe>) {
                // At once, on the clock the frames are captured on.
                network_.send_reliable(
                    peer, wire::encode_control(wire::ClockEcho{m.sent, capture_clock_.now()}));
            } else if constexpr (std::is_same_v<Message, wire::ClockEcho>) {
                on_clock_echo(peer, m.sent, m.at);
            } else if constexpr (std::is_same_v<Message, wire::PlayoutNeed>) {
                on_playout_need(peer, m.latency);
            } else if constexpr (std::is_same_v<Message, wire::PlayoutDelay>) {
                on_playout_delay(peer, m.delay);
            } else if constexpr (std::is_same_v<Message, wire::Forward>) {
                on_forward(peer, m);
            } else if constexpr (std::is_same_v<Message, wire::RelayedPath>) {
                on_relayed_path(peer, m);
            } else if constexpr (std::is_same_v<Message, wire::Uplink>) {
                on_uplink(peer, m.capacity);
            } else if constexpr (std::is_same_v<Message, wire::CannotReach>) {
                on_cannot_reach(peer, m);
            } else if constexpr (std::is_same_v<Message, wire::Forwarder>) {
                on_forwarder(peer);
            } else if constexpr (std::is_same_v<Message, wire::FrameKey>) {
                // From the sender itself: never passed on.
                if (find_peer(peer)) sealing_->keep(peer, m.kid, m.key);
            } else if constexpr (std::is_same_v<Message, wire::Chat>) {
                on_chat(peer,
                        ChatMessage{.sent = m.sent,
                                    .text = std::move(m.text),
                                    .attachments = std::move(m.attachments)},
                        /*told=*/false);
            } else if constexpr (std::is_same_v<Message, wire::ChatAsk>) {
                tell_chat(peer);
            } else if constexpr (std::is_same_v<Message, wire::ChatTold>) {
                on_chat(peer, std::move(m.message), /*told=*/true);
            } else if constexpr (std::is_same_v<Message, wire::FileAsk>) {
                on_file_message(peer, m.id, /*asked=*/true);
            } else if constexpr (std::is_same_v<Message, wire::FileNone>) {
                on_file_message(peer, m.id, /*asked=*/false);
            } else {
                static_assert(std::is_same_v<Message, wire::KeyframeRequest>);
                on_keyframe_request(peer, m.stream);
            }
        },
        std::move(*control));
}

}  // namespace ratcast
