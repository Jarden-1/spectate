// MediaSession end to end over an in-memory network, in virtual time: every
// message is queued, and delivered only when the test says so — which is
// where it drops, reorders or holds them. The sender hears what became of a
// live message as it is delivered or dropped.

#include "media_session_fixture.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "librats/util/logger.h"

#include "wire/control_codec.h"
#include "wire/frame_codec.h"
#include "wire/message.h"

using namespace ratcast;
using namespace ratcast::test;
using namespace std::chrono_literals;

namespace {

/// What the process logs while it lives, read back from a file of its own.
class LogCapture {
public:
    LogCapture()
        : path_(std::filesystem::path(::testing::TempDir()) /
                (std::string(::testing::UnitTest::GetInstance()->current_test_info()->name()) +
                 ".log")) {
        std::filesystem::remove(path_);
        librats::Logger& logger = librats::Logger::getInstance();
        logger.set_log_file_path(path_.string());
        logger.set_file_logging_enabled(true);
    }
    ~LogCapture() {
        librats::Logger::getInstance().set_file_logging_enabled(false);
        std::filesystem::remove(path_);
    }

    std::string text() const {
        std::ifstream file(path_);
        std::stringstream text;
        text << file.rdbuf();
        return text.str();
    }

private:
    std::filesystem::path path_;
};

class MediaSessionTest : public ::testing::Test {
protected:
    MediaSessionTest() {
        connect(sender, receiver);
        EXPECT_TRUE(sender.session.add_stream(screen()));
        hub.deliver_all();
    }

    void connect(Party& a, Party& b) {
        a.session.on_peer_connected(b.id);
        b.session.on_peer_connected(a.id);
    }

    void subscribe(Party& who, StreamId stream = 1) {
        ASSERT_TRUE(who.session.subscribe(sender.id, stream));
        hub.deliver_all();
    }

    /// Stream 2, rate-controlled.
    void add_rated_stream() {
        ASSERT_TRUE(sender.session.add_stream(screen(2), kBitrate));
        hub.deliver_all();
    }

    Result<void> send(FrameNumber number, bool keyframe, StreamId stream = 1) {
        FrameInfo info;
        info.number = number;
        info.keyframe = keyframe;
        info.capture_time = clock.now();
        if (!keyframe && number > 0) info.references = {number - 1};
        return sender.session.send_frame(stream, info, payload_for(number));
    }

    /// Let `d` pass. What is already in flight arrives first: the network is
    /// fast, it is the time in between that the test is about.
    void advance(Duration d) {
        hub.deliver_all();
        clock.advance(d);
        sender.session.tick();
        receiver.session.tick();
        hub.deliver_all();
    }

    ManualClock clock{Timestamp{100s}};
    Hub hub;
    /// Every copy from the sender: its viewers here are not connected to each
    /// other, and the tree is TreeTest's.
    Party sender{hub, clock, 1, SessionConfig{.relays = false}};
    Party receiver{hub, clock, 2};
};

/// A path the sender does not fill, `expired` live messages since it opened.
/// The same while the transport is still finding it, as BBR's Startup does.
PathStats starting_path(uint64_t expired) {
    PathStats s = path(expired);
    s.pacing_bps = s.bandwidth_bps * 277 / 100;
    return s;
}

}  // namespace

// ── Announcing ──────────────────────────────────────────────────────────────

TEST_F(MediaSessionTest, AnnouncesStreamsToConnectedPeers) {
    ASSERT_EQ(receiver.announced.size(), 1u);
    EXPECT_EQ(receiver.announced[0], screen());
}

TEST_F(MediaSessionTest, AnnouncesExistingStreamsToPeersThatConnectLater) {
    Party late(hub, clock, 3);
    connect(sender, late);
    hub.deliver_all();
    ASSERT_EQ(late.announced.size(), 1u);
    EXPECT_EQ(late.announced[0].label, "screen");
}

TEST_F(MediaSessionTest, AnnouncesChangesAndWithdrawals) {
    StreamDescription changed = screen();
    changed.format = VideoFormat{1280, 720, 30, 1};
    ASSERT_TRUE(sender.session.update_stream(changed));
    hub.deliver_all();
    ASSERT_EQ(receiver.announced.size(), 2u);
    EXPECT_EQ(receiver.announced[1], changed);

    sender.session.remove_stream(1);
    hub.deliver_all();
    EXPECT_EQ(receiver.withdrawn, std::vector<StreamId>{1});
    EXPECT_FALSE(receiver.session.subscribe(sender.id, 1));
}

TEST_F(MediaSessionTest, WhatPeersOfferIsWhatTheyAnnouncedAndHaveNotWithdrawn) {
    ASSERT_TRUE(sender.session.add_stream(screen(2)));
    StreamDescription changed = screen();
    changed.format = VideoFormat{1280, 720, 30, 1};
    ASSERT_TRUE(sender.session.update_stream(changed));
    Party other(hub, clock, 3);
    connect(other, receiver);
    ASSERT_TRUE(other.session.add_stream(mic()));
    hub.deliver_all();
    // By peer, then by id.
    std::vector<OfferedStream> offered{
        {sender.id, changed}, {sender.id, screen(2)}, {other.id, mic()}};
    if (other.id < sender.id) std::ranges::rotate(offered, offered.begin() + 2);
    EXPECT_EQ(receiver.session.offered(), offered);
    EXPECT_TRUE(sender.session.offered().empty()) << "its own are not offered to it";

    sender.session.remove_stream(1);
    hub.deliver_all();
    receiver.session.on_peer_disconnected(other.id);
    EXPECT_EQ(receiver.session.offered(), (std::vector<OfferedStream>{{sender.id, screen(2)}}));
}

TEST_F(MediaSessionTest, RefusesStreamsItCannotOffer) {
    StreamDescription invalid = screen(2);
    invalid.lifetime = 0ms;
    EXPECT_EQ(sender.session.add_stream(invalid).error(), Errc::InvalidArgument);
    EXPECT_EQ(sender.session.add_stream(screen(1)).error(), Errc::InvalidArgument);  // id in use
    EXPECT_EQ(sender.session.update_stream(screen(9)).error(), Errc::InvalidArgument);
}

// ── Subscribing and sending ─────────────────────────────────────────────────

