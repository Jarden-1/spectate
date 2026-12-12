#pragma once

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

#include "librats/util/logger.h"

#include "media_session_fanout.h"
#include "wire/control_codec.h"

namespace ratcast {
namespace media_session_detail {

using namespace std::chrono_literals;

/// Whether a frame that takes `reach` to a relay arrives in time at a viewer
/// `rtt` from that relay, with a repair on the way there (half the round trip,
/// then one more): within three quarters of the stream's `lifetime`, the rest
/// for queues and a keyframe's length.
inline bool in_time(Duration reach, Duration rtt, Duration lifetime) noexcept {
    return reach + rtt * 3 / 2 <= lifetime * 3 / 4;
}

/// A run of rate control's cuts is told as it starts and, as the bitrate
/// settles, once this long has passed with none.
inline constexpr Duration kCutsSettle = 10s;
/// A stream's freezes, each until a keyframe, are told at most this often;
/// those in between are told together.
inline constexpr Duration kFreezesTold = 5s;

/// "4.00 Mbit/s", "850 kbit/s".
inline std::string bitrate_text(double bits_per_second) {
    char text[32];
    if (bits_per_second >= 1e6) {
        std::snprintf(text, sizeof text, "%.2f Mbit/s", bits_per_second / 1e6);
    } else {
        std::snprintf(text, sizeof text, "%.0f kbit/s", bits_per_second / 1e3);
    }
    return text;
}

/// "640 ms".
inline std::string ms_text(Duration d) {
    return std::to_string(std::chrono::duration_cast<std::chrono::milliseconds>(d).count()) + " ms";
}

/// What a stream noted for the log under its lock, written once it is let go.
inline void log_notes(const std::vector<std::string>& notes) {
    for (const std::string& note : notes) LOG_INFO("session", note);
}

template <typename Handler, typename... Args>
void notify(const Handler& handler, Args&&... args) {
    if (handler) handler(std::forward<Args>(args)...);
}

}  // namespace media_session_detail

struct MediaSession::OutgoingStream {
    OutgoingStream(StreamDescription d, std::optional<BitrateLimits> bitrate, uint16_t tag_slot)
        : slot(tag_slot), description(std::move(d)) {
        if (bitrate) rate.emplace(*bitrate, description.lifetime);
    }

    /// Every frame of it decodes on its own — sound, or bytes ratcast does not
    /// look into: nothing waits for a keyframe, and no frame is worth more
    /// time than the others.
    bool stands_alone() const noexcept { return description.kind() != MediaKind::Video; }

    const uint16_t slot;  ///< in the tags of its frames
    std::mutex mutex;     ///< guards everything below
    StreamDescription description;
    /// Its subscribers, those its frames go to through a relay among them.
    Fanout fanout;
    std::optional<FrameNumber> last_number;
    std::optional<Timestamp> last_keyframe_sent;
    std::optional<Timestamp> last_keyframe_asked;
    /// A keyframe was needed within min_keyframe_interval of the last one; tick()
    /// asks for it once the interval has passed, unless a keyframe came first.
    bool keyframe_wanted = false;
    std::optional<RateController> rate;  ///< for a rate-controlled stream
    OutgoingStreamStats stats;
    /// Rate control's cuts since the first of a run, for the log: told as the
    /// run starts and as it settles (kCutsSettle).
    struct Cuts {
        Timestamp last{};
        Timestamp first{};
        uint32_t before = 0;  ///< the target before the first
        uint32_t lowest = 0;
        uint32_t count = 0;
    };
    std::optional<Cuts> cuts;
    /// What the log is to hear, written once the stream's lock is let go.
    std::vector<std::string> notes;

    Copy* subscriber_of(const PeerId& peer) { return fanout.find(peer); }

    /// The subscriber its frames go to straight from here, as `peer`.
    Copy* direct_subscriber_of(const PeerId& peer) {
        Copy* copy = fanout.find(peer);
        return copy && copy->direct() ? copy : nullptr;
    }

    /// The most bitrate it may take, as a relay is told; 0 without rate control.
    uint32_t most() const noexcept { return rate ? rate->limits().max : 0; }

    /// Whether its subscribers may get it through relays: pictures whose rate
    /// follows the paths. Sound stays direct: small, and what pictures are
    /// held to.
    bool relayable() const noexcept { return rate && !stands_alone(); }

