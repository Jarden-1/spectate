#pragma once

#include "ratcast/session/media_session.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <deque>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <utility>
#include <vector>

#include "wire/frame_codec.h"
#include "wire/message.h"

namespace ratcast::test {
using namespace std::chrono_literals;

inline PeerId make_peer(uint8_t seed) {
    std::array<uint8_t, 32> key{};
    key.fill(seed);
    return PeerId::from_public_key(key.data(), key.size());
}

struct Message {
    PeerId from;
    PeerId to;
    Buffer bytes;
    bool live = false;
    uint64_t tag = 0;  ///< a live message's, for its outcome
    /// A live message's: when it is due, as librats tells a receiver.
    std::optional<Timestamp> deadline = std::nullopt;
};

/// The number of the frame a live message carries.
inline FrameNumber number_of(const Message& m) {
    return wire::read_frame_header(m.bytes.bytes())->info.number;
}

/// The wire between every session in a test.
class Hub {
public:
    std::deque<Message> queue;
    std::map<PeerId, MediaSession*> sessions;
    /// Live messages it returns true for are lost.
    std::function<bool(const Message&)> lose;
    /// Live messages it returns true for stay on their way, in `held`, until
    /// release().
    std::function<bool(const Message&)> hold;
    std::deque<Message> held;
    /// Control messages delivered, by kind.
    std::map<wire::MessageKind, int> delivered;

    /// Deliver everything queued, including what deliveries queue in turn.
    void deliver_all() {
        while (!queue.empty()) deliver_front();
    }

    /// Deliver what is queued now; what deliveries queue in turn waits.
    void deliver_queued() {
        for (size_t n = queue.size(); n > 0; --n) deliver_front();
    }

    void deliver_front() {
        Message m = std::move(queue.front());
        queue.pop_front();
        if (m.live && hold && hold(m)) {
            held.push_back(std::move(m));
            return;
        }
        const bool lost = m.live && lose && lose(m);
        if (!m.live) ++delivered[*wire::peek_kind(m.bytes.bytes())];
        if (!lost) sessions.at(m.to)->on_message(m.from, m.bytes.bytes(), m.deadline);
        if (m.live && m.tag != 0) sessions.at(m.from)->on_live_outcome(m.to, m.tag, !lost);
    }

    /// Deliver what was held, and stop holding.
    void release() {
        hold = nullptr;
        while (!held.empty()) {
            queue.push_front(std::move(held.back()));
            held.pop_back();
        }
        deliver_all();
    }

    /// Live messages queued right now, in reverse order: what a path that
    /// repairs the earlier ones late looks like.
    void reverse_live() {
        std::vector<Message> live;
        std::deque<Message> rest;
        for (Message& m : queue) {
            if (m.live) {
                live.push_back(std::move(m));
            } else {
                rest.push_back(std::move(m));
            }
        }
        std::ranges::reverse(live);
        for (Message& m : live) rest.push_back(std::move(m));
        queue = std::move(rest);
    }
};

class Endpoint final : public MediaNetwork {
public:
    Endpoint(Hub& hub, Clock& clock, PeerId self)
        : hub_(hub), clock_(clock), self_(std::move(self)) {}

    void send_reliable(const PeerId& peer, const Buffer& message) override {
        hub_.queue.push_back({self_, peer, message, false});
    }
    bool send_live(const PeerId& peer, const Buffer& message, Duration lifetime, uint64_t tag,
                   LiveRank rank) override {
        EXPECT_GT(lifetime, Duration::zero());
        lifetimes.push_back(lifetime);
        tags.push_back(tag);
        ranks.push_back(rank);
        hub_.queue.push_back({self_, peer, message, true, tag, clock_.now() + lifetime});
        return !full_.contains(peer);
    }
    bool writable(const PeerId& peer) const override { return !full_.contains(peer); }
    size_t max_live_message() const override { return 64 * 1024; }
    PeerId local_id() const override { return self_; }
    bool relayed(const PeerId& peer) const override { return carried.contains(peer); }
    void set_send_ceiling(const PeerId& peer, uint64_t bits_per_second) override {
        if (bits_per_second == 0) {
            ceilings.erase(peer);
        } else {
            ceilings[peer] = bits_per_second;
        }
    }

    /// The send ceilings set, by peer.
    std::map<PeerId, uint64_t> ceilings;
    /// The peers a server carries the connection to (MediaNetwork::relayed()).
    std::set<PeerId> carried;
    /// What each live message was given, in the order they were sent.
    std::vector<Duration> lifetimes;
    std::vector<uint64_t> tags;
    std::vector<LiveRank> ranks;