TEST_F(MediaSessionTest, SubscriberStartsAtTheNextKeyframe) {
    EXPECT_EQ(sender.keyframes_needed, 0);
    subscribe(receiver);
    EXPECT_EQ(sender.keyframes_needed, 1);  // the new subscriber needs one

    ASSERT_TRUE(send(0, false));  // the encoder has not caught up yet
    ASSERT_TRUE(send(1, true));
    ASSERT_TRUE(send(2, false));
    hub.deliver_all();

    EXPECT_EQ(receiver.frames, (Frames{1, 2}));
    const auto stats = sender.session.outgoing_stats(1);
    ASSERT_TRUE(stats);
    EXPECT_EQ(stats->subscribers, 1u);
    EXPECT_EQ(stats->awaiting_keyframe, 1u);
    EXPECT_EQ(stats->messages, 2u);
}

TEST_F(MediaSessionTest, DeliversPayloadsIntact) {
    subscribe(receiver);
    ASSERT_TRUE(send(0, true));
    hub.deliver_all();
    ASSERT_EQ(receiver.payloads.size(), 1u);
    const MutableBuffer expected = payload_for(0);
    EXPECT_TRUE(std::ranges::equal(receiver.payloads[0].bytes(), expected.bytes()));
}

TEST_F(MediaSessionTest, SendsNothingWithoutSubscribers) {
    ASSERT_TRUE(send(0, true));
    EXPECT_TRUE(hub.queue.empty());

    subscribe(receiver);
    receiver.session.unsubscribe(sender.id, 1);
    hub.deliver_all();
    ASSERT_TRUE(send(1, true));
    EXPECT_TRUE(hub.queue.empty());
    EXPECT_TRUE(receiver.frames.empty());
}

TEST_F(MediaSessionTest, RefusesFramesItCannotSend) {
    ASSERT_TRUE(send(5, true));
    EXPECT_EQ(send(5, true).error(), Errc::InvalidArgument);  // numbers must increase
    EXPECT_EQ(send(4, true).error(), Errc::InvalidArgument);

    FrameInfo info;
    info.number = 6;
    EXPECT_EQ(sender.session.send_frame(99, info, payload_for(6)).error(), Errc::InvalidArgument);
    EXPECT_EQ(sender.session.send_frame(1, info, payload_for(6, 100 * 1024)).error(),
              Errc::InvalidArgument);  // past max_live_message
}

TEST_F(MediaSessionTest, HandsFramesOnInDecodeOrder) {
    subscribe(receiver);
    for (FrameNumber n = 0; n < 5; ++n) ASSERT_TRUE(send(n, n == 0));
    hub.reverse_live();
    hub.deliver_all();
    EXPECT_EQ(receiver.frames, (Frames{0, 1, 2, 3, 4}));
}

// ── Recovering ──────────────────────────────────────────────────────────────

TEST_F(MediaSessionTest, ALostReferenceBringsAKeyframe) {
    subscribe(receiver);
    ASSERT_TRUE(send(0, true));
    hub.deliver_all();
    advance(1s);  // well past the keyframe interval

    hub.lose = [](const Message&) { return true; };
    ASSERT_TRUE(send(1, false));
    EXPECT_EQ(sender.endpoint.ranks.back(), LiveRank::Frame);
    hub.deliver_all();
    hub.lose = nullptr;
    // The network gave frame 1 up: the receiver cannot decode what follows.
    EXPECT_EQ(sender.keyframes_needed, 2);
    ASSERT_TRUE(send(2, false));
    hub.deliver_all();
    EXPECT_EQ(receiver.frames, Frames{0});

    advance(150ms);  // the receiver gives frame 1 up as well, and asks
    EXPECT_EQ(sender.session.outgoing_stats(1)->keyframe_requests, 1u);
    ASSERT_TRUE(send(3, true));
    advance(1s);
    EXPECT_EQ(sender.keyframes_needed, 2);  // the one keyframe answers both
    EXPECT_EQ(receiver.frames, (Frames{0, 3}));

    const auto stats = receiver.session.incoming_stats(sender.id, 1);
    ASSERT_TRUE(stats);
    EXPECT_EQ(stats->frames.lost, 1u);
    EXPECT_EQ(stats->frames.undecodable, 1u);
}

TEST_F(MediaSessionTest, AFreezeIsLoggedAsTheKeyframeEndsIt) {
    const LogCapture log;
    subscribe(receiver);
    ASSERT_TRUE(send(0, true));
    hub.deliver_all();
    advance(1s);

    hub.lose = [](const Message&) { return true; };
    ASSERT_TRUE(send(1, false));
    hub.deliver_all();
    hub.lose = nullptr;
    ASSERT_TRUE(send(2, false));
    advance(150ms);  // frame 1 given up: frozen from here
    advance(250ms);
    EXPECT_EQ(log.text().find("pictures again"), std::string::npos) << log.text();
    ASSERT_TRUE(send(3, true));
    advance(10ms);
    EXPECT_NE(log.text().find("stream 1 of " + sender.id.short_hex() +
                              ": pictures again after 250 ms frozen, 1 frame(s) lost"),
              std::string::npos)
        << log.text();
}

TEST_F(MediaSessionTest, FreezesCloseTogetherAreLoggedTogether) {
    const LogCapture log;
    subscribe(receiver);
    ASSERT_TRUE(send(0, true));
    advance(1s);
    // A frame lost and the keyframe after it, from `number` on.
    const auto freeze = [&](FrameNumber number, Duration frozen) {
        hub.lose = [](const Message&) { return true; };
        ASSERT_TRUE(send(number, false));
        hub.deliver_all();
        hub.lose = nullptr;
        ASSERT_TRUE(send(number + 1, false));
        advance(150ms);
        advance(frozen);
        ASSERT_TRUE(send(number + 2, true));
        advance(10ms);
    };
    freeze(1, 200ms);
    freeze(4, 300ms);
    freeze(7, 100ms);
    const auto count = [&](std::string_view what) {
        const std::string text = log.text();
        size_t n = 0;
        for (size_t at = text.find(what); at != std::string::npos; at = text.find(what, at + 1))
            ++n;
        return n;
    };
    EXPECT_EQ(count("pictures again after"), 1u) << log.text();
    advance(5s);
    EXPECT_EQ(count("2 freeze(s) more, the longest 300 ms"), 1u) << log.text();
    advance(5s);
    EXPECT_EQ(count("freeze(s) more"), 1u) << log.text();
}