    /// How many relays `copy`'s frames go through.
    size_t hops(const Copy& copy) {
        size_t n = 0;
        for (const Copy* c = &copy; c && c->relay && n < fanout.copies.size();
             c = subscriber_of(c->relay->id)) {
            ++n;
        }
        return n;
    }

    /// How many subscribers `relay` passes it on to.
    size_t passed_on_by(const PeerState& relay) const {
        return static_cast<size_t>(std::ranges::count_if(
            fanout.copies, [&](const Copy& copy) { return copy.relay.get() == &relay; }));
    }

    /// The last viewer to come that passes it on to nobody, of those that
    /// `relay` passes it on to (null: sent to from here). A forwarder is no
    /// viewer.
    Copy* last_leaf(const PeerState* relay) {
        for (auto it = fanout.copies.rbegin(); it != fanout.copies.rend(); ++it) {
            if (it->relay.get() == relay && !it->peer->is_forwarder() &&
                passed_on_by(*it->peer) == 0)
                return &*it;
        }
        return nullptr;
    }

    /// Copies sent to from here.
    size_t direct_copies() const {
        return static_cast<size_t>(std::ranges::count_if(fanout.copies, &Copy::direct));
    }

    /// The least the round trip between two subscribers can be: the
    /// difference of theirs from here.
    static Duration between(const Copy& one, const Copy& other) {
        return std::chrono::abs(one.peer->least_rtt() - other.peer->least_rtt());
    }

    /// How long a frame takes from here to `copy`, as far as is known: half
    /// the round trip to the first relay on its way, then half of each relay's
    /// to the next, as the relay told — or, until it has, at least half the
    /// difference of their round trips from here.
    Duration reach(const Copy& copy) {
        Duration total{};
        const Copy* c = &copy;
        for (size_t n = 0; c->relay && n < fanout.copies.size(); ++n) {
            const Copy* relay = subscriber_of(c->relay->id);
            if (!relay) break;
            total += c->relayed_rtt.value_or(between(*c, *relay)) / 2;
            c = relay;
        }
        return total + c->peer->least_rtt() / 2;
    }

    /// Whether `relay` may pass it on to `viewer` at all: not known to be full
    /// nor unable to, as far as is known.
    static bool may_pass_on(const Copy& viewer, const PeerState& relay) {
        return relay.id != viewer.peer->id && !relay.uplink_full.load(std::memory_order_relaxed) &&
               std::ranges::find(viewer.not_through, relay.id) == viewer.not_through.end();
    }

    /// The relay best placed to pass it on to `viewer`, which passes it on to
    /// nobody: one connected to it whose uplink is not known to be full,
    /// through which its frames may arrive in time (in_time(), the round trip
    /// between them at least the difference of theirs from here). A forwarder
    /// first — one sent to already, else one of `forwarders` made a
    /// subscriber now, if `new_forwarder` — then the subscriber the fewest hops
    /// from here, passing it on to the fewest, the nearest (the round trip from
    /// here: what is known of where it is). With `carried` — a viewer a server
    /// carries anyway, its frames through the server however they are sent —
    /// a forwarder or none, in time or not: the way is no longer for it.
    std::shared_ptr<PeerState> relay_for(
        const Copy& viewer, const Forwarders& forwarders, bool new_forwarder, bool carried = false,
        const std::function<bool(const PeerId&)>& only_server = {}) {
        const auto can_relay = [&](const PeerState& relay) {
            if (only_server &&
                (!relay.is_forwarder() || !only_server(relay.id) || viewer.retry_forwarder_at))
                return false;
            // A viewer already carried by the room server is using its uplink either way.
            if (only_server && carried) return relay.id != viewer.peer->id;
            return may_pass_on(viewer, relay);
        };
        const auto timely = [&](Duration reach, Duration rtt) {
            return carried || media_session_detail::in_time(reach, rtt, description.lifetime);
        };
        const Copy* best = nullptr;
        std::tuple<bool, size_t, size_t, Duration> best_by{};
        for (const Copy& copy : fanout.copies) {
            if (!can_relay(*copy.peer) || (carried && !copy.peer->is_forwarder()) ||
                !timely(reach(copy), between(viewer, copy))) {
                continue;
            }
            const std::tuple by{!copy.peer->is_forwarder(), hops(copy), passed_on_by(*copy.peer),
                                copy.peer->rtt()};
            if (!best || by < best_by) {
                best = &copy;
                best_by = by;
            }
        }
        if (best && best->peer->is_forwarder()) return best->peer;
        if (new_forwarder) {
            for (const std::shared_ptr<PeerState>& forwarder : forwarders) {
                const Duration apart =
                    std::chrono::abs(viewer.peer->least_rtt() - forwarder->least_rtt());
                if (subscriber_of(forwarder->id) || !can_relay(*forwarder) ||
                    !timely(forwarder->least_rtt() / 2, apart)) {
                    continue;
                }
                // Sent to from now on, from the next keyframe, as a subscriber.
                fanout.copies.emplace_back(forwarder);
                return forwarder;
            }
        }
        return best && !carried ? best->peer : nullptr;
    }

