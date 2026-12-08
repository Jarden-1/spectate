#pragma once

#include "ratcast/session/media_session.h"

#include <atomic>
#include <chrono>
#include <mutex>
#include <optional>
#include <utility>

namespace ratcast {

struct MediaSession::PeerState {
    explicit PeerState(PeerId peer_id) : id(std::move(peer_id)) {}

    const PeerId id;
    /// The peer's queue was full at the last send; nothing goes to it until it
    /// drains. Set by senders, cleared by the network's writable event or by
    /// tick() seeing the peer writable again.
    std::atomic<bool> blocked{false};

    std::mutex path_mutex;  ///< guards `path`
    PathMonitor path;
    /// The smoothed round trip of the last path sample; 0 before the first.
    std::atomic<uint32_t> rtt_us{0};
    /// The least of the last ten seconds, as of that sample: the path's own,
    /// without the queues along it.
    std::atomic<uint32_t> least_rtt_us{0};
    /// The peer said its uplink was found full (wire::Uplink): no relay to hand
    /// more viewers to.
    std::atomic<bool> uplink_full{false};
    /// The peer said it watches nothing and passes on what it is handed
    /// (wire::Forwarder): a server, the relay to hand viewers to first.
    std::atomic<bool> forwarder{false};
    bool is_forwarder() const noexcept { return forwarder.load(std::memory_order_relaxed); }

    /// The round trip is estimated until the path provides its first sample.
    Duration rtt() const noexcept {
        const uint32_t us = rtt_us.load(std::memory_order_relaxed);
        return us == 0 ? std::chrono::milliseconds(100) : Duration{us};
    }
    /// The least round trip of the last ten seconds: what a frame's time is
    /// judged by, a queue being rate control's to empty. None before the
    /// first sample.
    Duration least_rtt() const noexcept {
        return Duration{least_rtt_us.load(std::memory_order_relaxed)};
    }

    /// This node plays the peer's share in step (set_playout_need()).
    struct InStep {
        // Declared, so that std::optional sees it before PeerState is complete
        // (Clang judges a nested class's member initialisers only then).
        InStep() {}

        Duration need{};                ///< capture to played, this node's clock
        std::optional<Duration> told;   ///< the latency told the peer, its clock
        std::optional<Duration> delay;  ///< what the peer says its viewers play at
        PeerClock clock;
        Timestamp next_probe{};
        int probes = 0;
    };
    std::mutex in_step_mutex;  ///< guards `in_step`
    std::optional<InStep> in_step;
};

}  // namespace ratcast
