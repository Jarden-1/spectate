#include "media_session_peer.h"

#include <algorithm>
#include <chrono>
#include <mutex>

#include "wire/control_codec.h"

namespace ratcast {
namespace {

using namespace std::chrono_literals;

/// The clock of a peer played in step is probed this often, after
/// kQuickProbes quicker ones, for a first measure soon.
constexpr Duration kProbeEvery = 1s;
constexpr Duration kQuickProbeEvery = 200ms;
constexpr int kQuickProbes = 5;
/// A need that moved less than this since it was told is no news.
constexpr Duration kNeedNews = 5ms;

}  // namespace

// ── Playing in step ─────────────────────────────────────────────────────────

void MediaSession::set_playout_need(const PeerId& peer, std::optional<Duration> need) {
    const std::shared_ptr<PeerState> state = find_peer(peer);
    if (!state) return;
    const Timestamp now = clock_.now();
    std::lock_guard lock(state->in_step_mutex);
    if (!need) {
        if (state->in_step && state->in_step->told) {
            network_.send_reliable(peer, wire::encode_control(wire::PlayoutNeed{}));
        }
        state->in_step.reset();
        return;
    }
    const bool starting = !state->in_step;
    if (starting) state->in_step.emplace();
    state->in_step->need = *need;
    if (starting) {
        probe_clock(*state, now);
    } else {
        tell_need(*state);
    }
}

std::optional<CommonPlayout> MediaSession::common_playout(const PeerId& peer) const {
    const std::shared_ptr<PeerState> state = find_peer(peer);
    if (!state) return std::nullopt;
    std::lock_guard lock(state->in_step_mutex);
    if (!state->in_step || !state->in_step->delay) return std::nullopt;
    const std::optional<Duration> offset = state->in_step->clock.offset();
    if (!offset) return std::nullopt;
    const Duration delay = *state->in_step->delay;
    return CommonPlayout{delay, delay + *offset};
}

void MediaSession::probe_clock(PeerState& state, Timestamp now) {
    PeerState::InStep& in_step = *state.in_step;
    network_.send_reliable(state.id, wire::encode_control(wire::ClockProbe{now}));
    ++in_step.probes;
    in_step.next_probe = now + (in_step.probes < kQuickProbes ? kQuickProbeEvery : kProbeEvery);
}

void MediaSession::on_clock_echo(const PeerId& peer, Timestamp sent, Timestamp at) {
    const Timestamp now = clock_.now();
    const std::shared_ptr<PeerState> state = find_peer(peer);
    if (!state) return;
    std::lock_guard lock(state->in_step_mutex);
    if (!state->in_step) return;  // no longer played in step
    state->in_step->clock.add(sent, at, now);
    tell_need(*state);
}

// What this node needs, on the peer's clock, once it is known: as it was
// set, or moved by more than kNeedNews since it was told.
void MediaSession::tell_need(PeerState& state) {
    PeerState::InStep& in_step = *state.in_step;
    const std::optional<Duration> offset = in_step.clock.offset();
    if (!offset) return;
    const Duration latency =
        std::clamp(in_step.need - *offset, Duration::zero(), wire::kMaxPlayout);
    if (in_step.told && std::chrono::abs(latency - *in_step.told) < kNeedNews) return;
    in_step.told = latency;
    network_.send_reliable(state.id, wire::encode_control(wire::PlayoutNeed{latency}));
}

void MediaSession::on_playout_need(const PeerId& peer, std::optional<Duration> latency) {
    if (!find_peer(peer)) return;  // gone while it was on its way
    std::lock_guard lock(viewers_mutex_);
    const bool joined = latency && !viewers_.plays(peer);
    if (viewers_.need(peer, latency, clock_.now())) {
        tell_delay(viewers_.viewers());
    } else if (joined && viewers_.delay()) {
        tell_delay({peer});
    }
}

void MediaSession::tell_delay(const std::vector<PeerId>& viewers) {
    const Buffer message = wire::encode_control(wire::PlayoutDelay{viewers_.delay()});
    for (const PeerId& viewer : viewers) network_.send_reliable(viewer, message);
}

void MediaSession::on_playout_delay(const PeerId& peer, std::optional<Duration> delay) {
    const std::shared_ptr<PeerState> state = find_peer(peer);
    if (!state) return;
    std::lock_guard lock(state->in_step_mutex);
    if (state->in_step) state->in_step->delay = delay;
}

}  // namespace ratcast