    /// `viewer`'s frames go through `relay` from now on (null: from here);
    /// the relays it leaves and joins are told, in `told`. Returns whether it
    /// is sent to from here again, and so needs a keyframe.
    /// Every copy may be gone or moved in the vector by then: a forwarder
    /// left passing it on to nobody is dropped.
    bool move(Copy& viewer, std::shared_ptr<PeerState> relay,
              std::vector<std::pair<PeerId, Buffer>>& told) {
        if (viewer.relay == relay) return false;
        const std::shared_ptr<PeerState> was = std::exchange(viewer.relay, std::move(relay));
        viewer.moved();
        const bool direct = viewer.direct();
        if (was) told.emplace_back(was->id, forward_message(*was));
        if (viewer.relay) told.emplace_back(viewer.relay->id, forward_message(*viewer.relay));
        drop_idle_forwarders();
        return direct;
    }

    /// A forwarder passing it on to nobody is no longer sent to: it was told
    /// so (an empty Forward), and lets go of the stream.
    void drop_idle_forwarders() {
        std::erase_if(fanout.copies, [&](const Copy& copy) {
            return copy.peer->is_forwarder() && passed_on_by(*copy.peer) == 0;
        });
    }

    /// Takes a copy off this node's uplink: the last viewer to come of those
    /// sent to from here and passing it on to nobody goes through the relay
    /// best placed (relay_for()) — a forwarder not yet sent to only where
    /// another copy is sent from here, which it then takes off too. Returns
    /// the copies taken off: 1, or 0 for a forwarder made a subscriber; none
    /// where there was no viewer to move or no relay to take it.
    std::optional<int> hand_off(const Forwarders& forwarders,
                                std::vector<std::pair<PeerId, Buffer>>& told,
                                const std::function<bool(const PeerId&)>& only_server = {}) {
        const Copy* viewer = last_leaf(nullptr);
        if (!viewer) return std::nullopt;
        const PeerId id = viewer->peer->id;
        const size_t before = fanout.copies.size();
        std::shared_ptr<PeerState> relay =
            relay_for(*viewer, forwarders, direct_copies() >= 2, false, only_server);
        if (!relay) return std::nullopt;
        const int taken = fanout.copies.size() > before ? 0 : 1;
        move(*subscriber_of(id), std::move(relay), told);  // the vector may have grown
        return taken;
    }

    /// What `relay` is to pass on, all of it.
    Buffer forward_message(const PeerState& relay) const {
        wire::Forward forward{description.id, most(), {}};
        for (const Copy& copy : fanout.copies) {
            if (copy.relay.get() == &relay) forward.viewers.push_back(copy.peer->id);
        }
        return wire::encode_control(forward);
    }

    /// Counts a change rate control made and passes it on; a cut that starts
    /// a run is noted with `why()` it was made.
    template <typename Why>
    std::optional<uint32_t> count(std::optional<uint32_t> bitrate, uint32_t before, Timestamp now,
                                  Why&& why) {
        if (!bitrate) return bitrate;
        if (*bitrate >= before) {
            stats.bitrate_raises += 1;
            return bitrate;
        }
        stats.bitrate_cuts += 1;
        if (cuts) {
            cuts->last = now;
            cuts->lowest = std::min(cuts->lowest, *bitrate);
            cuts->count += 1;
        } else {
            cuts = Cuts{now, now, before, *bitrate, 1};
            notes.push_back("stream " + std::to_string(description.id) + ": bitrate cut from " +
                            media_session_detail::bitrate_text(before) + " to " +
                            media_session_detail::bitrate_text(*bitrate) + ": " + why());
        }
        return bitrate;
    }