    /// Make `peer`'s queue look full, or drained.
    void set_full(const PeerId& peer, bool full) {
        if (full) {
            full_.insert(peer);
        } else {
            full_.erase(peer);
        }
    }

private:
    Hub& hub_;
    Clock& clock_;
    PeerId self_;
    std::set<PeerId> full_;
};

/// One participant: a session, its network endpoint and what its handlers saw.
struct Party {
    Party(Hub& hub, Clock& clock, uint8_t seed, SessionConfig config = {})
        : id(make_peer(seed)),
          endpoint(hub, clock, id),
          session(endpoint, clock, handlers(), config) {
        hub.sessions[id] = &session;
    }

    SessionHandlers handlers() {
        return SessionHandlers{
            .stream_announced = [this](const PeerId&,
                                       const StreamDescription& d) { announced.push_back(d); },
            .stream_withdrawn = [this](const PeerId&, StreamId s) { withdrawn.push_back(s); },
            .frame_received =
                [this](const PeerId&, EncodedFrame f) {
                    if (on_frame) on_frame(f);
                    frames.push_back(f.info.number);
                    payloads.push_back(f.payload);
                },
            .keyframe_needed = [this](StreamId) { ++keyframes_needed; },
            .bitrate_changed = [this](StreamId, uint32_t b) { bitrates.push_back(b); },
            .presence_changed = [this](const PeerId&,
                                       const Presence& p) { presences.push_back(p); },
            .said = [this](const ChatMessage& m) { said.push_back(m); },
            .file_asked = [this](const PeerId& p,
                                 const FileId& f) { files_asked.emplace_back(p, f); },
            .no_file = [this](const PeerId& p, const FileId& f) { no_files.emplace_back(p, f); },
        };
    }

    PeerId id;
    Endpoint endpoint;
    std::vector<StreamDescription> announced;
    std::vector<StreamId> withdrawn;
    std::vector<FrameNumber> frames;
    std::vector<Buffer> payloads;
    int keyframes_needed = 0;
    std::vector<uint32_t> bitrates;
    std::vector<Presence> presences;  ///< what peers said of themselves, in order
    std::vector<ChatMessage> said;    ///< messages new here, in order
    std::vector<std::pair<PeerId, FileId>> files_asked;
    std::vector<std::pair<PeerId, FileId>> no_files;
    std::function<void(const EncodedFrame&)> on_frame;
    MediaSession session;  // last: its handlers point at the members above
};

inline StreamDescription screen(StreamId id = 1) {
    StreamDescription d;
    d.id = id;
    d.codec = Codec::H264;
    d.format = VideoFormat{1920, 1080, 60, 1};
    d.lifetime = 150ms;
    d.label = "screen";
    return d;
}

inline StreamDescription mic(StreamId id = 3) {
    StreamDescription d;
    d.id = id;
    d.codec = Codec::Opus;
    d.format = AudioFormat{48'000, 1};
    d.lifetime = 100ms;
    d.label = "mic";
    return d;
}

inline StreamDescription feed(StreamId id = 4) {
    StreamDescription d;
    d.id = id;
    d.codec = Codec::MpegTs;
    d.format = DataFormat{};
    d.lifetime = 500ms;
    d.label = "feed";
    return d;
}

inline MutableBuffer payload_for(FrameNumber number, size_t size = 300) {
    MutableBuffer payload = allocate_frame_payload(size);
    uint8_t* bytes = payload.append(size);
    for (size_t i = 0; i < size; ++i) bytes[i] = static_cast<uint8_t>(number + i);
    return payload;
}

inline constexpr BitrateLimits kBitrate{.min = 250'000, .start = 2'000'000, .max = 8'000'000};

using Frames = std::vector<FrameNumber>;

using Bitrates = std::vector<uint32_t>;

inline PathStats path(uint64_t expired = 0) {
    PathStats s;
    s.valid = true;
    s.bandwidth_bps = 20'000'000;
    s.app_limited = true;
    s.srtt_us = 50'000;
    s.live_expired = expired;
    return s;
}

inline PathStats carried(uint64_t bytes, uint64_t expired = 0) {
    PathStats s = path(expired);
    s.bytes_delivered = bytes;
    return s;
}

}  // namespace ratcast::test