TEST_F(MediaSessionTest, AFrameGivenUpOnTheWayIsAKeyframeNeededAtOnce) {
    subscribe(receiver);
    ASSERT_TRUE(send(0, true));
    hub.deliver_all();
    EXPECT_EQ(sender.keyframes_needed, 1);
    ASSERT_EQ(sender.endpoint.tags.size(), 1u);
    EXPECT_NE(sender.endpoint.tags[0], 0u);  // the network is to say what became of it
    EXPECT_EQ(sender.endpoint.ranks[0], LiveRank::Keyframe);

    // Given up on right behind the keyframe: the receiver cannot decode what
    // follows, and the sender need not wait for it to say so.
    hub.lose = [](const Message&) { return true; };
    ASSERT_TRUE(send(1, false));
    hub.deliver_all();
    EXPECT_EQ(sender.keyframes_needed, 1);  // held back: a keyframe was just sent...
    advance(200ms);
    EXPECT_EQ(sender.keyframes_needed, 2);  // ...until min_keyframe_interval has passed

    // A frame given up on after a keyframe that went behind it is no loss.
    hub.lose = nullptr;
    ASSERT_TRUE(send(2, true));
    advance(1s);
    hub.lose = [](const Message& m) { return number_of(m) == 3; };
    ASSERT_TRUE(send(3, false));
    ASSERT_TRUE(send(4, true));
    hub.deliver_all();
    EXPECT_EQ(sender.keyframes_needed, 2);

    // Nor is what the path's samples say: they count what expired, not which.
    sender.session.on_peer_path(receiver.id, path(3));
    advance(1s);
    EXPECT_EQ(sender.keyframes_needed, 2);
}

// ── Audio ───────────────────────────────────────────────────────────────────

// Every audio frame decodes on its own: a subscriber starts at once, a lost
// frame costs only itself, and nobody asks for a keyframe.
TEST_F(MediaSessionTest, AnAudioStreamNeedsNoKeyframes) {
    ASSERT_TRUE(sender.session.add_stream(mic()));
    hub.deliver_all();
    subscribe(receiver, 3);
    EXPECT_EQ(sender.keyframes_needed, 0);

    hub.lose = [](const Message& m) { return number_of(m) == 4; };
    for (FrameNumber n = 0; n < 10; ++n) ASSERT_TRUE(send(n, true, 3));
    advance(1s);
    EXPECT_EQ(receiver.frames, (Frames{0, 1, 2, 3, 5, 6, 7, 8, 9}));
    EXPECT_EQ(sender.keyframes_needed, 0);
    EXPECT_EQ(sender.session.outgoing_stats(3)->keyframes_asked, 0u);

    // Every frame with the stream's own lifetime, none of them tagged: what
    // became of one changes nothing.
    for (Duration lifetime : sender.endpoint.lifetimes) EXPECT_EQ(lifetime, 100ms);
    for (uint64_t tag : sender.endpoint.tags) EXPECT_EQ(tag, 0u);
    for (LiveRank rank : sender.endpoint.ranks) EXPECT_EQ(rank, LiveRank::Sound);

    // Even a receiver that asks gets none.
    receiver.session.request_keyframe(sender.id, 3);
    advance(1s);
    EXPECT_EQ(sender.keyframes_needed, 0);
}

// Audio frames go on as they arrive, for a jitter buffer to put in order:
// waiting for a gap would take the time it has to wait for late frames.
TEST_F(MediaSessionTest, AudioFramesAreHandedOnAsTheyArrive) {
    ASSERT_TRUE(sender.session.add_stream(mic()));
    hub.deliver_all();
    subscribe(receiver, 3);
    for (FrameNumber n = 0; n < 4; ++n) ASSERT_TRUE(send(n, true, 3));
    hub.reverse_live();
    hub.deliver_all();
    EXPECT_EQ(receiver.frames, (Frames{3, 2, 1, 0}));
}

// A data stream is carried as sound is, ranked with the pictures: nothing in
// it is worth more than the rest.
TEST_F(MediaSessionTest, ADataStreamIsCarriedAsSoundIs) {
    ASSERT_TRUE(sender.session.add_stream(feed()));
    hub.deliver_all();
    subscribe(receiver, 4);
    hub.lose = [](const Message& m) { return number_of(m) == 2; };
    for (FrameNumber n = 0; n < 6; ++n) ASSERT_TRUE(send(n, true, 4));
    hub.reverse_live();
    advance(1s);
    EXPECT_EQ(receiver.frames, (Frames{5, 4, 3, 1, 0}));
    EXPECT_EQ(sender.keyframes_needed, 0);
    for (uint64_t tag : sender.endpoint.tags) EXPECT_EQ(tag, 0u);
    for (LiveRank rank : sender.endpoint.ranks) EXPECT_EQ(rank, LiveRank::Frame);
}

// ── Joining ─────────────────────────────────────────────────────────────────

// A fresh connection lets a keyframe through only over a few round trips: the
// first one a subscriber gets may come late rather than not at all, and the
// frames behind it as well, each still due after the one before it.
TEST_F(MediaSessionTest, AJoiningKeyframeAndTheFramesBehindItMayArriveLate) {
    sender.session.on_peer_path(receiver.id, path());  // a 50 ms round trip
    subscribe(receiver);
    ASSERT_TRUE(send(0, false));  // not for it: it waits for a keyframe
    for (FrameNumber n = 1; n <= 50; ++n) {
        ASSERT_TRUE(send(n, n == 1 || n == 30));
        clock.advance(10ms);
    }
    const std::vector<Duration>& lifetimes = sender.endpoint.lifetimes;
    ASSERT_EQ(lifetimes.size(), 50u);
    EXPECT_EQ(lifetimes[0], 150ms + 4 * 50ms);
    EXPECT_EQ(lifetimes[1], 345ms);  // half the 10 ms since
    for (size_t i = 1; i < lifetimes.size(); ++i) {
        EXPECT_GE(Duration{10ms} + lifetimes[i], lifetimes[i - 1]) << "frame " << i + 1;
    }
    EXPECT_EQ(lifetimes[29], 205ms) << "a later keyframe is no join";
    EXPECT_EQ(lifetimes.back(), 150ms);  // the stream's own
    hub.deliver_all();
    EXPECT_EQ(receiver.frames.size(), 50u);
}

TEST_F(MediaSessionTest, WhileItsKeyframeIsOnItsWayAJoiningReceiverAsksInVain) {
    subscribe(receiver);
    hub.hold = [](const Message&) { return true; };
    ASSERT_TRUE(send(0, true));
    advance(300ms);  // nothing came: the receiver asks for a keyframe
    EXPECT_EQ(sender.session.outgoing_stats(1)->keyframe_requests, 1u);
    EXPECT_EQ(sender.keyframes_needed, 1);  // the one subscribing asked for

    hub.release();
    EXPECT_EQ(receiver.frames, Frames{0});
    receiver.session.request_keyframe(sender.id, 1);  // its decoder failed, say
    hub.deliver_all();
    EXPECT_EQ(sender.keyframes_needed, 2);
}