    /// A run of cuts that has settled noted: where the bitrate is now.
    void settle(Timestamp now) {
        if (!cuts || now - cuts->last < media_session_detail::kCutsSettle) return;
        char text[192];
        std::snprintf(text, sizeof text,
                      "stream %u: bitrate at %s, %u cut(s) in %.1f s since %s (the lowest %s)",
                      unsigned(description.id),
                      media_session_detail::bitrate_text(rate->target()).c_str(), cuts->count,
                      std::chrono::duration<double>(cuts->last - cuts->first).count(),
                      media_session_detail::bitrate_text(cuts->before).c_str(),
                      media_session_detail::bitrate_text(cuts->lowest).c_str());
        notes.emplace_back(text);
        cuts.reset();
    }

    // One encoder feeds the entire group. Give an isolated, direct viewer a short
    // repair window only while an independent viewer demonstrably gets the video.
    // Never ignore simultaneous pressure, a forwarding constraint or a full uplink.
    uint32_t isolated_loss_floor(Copy& copy, const PathSignal& path, Timestamp now, bool overloaded,
                                 bool limited) {
        using namespace std::chrono_literals;
        if (!rate->limits().protect_single_viewer_loss) return 0;
        const auto recent_pressure = [now](const Copy& c) {
            return c.pressure_at && now - *c.pressure_at < 1s;
        };
        if (overloaded) {
            if (!recent_pressure(copy)) copy.pressure_since = now;
            copy.pressure_at = now;
            copy.healthy_at.reset();
        } else if (!path.starting && path.since > 0ms && path.since <= 400ms &&
                   path.carried.value_or(0) >= 1'500'000) {
            copy.healthy_at = now;
        }
        if (!overloaded || limited || fanout.copies.size() < 2) return 0;
        bool healthy = false;
        for (const Copy& other : fanout.copies) {
            if (!other.direct() || other.peer->is_forwarder() || other.forwarding_budget) return 0;
            if (&other == &copy) continue;
            if (other.backpressured || recent_pressure(other)) return 0;
            if (other.healthy_at && now - *other.healthy_at <= 400ms) healthy = true;
        }
        if (!healthy) return 0;
        const auto elapsed = now - *copy.pressure_since;
        if (elapsed == 0ms)
            notes.push_back("stream " + std::to_string(description.id) +
                            ": isolated viewer pressure, holding shared bitrate");
        if (elapsed < 1200ms) return rate->target();
        // Don't starve a persistently slow viewer. Soften cuts for a few seconds
        // before reverting to normal control, even if its neighbours remain clear.
        return elapsed < 6s ? 1'800'000u : 0u;
    }

    /// Rate control hears a sample of `subscriber`'s path — from here, or as
    /// its relay told — of which a copy may take at most `uplink` where the
    /// uplink they all go through is known.
    std::optional<uint32_t> follow(Copy& subscriber, PathSignal path,
                                   std::optional<uint64_t> uplink, Timestamp now) {
        if (uplink) path.capacity = std::min(path.capacity.value_or(*uplink), *uplink);
        subscriber.capacity = path.capacity;
        subscriber.carried = path.carried;
        settle(now);
        const uint32_t before = rate->target();
        const bool backpressured = std::exchange(subscriber.backpressured, false);
        if (subscriber.forwarding_budget) {
            if (auto capped = rate->limit_target(*subscriber.forwarding_budget)) {
                return count(capped, before, now, [&] {
                    return "forwarder's share " + media_session_detail::bitrate_text(
                                                      double(*subscriber.forwarding_budget));
                });
            }
        }
        const bool overloaded = backpressured || rate->overused(path);
        const uint32_t floor =
            isolated_loss_floor(subscriber, path, now, overloaded, uplink.has_value());
        if (overloaded) {
            if (floor >= before) return std::nullopt;
            return count(rate->on_overuse(now, path, floor), before, now, [&] {
                const std::string peer = subscriber.peer->id.short_hex();
                return backpressured ? "the queue to " + peer + " filled up"
                       : path.expired
                           ? "frames expired on the way to " + peer
                           : "frames waited " + media_session_detail::ms_text(path.queue_delay) +
                                 " to go to " + peer;
            });
        }
        // Raised no further than the narrowest path is known to carry; past
        // where one filled up, by more than a step once it carried more.
        const auto least = [](std::optional<uint64_t> a, std::optional<uint64_t> b) {
            return a && b ? std::min(a, b) : a ? a : b;
        };
        std::optional<uint64_t> capacity;
        std::optional<uint64_t> carried;
        std::optional<uint64_t> forwarding_budget;
        for (const Copy& other : fanout.copies) {
            // A clear sample from another viewer cannot grow the queue we just spared.
            if (rate->limits().protect_single_viewer_loss && fanout.copies.size() > 1 &&
                other.pressure_at && now - *other.pressure_at < std::chrono::seconds(1))
                return std::nullopt;
            capacity = least(capacity, other.capacity);
            carried = least(carried, other.carried);
            forwarding_budget = least(forwarding_budget, other.forwarding_budget);
        }
        return count(rate->on_clear(now, capacity, carried, forwarding_budget), before, now,
                     [] { return std::string(); });
    }

