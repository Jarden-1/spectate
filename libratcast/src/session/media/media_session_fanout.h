#pragma once

#include <algorithm>
#include <atomic>
#include <utility>
#include <vector>

#include "media_session_peer.h"

namespace ratcast {
namespace media_session_detail {

/// Where a frame goes among the live messages to a peer: sound first, then
/// a keyframe, then the frames that depend on it, and data with them.
inline LiveRank rank_of(MediaKind kind, const FrameInfo& info) noexcept {
    switch (kind) {
        case MediaKind::Audio: return LiveRank::Sound;
        case MediaKind::Data: return LiveRank::Frame;
        case MediaKind::Video: break;
    }
    return info.keyframe ? LiveRank::Keyframe : LiveRank::Frame;
}

/// A joining subscriber's first keyframe may take this many round trips more
/// than the stream's lifetime: a fresh connection's window, doubling each round
/// trip from a few packets, has let some 60 through by then — a 1080p keyframe
/// at the bitrate a stream starts at, and the frames behind it.
inline constexpr int kJoinRoundTrips = 4;
/// A frame's tag in the network's outcomes: its stream's slot, above its number.
inline constexpr int kSlotShift = 48;
inline constexpr uint64_t kNumberMask = (uint64_t{1} << kSlotShift) - 1;

inline uint64_t live_tag(uint16_t slot, FrameNumber number) noexcept {
    return (uint64_t{slot} << kSlotShift) | ((number + 1) & kNumberMask);
}

}  // namespace media_session_detail

struct MediaSession::Copy {
    explicit Copy(std::shared_ptr<PeerState> state) : peer(std::move(state)) {}

    std::shared_ptr<PeerState> peer;
    /// Missed a frame (or has seen none yet): the frames before the next
    /// keyframe are of no use to it.
    bool awaiting_keyframe = true;
    /// A frame was held back for it since its path's last sample: its queue
    /// was full, which rate control takes for overuse.
    bool backpressured = false;
    /// What its path is known to carry, and carried over the last second, as
    /// of the last sample.
    std::optional<uint64_t> capacity;
    std::optional<uint64_t> carried;
    std::optional<uint64_t> forwarding_budget;
    /// Local game sharing only. Discard evidence when the route changes.
    std::optional<Timestamp> healthy_at;
    std::optional<Timestamp> pressure_since;
    std::optional<Timestamp> pressure_at;

    /// A keyframe of the stream is known to have reached it.
    bool joined = false;
    /// Its first keyframe, on its way: none before it is sent, nor once the
    /// network has said what became of it.
    std::optional<FrameNumber> joining;
    /// What the last frame to it was given, and when.
    Duration lifetime{};
    Timestamp sent_at{};

    /// At a stream's sender: the relay its frames go through, which passes
    /// them on to it; none: they are sent to it.
    std::shared_ptr<PeerState> relay;
    /// Relays it is not to go through: not connected to it, or too far for
    /// its frames to arrive in time (wire::CannotReach).
    std::vector<PeerId> not_through;
    std::optional<Timestamp> retry_forwarder_at;
    std::optional<Timestamp> forward_list_sent_at;
    /// Its relay's least round trip to it, as the relay last told
    /// (wire::RelayedPath).
    std::optional<Duration> relayed_rtt;
    std::optional<Timestamp> relay_congestion;

    /// Its frames are sent to it from here.
    bool direct() const noexcept { return relay == nullptr; }

    /// Its frames take another way: it starts over from the next keyframe, as
    /// one that never had any, and what the old way said no longer counts.
    void moved() noexcept {
        awaiting_keyframe = true;
        backpressured = false;
        capacity.reset();
        carried.reset();
        forwarding_budget.reset();
        healthy_at.reset();
        pressure_since.reset();
        pressure_at.reset();
        joined = false;
        joining.reset();
        relayed_rtt.reset();
        relay_congestion.reset();
    }
};

struct MediaSession::Fanout {
    std::vector<Copy> copies;
    /// The last keyframe sent.
    std::optional<FrameNumber> last_keyframe;
    /// Counts, as the outgoing stats name them.
    uint64_t messages = 0;
    uint64_t bytes = 0;
    uint64_t awaiting_keyframe = 0;
    uint64_t held_back = 0;