TEST_F(MediaSessionTest, AJoiningKeyframeGivenUpOnIsSentAgain) {
    sender.session.on_peer_path(receiver.id, path());
    subscribe(receiver);
    hub.lose = [](const Message& m) { return number_of(m) == 0; };
    ASSERT_TRUE(send(0, true));
    hub.deliver_all();
    advance(200ms);  // min_keyframe_interval after the one subscribing asked for
    EXPECT_EQ(sender.keyframes_needed, 2);
    ASSERT_TRUE(send(1, false));  // of no use without frame 0: not sent
    ASSERT_TRUE(send(2, true));
    hub.deliver_all();
    EXPECT_EQ(receiver.frames, Frames{2});
    EXPECT_EQ(sender.endpoint.lifetimes, (std::vector<Duration>{350ms, 350ms}));
}

// A frame behind a joining keyframe still on its way is given up on: the
// keyframe asked for now goes right behind it, and is all that is needed.
TEST_F(MediaSessionTest, AFrameLostBehindAJoiningKeyframeIsAKeyframeNeededAtOnce) {
    sender.session.on_peer_path(receiver.id, path());
    subscribe(receiver);
    hub.hold = [](const Message& m) { return number_of(m) == 0; };
    hub.lose = [](const Message& m) { return number_of(m) == 1; };
    ASSERT_TRUE(send(0, true));
    ASSERT_TRUE(send(1, false));
    hub.deliver_all();
    EXPECT_EQ(sender.keyframes_needed, 1);  // held back: a keyframe was just sent...
    advance(200ms);
    EXPECT_EQ(sender.keyframes_needed, 2);  // ...until min_keyframe_interval has passed
    ASSERT_TRUE(send(2, true));
    EXPECT_EQ(sender.endpoint.lifetimes.back(), 250ms) << "not behind the joining keyframe";

    hub.release();
    advance(1s);
    EXPECT_EQ(sender.keyframes_needed, 2);
    EXPECT_EQ(receiver.frames, (Frames{0, 2}));
}

TEST_F(MediaSessionTest, KeyframeRequestsFromManyReceiversAreCoalesced) {
    Party other(hub, clock, 3);
    connect(sender, other);
    hub.deliver_all();
    subscribe(receiver);
    subscribe(other);
    EXPECT_EQ(sender.keyframes_needed, 1);  // the second subscriber's need is held back

    advance(100ms);
    EXPECT_EQ(sender.keyframes_needed, 1);
    advance(100ms);  // min_keyframe_interval has passed
    EXPECT_EQ(sender.keyframes_needed, 2);

    ASSERT_TRUE(send(0, true));
    hub.deliver_all();
    receiver.session.request_keyframe(sender.id, 1);  // its decoder failed on frame 0, say
    hub.deliver_all();
    EXPECT_EQ(sender.keyframes_needed, 2);  // ignored: too soon after a keyframe
    advance(250ms);                         // the receiver asks again, and now it counts
    EXPECT_EQ(sender.keyframes_needed, 3);

    other.session.request_keyframe(sender.id, 1);
    hub.deliver_all();
    EXPECT_EQ(sender.keyframes_needed, 3);  // held back: one was just asked for...
    ASSERT_TRUE(send(1, true));
    advance(1s);
    EXPECT_EQ(sender.keyframes_needed, 3);  // ...and the keyframe answers both
}

TEST_F(MediaSessionTest, AReceiverThatAsksForAKeyframeDropsWhatCannotDecode) {
    subscribe(receiver);
    ASSERT_TRUE(send(0, true));
    ASSERT_TRUE(send(1, false));
    hub.deliver_all();
    receiver.session.request_keyframe(sender.id, 1);
    ASSERT_TRUE(send(2, false));  // depends on what the decoder lost
    ASSERT_TRUE(send(3, true));
    ASSERT_TRUE(send(4, false));
    hub.deliver_all();
    EXPECT_EQ(receiver.frames, (Frames{0, 1, 3, 4}));
}

TEST_F(MediaSessionTest, AFullQueueCostsTheSubscriberFramesUntilAKeyframe) {
    subscribe(receiver);
    ASSERT_TRUE(send(0, true));
    advance(1s);

    sender.endpoint.set_full(receiver.id, true);
    ASSERT_TRUE(send(1, false));            // queued, but the queue is now full
    ASSERT_TRUE(send(2, false));            // dropped
    ASSERT_TRUE(send(3, false));            // dropped too, and useless without 2 anyway
    advance(1s);                            // still full when tick() polls it
    EXPECT_EQ(sender.keyframes_needed, 1);  // no keyframe into a full queue

    sender.endpoint.set_full(receiver.id, false);
    sender.session.on_peer_writable(receiver.id);
    ASSERT_TRUE(send(4, false));  // the subscriber can take frames again: it needs a keyframe
    EXPECT_EQ(sender.keyframes_needed, 2);
    ASSERT_TRUE(send(5, true));
    hub.deliver_all();

    EXPECT_EQ(receiver.frames, (Frames{0, 1, 5}));
    const auto stats = sender.session.outgoing_stats(1);
    EXPECT_EQ(stats->backpressure_drops, 1u);  // frame 2
    EXPECT_EQ(stats->awaiting_keyframe, 2u);   // frames 3 and 4
}

TEST_F(MediaSessionTest, ABlockedPeerIsPolledWhenTheEventNeverComes) {
    subscribe(receiver);
    ASSERT_TRUE(send(0, true));
    sender.endpoint.set_full(receiver.id, true);
    ASSERT_TRUE(send(1, false));
    sender.endpoint.set_full(receiver.id, false);
    advance(1s);  // tick() finds the peer writable again

    ASSERT_TRUE(send(2, true));
    hub.deliver_all();
    EXPECT_EQ(receiver.frames, (Frames{0, 1, 2}));
}

// ── Rate control ────────────────────────────────────────────────────────────

TEST_F(MediaSessionTest, RefusesBitrateLimitsThatAreNotValid) {
    EXPECT_EQ(sender.session.add_stream(screen(2), BitrateLimits{1, 3, 2}).error(),
              Errc::InvalidArgument);
}

TEST_F(MediaSessionTest, RateControlFollowsTheSubscribersPath) {
    add_rated_stream();
    subscribe(receiver, 2);
    EXPECT_EQ(sender.session.outgoing_stats(2)->bitrate, kBitrate.start);

    sender.session.on_peer_path(receiver.id, path());  // the first sample starts the clock
    clock.advance(1s);
    sender.session.on_peer_path(receiver.id, path());
    EXPECT_EQ(sender.bitrates, Bitrates{3'000'000});

    clock.advance(100ms);
    sender.session.on_peer_path(receiver.id, path(1));  // a frame expired
    EXPECT_EQ(sender.bitrates, (Bitrates{3'000'000, 2'550'000}));

    const auto stats = sender.session.outgoing_stats(2);
    EXPECT_EQ(stats->bitrate, 2'550'000u);
    EXPECT_EQ(stats->bitrate_raises, 1u);
    EXPECT_EQ(stats->bitrate_cuts, 1u);
    EXPECT_EQ(sender.session.outgoing_stats(1)->bitrate, 0u);  // not rate-controlled
}