    /// Nobody watches any more: the next viewer starts afresh. Neither a cut
    /// nor a raise: no path asked for it.
    std::optional<uint32_t> restart_if_unwatched() {
        if (!rate || !fanout.copies.empty()) return std::nullopt;
        cuts.reset();
        return rate->restart();
    }
};

struct MediaSession::IncomingStream {
    IncomingStream(StreamDescription d, FrameTracker::Config config)
        : description(std::move(d)), tracker(config) {}

    /// Held while frames are handed to the handler, so that they leave one at
    /// a time and in order whichever thread made them ready. Always taken
    /// before `mutex`, never while holding it.
    std::mutex delivery;
    /// Its slot in the tags of the frames this node passes on; 0 until it
    /// first does. Set under the session's mutex_.
    std::atomic<uint16_t> relay_slot{0};
    std::mutex mutex;  ///< guards everything below
    StreamDescription description;
    bool subscribed = false;
    FrameTracker tracker;
    uint64_t bytes = 0;
    uint64_t opened = 0;    ///< frames sealed, and opened
    uint64_t unopened = 0;  ///< frames dropped unread

    /// This node passes the stream on to the viewers its sender handed it
    /// (Forward): the copies of `relayed`, none while it passes it on to nobody.
    Fanout relayed;
    /// The most the stream may take, as its sender said; 0: not rate-controlled.
    uint32_t relayed_most = 0;
    std::optional<Timestamp> keyframe_asked;  ///< of the sender, for those it passes it on to

    /// The pictures' freezes, for the log: each from the frames turning
    /// undecodable — a reference lost, or the player giving up on them — to
    /// the keyframe that ends it.
    struct Freezes {
        bool decoded = false;  ///< the frames could be decoded since subscribing
        std::optional<Timestamp> since;
        uint64_t lost_then = 0;  ///< the tracker's count when last decodable
        std::optional<Timestamp> told;
        uint32_t untold = 0;  ///< ended since the last told
        Duration longest_untold{};
    };
    Freezes freezes;

    /// What the log is to hear of the freezes as of `now`: one that ended,
    /// told at most once a kFreezesTold, those since the last told with it or
    /// on their own once that has passed. Under `mutex`.
    std::optional<std::string> note_freezes(const PeerId& peer, Timestamp now) {
        if (!subscribed || description.kind() != MediaKind::Video) return std::nullopt;
        Freezes& f = freezes;
        // Made only for a line told: this runs for every frame that arrives.
        const auto stream = [&] {
            return "stream " + std::to_string(description.id) + " of " + peer.short_hex();
        };
        if (!tracker.decodable()) {
            if (f.decoded && !f.since) f.since = now;
            return std::nullopt;
        }
        f.decoded = true;
        const uint64_t lost = tracker.stats().lost - f.lost_then;
        f.lost_then = tracker.stats().lost;
        const bool may_tell = !f.told || now - *f.told >= media_session_detail::kFreezesTold;
        if (!f.since) {
            if (f.untold == 0 || !may_tell) return std::nullopt;
            std::string text = stream() + ": " + std::to_string(f.untold) +
                               " freeze(s) more, the longest " +
                               media_session_detail::ms_text(f.longest_untold);
            f.told = now;
            f.untold = 0;
            f.longest_untold = {};
            return text;
        }
        const Duration lasted = now - *f.since;
        f.since.reset();
        if (!may_tell) {
            f.untold += 1;
            f.longest_untold = std::max(f.longest_untold, lasted);
            return std::nullopt;
        }
        std::string text = stream() + ": pictures again after " +
                           media_session_detail::ms_text(lasted) + " frozen, " +
                           (lost > 0 ? std::to_string(lost) + " frame(s) lost"
                                     : std::string("the player gave up on its frames"));
        if (f.untold > 0) {
            text += "; " + std::to_string(f.untold) + " freeze(s) before it since the last told," +
                    " the longest " + media_session_detail::ms_text(f.longest_untold);
        }
        f.told = now;
        f.untold = 0;
        f.longest_untold = {};
        return text;
    }
};

}  // namespace ratcast