    Copy* find(const PeerId& peer) {
        const auto it =
            std::ranges::find_if(copies, [&](const Copy& copy) { return copy.peer->id == peer; });
        return it == copies.end() ? nullptr : &*it;
    }

    /// How long `copy` is given for a frame sent now that has `left` (its
    /// stream's lifetime at its sender, what is left of it at a relay). Its
    /// first keyframe gets kJoinRoundTrips round trips more; the frames after
    /// it get what the one before them got, less half the time since, so each
    /// is still due after the one before it.
    static Duration lifetime_for(Copy& copy, const FrameInfo& info, Duration left,
                                 bool stands_alone, Timestamp now) {
        if (stands_alone) return left;
        if (!copy.joined && info.keyframe && copy.awaiting_keyframe) {
            copy.joining = info.number;
            copy.lifetime = left + media_session_detail::kJoinRoundTrips * copy.peer->rtt();
        } else {
            copy.lifetime = std::max(left, copy.lifetime - (now - copy.sent_at) / 2);
        }
        copy.sent_at = now;
        return copy.lifetime;
    }

    /// Send a frame that has `left` to every copy sent to from here that can
    /// use it, the message made by `encode()` at the first that can, once for
    /// all. Returns whether a copy waits for a keyframe; fails as `encode()`
    /// does.
    template <typename Encode>
    Result<bool> send(MediaNetwork& network, const FrameInfo& info, MediaKind kind, Duration left,
                      uint64_t tag, Timestamp now, Encode&& encode, const Copy* only = nullptr) {
        const bool stands_alone = kind != MediaKind::Video;
        if (info.keyframe) last_keyframe = std::max(last_keyframe.value_or(0), info.number);
        std::optional<Buffer> message;
        bool want_keyframe = false;
        for (Copy& copy : copies) {
            if (!copy.direct() || (only && only != &copy)) continue;
            const bool useful = info.keyframe || !copy.awaiting_keyframe;
            if (copy.peer->blocked.load(std::memory_order_acquire)) {
                // Everything after this frame may reference it, so the copy can
                // only pick up again at a keyframe. Not asked for yet: it could
                // not be sent either, and keyframes are the last thing a full
                // queue needs. The first frame after it drains asks.
                if (useful) {
                    copy.awaiting_keyframe = true;
                    copy.backpressured = true;
                    held_back += 1;
                } else {
                    awaiting_keyframe += 1;
                }
                continue;
            }
            if (!useful) {
                awaiting_keyframe += 1;
                want_keyframe = true;
                continue;
            }

            if (!message) {
                Result<Buffer> encoded = encode();
                if (!encoded) return fail(encoded.error());
                message = std::move(*encoded);
            }
            const Duration lifetime = lifetime_for(copy, info, left, stands_alone, now);
            copy.awaiting_keyframe = false;
            messages += 1;
            bytes += message->size();
            if (!network.send_live(copy.peer->id, *message, lifetime, tag,
                                   media_session_detail::rank_of(kind, info))) {
                copy.peer->blocked.store(true, std::memory_order_release);
                copy.backpressured = true;
            }
        }
        return want_keyframe;
    }

    /// A frame that can no longer arrive in time is not sent: the copies that
    /// could have used it wait for a keyframe. Returns whether any does.
    bool miss(const FrameInfo& info, bool stands_alone) {
        if (stands_alone) return false;
        bool missed = false;
        for (Copy& copy : copies) {
            if (!copy.direct() || (!info.keyframe && copy.awaiting_keyframe)) continue;
            copy.awaiting_keyframe = true;
            held_back += 1;
            missed = true;
        }
        return missed;
    }

    /// The network settled frame `number` to `copy`. Returns whether that
    /// leaves it needing a keyframe.
    bool settle(Copy& copy, FrameNumber number, bool delivered) {
        if (copy.joining && number == *copy.joining) {
            copy.joining.reset();
            if (delivered) {
                copy.joined = true;
                return false;
            }
            copy.awaiting_keyframe = true;  // what follows it is of no use
            return true;
        }
        // What follows a frame given up on cannot be decoded, up to a keyframe
        // sent after it. Behind a joining keyframe still on its way too: asked
        // for now, the next one goes right behind it, as late as it may be.
        return !delivered && (copy.joined || copy.joining.has_value()) &&
               !(last_keyframe && *last_keyframe > number);
    }
};

}  // namespace ratcast