TEST_F(MediaSessionTest, RateControlHearsOnlyItsSubscribersPaths) {
    add_rated_stream();
    sender.session.on_peer_path(receiver.id, path(1));
    EXPECT_TRUE(sender.bitrates.empty());
}

TEST_F(MediaSessionTest, FramesExpiringWhileTheTransportStartsAreNoOveruse) {
    add_rated_stream();
    subscribe(receiver, 2);
    sender.session.on_peer_path(receiver.id, starting_path(1));  // the joining keyframe
    EXPECT_TRUE(sender.bitrates.empty());

    clock.advance(100ms);
    sender.session.on_peer_path(receiver.id, path(2));
    EXPECT_EQ(sender.bitrates, Bitrates{1'700'000});
}

TEST_F(MediaSessionTest, AFullQueueIsOveruse) {
    add_rated_stream();
    subscribe(receiver, 2);
    sender.endpoint.set_full(receiver.id, true);
    ASSERT_TRUE(send(0, true, 2));  // queued, but the queue is now full
    sender.session.on_peer_path(receiver.id, path());
    EXPECT_EQ(sender.bitrates, Bitrates{1'700'000});
}

TEST_F(MediaSessionTest, ARunOfCutsIsLoggedAsItStartsAndAsItSettles) {
    const LogCapture log;
    add_rated_stream();
    subscribe(receiver, 2);
    sender.endpoint.set_full(receiver.id, true);
    ASSERT_TRUE(send(0, true, 2));
    sender.session.on_peer_path(receiver.id, path());
    EXPECT_NE(
        log.text().find("stream 2: bitrate cut from 2.00 Mbit/s to 1.70 Mbit/s: the queue to " +
                        receiver.id.short_hex() + " filled up"),
        std::string::npos)
        << log.text();

    // Another cut in the run is not told on its own.
    sender.endpoint.set_full(receiver.id, false);
    advance(1s);
    sender.session.on_peer_path(receiver.id, path(1));
    EXPECT_EQ(log.text().find("bitrate cut", log.text().find("bitrate cut") + 1), std::string::npos)
        << log.text();
    EXPECT_EQ(log.text().find("bitrate at"), std::string::npos) << log.text();

    advance(10s);
    sender.session.on_peer_path(receiver.id, path(1));
    EXPECT_NE(log.text().find("stream 2: bitrate at "), std::string::npos) << log.text();
    EXPECT_NE(log.text().find("2 cut(s) in 1.0 s since 2.00 Mbit/s"), std::string::npos)
        << log.text();
}

/// A path of 2 Mbit/s the sender keeps busy, `bytes` delivered and
/// `expired` live messages expired since it opened.
PathStats busy_path(uint64_t bytes, uint64_t expired = 0) {
    PathStats s = path(expired);
    s.bandwidth_bps = 2'000'000;
    s.app_limited = false;
    s.bytes_delivered = bytes;
    return s;
}

/// Stream 3 beside stream 2: a camera, at most a quarter of the screen.
constexpr BitrateLimits kCamera{.min = 100'000, .start = 500'000, .max = 2'000'000};

