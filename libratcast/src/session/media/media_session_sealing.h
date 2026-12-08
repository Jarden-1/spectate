#pragma once

#include "ratcast/session/media_session.h"

#include <algorithm>
#include <deque>
#include <mutex>
#include <unordered_set>
#include <utility>

#include "session/sframe.h"
#include "wire/control_codec.h"

namespace ratcast {

struct MediaSession::Sealing {
    /// The current and next keys, plus ones that can still open frames in flight.
    static constexpr size_t kKeysKept = 4;

    std::mutex mutex;  ///< guards everything below

    // This node's: the key it seals under, the one it is to from `from` on.
    struct Told {
        sframe::BaseKey base;
        sframe::Key key;
        Timestamp from{};
    };
    std::optional<Told> current;
    std::optional<Told> next;
    uint64_t next_kid = 0;
    uint64_t ctr = 0;  ///< the next frame's, under the current key
    /// The peers given the key, and so each new one.
    std::unordered_set<PeerId, PeerId::Hash> keyed;

    /// The keys peers gave this node, by peer, the newest last.
    std::unordered_map<PeerId, std::deque<sframe::Key>, PeerId::Hash> given;

    Told make(Timestamp from) {
        const sframe::BaseKey base = sframe::random_key();
        return Told{base, sframe::Key(next_kid++, base), from};
    }

    /// What tells a peer the keys: the one sealed under, and the next.
    std::vector<Buffer> messages() const {
        std::vector<Buffer> out;
        for (const std::optional<Told>* told : {&current, &next}) {
            if (*told) {
                out.push_back(
                    wire::encode_control(wire::FrameKey{(*told)->key.kid(), (*told)->base}));
            }
        }
        return out;
    }

    /// The key to seal a frame under now, and its CTR.
    std::pair<sframe::Key, uint64_t> take(Timestamp now) {
        std::lock_guard lock(mutex);
        if (next && now >= next->from) {
            current = std::move(next);
            next.reset();
            ctr = 0;
        }
        return {current->key, ctr++};
    }

    void keep(const PeerId& peer, uint64_t kid, const sframe::BaseKey& base) {
        std::lock_guard lock(mutex);
        std::deque<sframe::Key>& keys = given[peer];
        if (std::ranges::any_of(keys, [&](const sframe::Key& key) { return key.kid() == kid; }))
            return;
        keys.emplace_back(kid, base);
        if (keys.size() > kKeysKept) keys.pop_front();
    }

    std::optional<sframe::Key> of(const PeerId& peer, uint64_t kid) {
        std::lock_guard lock(mutex);
        const auto keys = given.find(peer);
        if (keys == given.end()) return std::nullopt;
        for (const sframe::Key& key : keys->second) {
            if (key.kid() == kid) return key;
        }
        return std::nullopt;
    }
};

}  // namespace ratcast