TEST_F(MediaSessionTest, StreamsToOnePeerShareItsPath) {
    add_rated_stream();
    ASSERT_TRUE(sender.session.add_stream(screen(3), kCamera));
    hub.deliver_all();
    subscribe(receiver, 2);
    subscribe(receiver, 3);

    // 2 Mbit/s delivered, and frames expired: together they come down to
    // 85% of it, the screen with four fifths, the camera with one.
    sender.session.on_peer_path(receiver.id, busy_path(0));
    clock.advance(100ms);
    sender.session.on_peer_path(receiver.id, busy_path(25'000, 1));
    EXPECT_EQ(sender.session.outgoing_stats(2)->bitrate, 1'360'000u);
    EXPECT_EQ(sender.session.outgoing_stats(3)->bitrate, 340'000u);
}

TEST_F(MediaSessionTest, AStreamThePeerDoesNotWatchTakesNoPartOfItsPath) {
    add_rated_stream();
    ASSERT_TRUE(sender.session.add_stream(screen(3), kCamera));
    hub.deliver_all();
    subscribe(receiver, 2);

    sender.session.on_peer_path(receiver.id, busy_path(0));
    clock.advance(100ms);
    sender.session.on_peer_path(receiver.id, busy_path(25'000, 1));
    EXPECT_EQ(sender.session.outgoing_stats(2)->bitrate, 1'700'000u);
    EXPECT_EQ(sender.session.outgoing_stats(3)->bitrate, kCamera.start);
}

/// A path the sender does not fill, wide on its own, that carried `bytes`
/// since it opened: one of several through the sender's uplink.
TEST_F(MediaSessionTest, RateControlRampsPastWhereThePathFilledUpOnlyOnceItCarriedWellPast) {
    add_rated_stream();
    subscribe(receiver, 2);
    sender.session.on_peer_path(receiver.id, busy_path(0));
    clock.advance(100ms);
    sender.session.on_peer_path(receiver.id, busy_path(25'000, 1));  // full at 2 Mbit/s

    // The encoder sends 1 Mbit/s of it: carefully on, +8% a step.
    uint64_t bytes = 25'000;
    for (int second = 0; second < 5; ++second) {
        clock.advance(1s);
        bytes += 125'000;
        sender.session.on_peer_path(receiver.id, carried(bytes));
    }
    EXPECT_EQ(sender.bitrates, (Bitrates{1'700'000, 1'836'000, 1'982'880, 2'141'510, 2'312'831}));

    // 2.4 Mbit/s got through: the path has grown.
    clock.advance(1s);
    bytes += 300'000;
    sender.session.on_peer_path(receiver.id, carried(bytes));
    EXPECT_EQ(sender.bitrates.back(), 3'469'247u);
}

TEST_F(MediaSessionTest, CopiesThroughAFullUplinkShareIt) {
    Party other(hub, clock, 3);
    connect(sender, other);
    add_rated_stream();
    subscribe(receiver, 2);
    subscribe(other, 2);

    // Each path wide on its own, but both lose frames at once with 3 Mbit/s
    // through each: the uplink they share is full at 6.
    for (Party* to : {&receiver, &other}) sender.session.on_peer_path(to->id, carried(0));
    clock.advance(100ms);
    sender.session.on_peer_path(receiver.id, carried(37'500, 1));
    EXPECT_FALSE(sender.session.uplink_capacity());  // one path alone is its own
    sender.session.on_peer_path(other.id, carried(37'500, 1));
    EXPECT_EQ(sender.session.uplink_capacity(), 6'000'000u);
    EXPECT_EQ(sender.bitrates, Bitrates{1'700'000});
    // Each path sent no faster than its half of it, bursts and all.
    using Ceilings = std::map<PeerId, uint64_t>;
    EXPECT_EQ(sender.endpoint.ceilings,
              (Ceilings{{receiver.id, 3'000'000}, {other.id, 3'000'000}}));

    // Climbing again, no higher than its part: 85% of 3 Mbit/s a copy, less
    // the 10% any raise leaves.
    uint64_t bytes = 37'500;
    for (int second = 0; second < 4; ++second) {
        clock.advance(1s);
        bytes += 150'000;
        for (Party* to : {&receiver, &other})
            sender.session.on_peer_path(to->id, carried(bytes, 1));
    }
    EXPECT_EQ(sender.bitrates, (Bitrates{1'700'000, 2'295'000}));

    // A third viewer: three copies through it, down before its keyframe.
    Party third(hub, clock, 4);
    connect(sender, third);
    hub.deliver_all();
    subscribe(third, 2);
    EXPECT_EQ(sender.bitrates, (Bitrates{1'700'000, 2'295'000, 1'530'000}));
    // And each path to a third of the uplink, as its samples come.
    sender.session.on_peer_path(third.id, carried(0));
    EXPECT_EQ(sender.endpoint.ceilings,
              (Ceilings{{receiver.id, 2'000'000}, {other.id, 2'000'000}, {third.id, 2'000'000}}));

    // A minute after it was found full, the uplink is forgotten, and so are
    // the ceilings: rate control finds it again if it is still there.
    clock.advance(SharedUplink::kMemory + 1s);
    sender.session.on_peer_path(receiver.id, carried(bytes));
    EXPECT_FALSE(sender.session.uplink_capacity());
    EXPECT_TRUE(sender.endpoint.ceilings.empty());
}

TEST_F(MediaSessionTest, CopiesComeDownAsTheUplinksQueueBuildsBeforeItOverflows) {
    Party other(hub, clock, 3);
    connect(sender, other);
    add_rated_stream();
    subscribe(receiver, 2);
    subscribe(other, 2);

    // 2 Mbit/s through each, and the round trips rising together, two
    // samples running: 4 Mbit/s fill the uplink, nothing expired yet.
    uint64_t bytes = 0;
    for (uint32_t rtt : {50'000u, 80'000u, 85'000u}) {
        for (Party* to : {&receiver, &other}) {
            PathStats s = carried(bytes);
            s.srtt_us = rtt;
            sender.session.on_peer_path(to->id, s);
        }
        clock.advance(100ms);
        bytes += 25'000;
    }
    EXPECT_EQ(sender.session.uplink_capacity(), 4'000'000u);
    // Each copy at once to its part: 85% of 2 Mbit/s, less 10%.
    EXPECT_EQ(sender.bitrates, Bitrates{1'530'000});
}

TEST_F(MediaSessionTest, AnUplinkIsNotFullWhenOnlySomeOfItsPathsAre) {
    Party other(hub, clock, 3);
    connect(sender, other);
    add_rated_stream();
    subscribe(receiver, 2);
    subscribe(other, 2);
    for (Party* to : {&receiver, &other}) sender.session.on_peer_path(to->id, carried(0));
    clock.advance(100ms);
    sender.session.on_peer_path(receiver.id, carried(37'500, 1));
    sender.session.on_peer_path(other.id, carried(37'500));
    EXPECT_FALSE(sender.session.uplink_capacity());
}

TEST_F(MediaSessionTest, AStreamNobodyWatchesStartsAfresh) {
    add_rated_stream();
    subscribe(receiver, 2);
    sender.session.on_peer_path(receiver.id, path(1));
    receiver.session.unsubscribe(sender.id, 2);
    hub.deliver_all();
    EXPECT_EQ(sender.bitrates, (Bitrates{1'700'000, kBitrate.start}));

    subscribe(receiver, 2);
    sender.session.on_peer_path(receiver.id, path(2));
    sender.session.on_peer_disconnected(receiver.id);
    EXPECT_EQ(sender.bitrates, (Bitrates{1'700'000, kBitrate.start, 1'700'000, kBitrate.start}));
    EXPECT_EQ(sender.session.outgoing_stats(2)->bitrate_cuts, 2u);  // the restarts are not
    EXPECT_EQ(sender.session.outgoing_stats(2)->bitrate_raises, 0u);
}

// ── Who is who ──────────────────────────────────────────────────────────────

TEST_F(MediaSessionTest, APresenceIsToldToEveryPeerNowAndAsTheyConnect) {
    const Presence ann{"Ann", true, false};
    ASSERT_TRUE(sender.session.set_presence(ann));
    hub.deliver_all();
    EXPECT_EQ(receiver.presences, std::vector{ann});
    EXPECT_EQ(receiver.session.presence(sender.id), ann);
    EXPECT_FALSE(sender.session.presence(receiver.id)) << "the receiver said nothing";

    Party late(hub, clock, 3);
    connect(sender, late);
    hub.deliver_all();
    EXPECT_EQ(late.session.presence(sender.id), ann);

    // A change, to everyone.
    const Presence unmuted{"Ann", false, false};
    ASSERT_TRUE(sender.session.set_presence(unmuted));
    hub.deliver_all();
    EXPECT_EQ(receiver.session.presence(sender.id), unmuted);
    EXPECT_EQ(late.session.presence(sender.id), unmuted);
    EXPECT_EQ(receiver.presences.size(), 2u);
}

TEST_F(MediaSessionTest, APresenceTellsWhatItsPeerDecodes) {
    const Presence phone{"Ann", false, false, {Codec::H265, Codec::H264}};
    ASSERT_TRUE(receiver.session.set_presence(phone));
    hub.deliver_all();
    EXPECT_EQ(sender.session.presence(receiver.id), phone);
}

TEST_F(MediaSessionTest, AStreamsViewersAreItsSubscribers) {
    EXPECT_TRUE(sender.session.viewers(2).empty()) << "not offered";
    EXPECT_TRUE(sender.session.viewers(1).empty()) << "offered, watched by nobody";
    subscribe(receiver);
    EXPECT_EQ(sender.session.viewers(1), std::vector{receiver.id});
    receiver.session.unsubscribe(sender.id, 1);
    hub.deliver_all();
    EXPECT_TRUE(sender.session.viewers(1).empty());
}

TEST_F(MediaSessionTest, APresenceIsToldAgainWhenALinkLostARace) {
    ASSERT_TRUE(sender.session.set_presence({"Ann"}));
    hub.queue.clear();  // went with the link that lost
    sender.session.on_peer_rerouted(receiver.id);
    hub.deliver_all();
    EXPECT_EQ(receiver.session.presence(sender.id), Presence{"Ann"});
}

TEST_F(MediaSessionTest, APresenceIsForgottenWithItsPeer) {
    ASSERT_TRUE(sender.session.set_presence({"Ann"}));
    hub.deliver_all();
    receiver.session.on_peer_disconnected(sender.id);
    EXPECT_FALSE(receiver.session.presence(sender.id));
}

TEST_F(MediaSessionTest, RefusesAPresenceThatIsNotValid) {
    EXPECT_EQ(sender.session.set_presence({"a\nb"}).error(), Errc::InvalidArgument);
    hub.deliver_all();
    EXPECT_TRUE(receiver.presences.empty());
}

// ── What is said ────────────────────────────────────────────────────────────

namespace {

constexpr WallTime kNoon{std::chrono::hours(482'000)};

std::vector<std::string> texts(const std::vector<ChatMessage>& messages) {
    std::vector<std::string> out;
    for (const ChatMessage& m : messages) out.push_back(m.text);
    return out;
}

}  // namespace

TEST_F(MediaSessionTest, WhatIsSaidGoesToEveryPeerByWhoSaidIt) {
    ASSERT_TRUE(sender.session.set_presence({"Ann"}));
    const Result<ChatMessage> hello = sender.session.say("hello\nthere", kNoon);
    ASSERT_TRUE(hello);
    EXPECT_EQ(hello->author, sender.id);
    EXPECT_EQ(hello->name, "Ann");
    EXPECT_EQ(hello->sent, kNoon);
    hub.deliver_all();

    ASSERT_EQ(receiver.said.size(), 1u);
    EXPECT_EQ(receiver.said[0], *hello);
    EXPECT_EQ(receiver.session.chat(), std::vector{*hello});
    EXPECT_EQ(sender.session.chat(), std::vector{*hello});
    EXPECT_TRUE(sender.said.empty()) << "its own is what say() returns";
}

TEST_F(MediaSessionTest, WhatOneSaysAtOnceIsToldApartAndInOrder) {
    ASSERT_TRUE(sender.session.say("one", kNoon));
    ASSERT_TRUE(sender.session.say("two", kNoon));
    ASSERT_TRUE(sender.session.say("three", kNoon - 1s)) << "its clock went back";
    hub.deliver_all();
    const std::vector<ChatMessage> chat = receiver.session.chat();
    EXPECT_EQ(texts(chat), (std::vector<std::string>{"one", "two", "three"}));
    EXPECT_LT(chat[0].sent, chat[1].sent);
    EXPECT_LT(chat[1].sent, chat[2].sent);
}

TEST_F(MediaSessionTest, OneThatComesLaterIsToldWhatWasSaidOnceByEach) {
    ASSERT_TRUE(sender.session.set_presence({"Ann"}));
    ASSERT_TRUE(receiver.session.set_presence({"Bob"}));
    ASSERT_TRUE(sender.session.say("first", kNoon));
    hub.deliver_all();
    ASSERT_TRUE(receiver.session.say("second", kNoon + 1s));
    hub.deliver_all();

    // Ann renamed herself since: what was said keeps the name it was said by.
    ASSERT_TRUE(sender.session.set_presence({"Annie"}));
    Party late(hub, clock, 3);
    connect(sender, late);
    connect(receiver, late);
    hub.deliver_all();

    EXPECT_EQ(texts(late.said), (std::vector<std::string>{"first", "second"}))
        << "told by both, each once";
    EXPECT_EQ(late.session.chat(), sender.session.chat());
    EXPECT_EQ(late.session.chat()[0].author, sender.id);
    EXPECT_EQ(late.session.chat()[0].name, "Ann");
    EXPECT_EQ(late.session.chat()[1].author, receiver.id);
    EXPECT_EQ(late.session.chat()[1].name, "Bob");
    EXPECT_TRUE(sender.said.size() == 1 && receiver.said.size() == 1)
        << "nothing new to those who were there";
}

TEST_F(MediaSessionTest, WhatWasSaidWhileAwayIsToldOnComingBack) {
    receiver.session.on_peer_disconnected(sender.id);
    sender.session.on_peer_disconnected(receiver.id);
    ASSERT_TRUE(sender.session.say("while you were out", kNoon));
    hub.deliver_all();
    EXPECT_TRUE(receiver.said.empty());

    connect(sender, receiver);
    hub.deliver_all();
    EXPECT_EQ(texts(receiver.said), std::vector<std::string>{"while you were out"});

    // A link that lost a race asks again: nothing new.
    sender.session.on_peer_rerouted(receiver.id);
    receiver.session.on_peer_rerouted(sender.id);
    hub.deliver_all();
    EXPECT_EQ(receiver.said.size(), 1u);
    EXPECT_GE(hub.delivered[wire::MessageKind::ChatTold], 2);
}

TEST_F(MediaSessionTest, KeepsTheLastThatWasSaid) {
    Party forgetful(hub, clock, 3, SessionConfig{.chat_kept = 2});
    connect(sender, forgetful);
    for (int i = 0; i < 3; ++i) {
        ASSERT_TRUE(sender.session.say(std::to_string(i), kNoon + std::chrono::seconds(i)));
    }
    hub.deliver_all();
    EXPECT_EQ(texts(forgetful.session.chat()), (std::vector<std::string>{"1", "2"}));
    EXPECT_EQ(sender.session.chat().size(), 3u);
}

TEST_F(MediaSessionTest, NothingIsSaidToNorHeardFromThoseNotEntitled) {
    Party server(hub, clock, 9, SessionConfig{.forwarder = true});
    Party stranger(hub, clock, 8);
    Party picky(hub, clock, 4,
                SessionConfig{.entitled = [&](const PeerId& p) { return p != stranger.id; }});
    ASSERT_TRUE(sender.session.say("before", kNoon));
    for (Party* other : {&server, &stranger}) connect(picky, *other);
    connect(picky, sender);
    hub.deliver_all();
    ASSERT_EQ(texts(picky.said), std::vector<std::string>{"before"});

    ASSERT_TRUE(picky.session.say("to members", kNoon + 1s));
    ASSERT_TRUE(stranger.session.say("let me in", kNoon + 2s));
    hub.deliver_all();
    EXPECT_TRUE(stranger.said.empty()) << "neither told nor said to";
    EXPECT_TRUE(server.said.empty());
    EXPECT_TRUE(server.session.chat().empty()) << "a forwarder keeps nothing";
    EXPECT_EQ(texts(picky.session.chat()), (std::vector<std::string>{"before", "to members"}));
    EXPECT_EQ(server.session.say("hi", kNoon).error(), Errc::Unsupported);

    // A server not known for one yet is asked, and answers nothing.
    EXPECT_EQ(hub.delivered[wire::MessageKind::ChatTold], 1) << "the sender's, to picky";
}

TEST_F(MediaSessionTest, FilesAreToldWithWhatWasSaidAndAskedOfWhoeverHasThem) {
    ChatAttachment file{.name = "cat.jpg", .size = 123'456, .width = 640, .height = 480};
    file.id.fill(42);
    file.preview = {0xFF, 0xD8, 0xFF};
    const Result<ChatMessage> sent = sender.session.say("", kNoon, {file});
    ASSERT_TRUE(sent);
    hub.deliver_all();
    ASSERT_EQ(receiver.said.size(), 1u);
    EXPECT_EQ(receiver.said[0].attachments, std::vector{file});

    // One who comes later is told them too.
    Party late(hub, clock, 3);
    connect(receiver, late);
    hub.deliver_all();
    ASSERT_EQ(late.said.size(), 1u);
    EXPECT_EQ(late.said[0], *sent);

    // And asks for the file of whoever it likes: the session only carries the
    // asking and the answer that there is none.
    ASSERT_TRUE(late.session.ask_file(receiver.id, file.id));
    hub.deliver_all();
    ASSERT_EQ(receiver.files_asked.size(), 1u);
    EXPECT_EQ(receiver.files_asked[0], std::pair(late.id, file.id));
    receiver.session.no_file(late.id, file.id);
    hub.deliver_all();
    ASSERT_EQ(late.no_files.size(), 1u);
    EXPECT_EQ(late.no_files[0], std::pair(receiver.id, file.id));

    EXPECT_EQ(late.session.ask_file(sender.id, file.id).error(), Errc::Unavailable)
        << "not connected";
}

TEST_F(MediaSessionTest, FilesAreNeitherAskedOfNorByThoseNotEntitled) {
    Party server(hub, clock, 9, SessionConfig{.forwarder = true});
    Party stranger(hub, clock, 8);
    Party picky(hub, clock, 4,
                SessionConfig{.entitled = [&](const PeerId& p) { return p != stranger.id; }});
    for (Party* other : {&server, &stranger}) connect(picky, *other);
    FileId id{};
    id.fill(1);
    EXPECT_EQ(picky.session.ask_file(stranger.id, id).error(), Errc::InvalidArgument);
    EXPECT_EQ(server.session.ask_file(picky.id, id).error(), Errc::Unsupported);
    ASSERT_TRUE(stranger.session.ask_file(picky.id, id));
    hub.deliver_all();
    EXPECT_TRUE(picky.files_asked.empty());
}

TEST_F(MediaSessionTest, RefusesToSayWhatIsNotAMessage) {
    EXPECT_EQ(sender.session.say("", kNoon).error(), Errc::InvalidArgument);
    EXPECT_EQ(sender.session.say("bell\a", kNoon).error(), Errc::InvalidArgument);
    EXPECT_EQ(sender.session.say(std::string(ChatMessage::kMaxTextSize + 1, 'a'), kNoon).error(),
              Errc::InvalidArgument);
    EXPECT_TRUE(sender.session.say(std::string(ChatMessage::kMaxTextSize, 'a'), kNoon));
    hub.deliver_all();
    EXPECT_EQ(receiver.said.size(), 1u);
}

// ── Peers coming and going ──────────────────────────────────────────────────

TEST_F(MediaSessionTest, ADisconnectEndsStreamsAndSubscriptions) {
    subscribe(receiver);
    receiver.session.on_peer_disconnected(sender.id);
    EXPECT_EQ(receiver.withdrawn, std::vector<StreamId>{1});
    EXPECT_FALSE(receiver.session.incoming_stats(sender.id, 1));

    sender.session.on_peer_disconnected(receiver.id);
    EXPECT_EQ(sender.session.outgoing_stats(1)->subscribers, 0u);
}

TEST_F(MediaSessionTest, WhatALinkThatLostARaceTookIsSaidAgain) {
    // A stream offered and a subscription asked for on a link that then lost a
    // cross-connect race: neither arrives.
    ASSERT_TRUE(sender.session.add_stream(screen(2)));
    ASSERT_TRUE(receiver.session.subscribe(sender.id, 1));
    hub.queue.clear();
    ASSERT_EQ(receiver.announced.size(), 1u);
    ASSERT_EQ(sender.session.outgoing_stats(1)->subscribers, 0u);

    sender.session.on_peer_rerouted(receiver.id);
    receiver.session.on_peer_rerouted(sender.id);
    hub.deliver_all();
    ASSERT_EQ(receiver.announced.size(), 3u);  // the first again, and the second
    EXPECT_NE(std::ranges::find(receiver.announced, screen(2)), receiver.announced.end());
    EXPECT_EQ(sender.session.outgoing_stats(1)->subscribers, 1u);
    EXPECT_EQ(sender.session.outgoing_stats(2)->subscribers, 0u) << "only what was asked for";

    // What did arrive, arriving twice, changes nothing.
    receiver.session.on_peer_rerouted(sender.id);
    hub.deliver_all();
    EXPECT_EQ(sender.session.outgoing_stats(1)->subscribers, 1u);
}

TEST_F(MediaSessionTest, CountsMessagesItCannotRead) {
    const uint8_t garbage[] = {0xFF, 0x00};
    receiver.session.on_message(sender.id, garbage);
    const uint8_t truncated_frame[] = {wire::message_prefix(wire::MessageKind::Frame)};
    receiver.session.on_message(sender.id, truncated_frame);
    EXPECT_EQ(receiver.session.rejected_messages(), 2u);
}

TEST_F(MediaSessionTest, HandlersMayCallBackIntoTheSession) {
    subscribe(receiver);
    receiver.on_frame = [&](const EncodedFrame& f) {
        receiver.session.request_keyframe(sender.id, f.info.stream);
        receiver.session.unsubscribe(sender.id, f.info.stream);
    };
    ASSERT_TRUE(send(0, true));
    hub.deliver_all();
    EXPECT_EQ(receiver.frames, Frames{0});
    EXPECT_EQ(sender.session.outgoing_stats(1)->subscribers, 0u);
}
