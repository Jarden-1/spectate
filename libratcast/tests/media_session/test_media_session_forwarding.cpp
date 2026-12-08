#include "media_session_fixture.h"

#include <algorithm>
#include <array>
#include <initializer_list>
#include <map>
#include <optional>
#include <ranges>
#include <unordered_map>
#include <utility>

#include "wire/control_codec.h"

using namespace ratcast;
using namespace ratcast::test;
using namespace std::chrono_literals;

// ── Relaying ────────────────────────────────────────────────────────────────

namespace {

/// A sender, a viewer of its screen that relays it, and one it passes it on
/// to, all connected to each other as a room is; both watch the screen.
class RelayTest : public ::testing::Test {
protected:
    RelayTest() {
        connect(sender, relay);
        connect(sender, viewer);
        connect(relay, viewer);
        EXPECT_TRUE(sender.session.add_stream(screen(2), kBitrate));
        EXPECT_TRUE(sender.session.add_stream(mic()));
        hub.deliver_all();
        watch(relay);
        watch(viewer);
    }

    void connect(Party& a, Party& b) {
        a.session.on_peer_connected(b.id);
        b.session.on_peer_connected(a.id);
    }

    void watch(Party& who, StreamId stream = 2) {
        ASSERT_TRUE(who.session.subscribe(sender.id, stream));
        hub.deliver_all();
    }

    Result<void> send(FrameNumber number, bool keyframe, StreamId stream = 2) {
        FrameInfo info;
        info.number = number;
        info.keyframe = keyframe;
        info.capture_time = clock.now();
        if (!keyframe && number > 0) info.references = {number - 1};
        return sender.session.send_frame(stream, info, payload_for(number));
    }

    /// Live messages from `from` to `to` on their way now.
    size_t live(const Party& from, const Party& to) const {
        return static_cast<size_t>(std::ranges::count_if(hub.queue, [&](const Message& m) {
            return m.live && m.from == from.id && m.to == to.id;
        }));
    }

    ManualClock clock{Timestamp{100s}};
    Hub hub;
    Party sender{hub, clock, 1};
    Party relay{hub, clock, 2};
    Party viewer{hub, clock, 3};
};

}  // namespace

TEST_F(RelayTest, AViewersFramesGoThroughItsRelayFromAKeyframeOn) {
    ASSERT_TRUE(send(0, true));
    hub.deliver_all();
    EXPECT_EQ(viewer.frames, Frames{0});

    ASSERT_TRUE(sender.session.relay_through(2, viewer.id, relay.id));
    hub.deliver_all();
    EXPECT_EQ(hub.delivered[wire::MessageKind::Forward], 1);
    EXPECT_EQ(sender.session.outgoing_stats(2)->relayed, 1u);

    // The relay passes the stream on from its next keyframe, which it asks
    // the sender for.
    clock.advance(300ms);
    const int asked = sender.keyframes_needed;
    ASSERT_TRUE(send(1, false));
    EXPECT_EQ(live(sender, viewer), 0u);
    EXPECT_EQ(live(sender, relay), 1u);
    hub.deliver_all();
    EXPECT_EQ(sender.keyframes_needed, asked + 1);

    ASSERT_TRUE(send(2, true));
    ASSERT_TRUE(send(3, false));
    EXPECT_EQ(live(sender, viewer), 0u) << "not a copy through the sender's uplink";
    hub.deliver_queued();  // to the relay
    ASSERT_EQ(live(relay, viewer), 2u);
    for (const Message& m : hub.queue) {
        EXPECT_EQ(*wire::peek_kind(m.bytes.bytes()), wire::MessageKind::RelayedFrame);
    }
    hub.deliver_all();
    EXPECT_EQ(viewer.frames, (Frames{0, 2, 3}));
    EXPECT_EQ(relay.frames, (Frames{0, 1, 2, 3}));

    const IncomingStreamStats stats = *relay.session.incoming_stats(sender.id, 2);
    EXPECT_EQ(stats.relaying_to, 1u);
    EXPECT_EQ(stats.relayed_messages, 2u);
    EXPECT_GT(stats.relayed_bytes, 0u);
}

TEST_F(RelayTest, AFramePassedOnHasWhatIsLeftOfItsTime) {
    watch(relay, 3);
    watch(viewer, 3);
    ASSERT_TRUE(sender.session.relay_through(3, viewer.id, relay.id));
    hub.deliver_all();

    // The sound's lifetime is 100 ms; it reached the relay in 40.
    ASSERT_TRUE(send(0, true, 3));
    clock.advance(40ms);
    hub.deliver_all();
    ASSERT_EQ(relay.endpoint.lifetimes.size(), 1u);
    EXPECT_EQ(relay.endpoint.lifetimes.back(), 60ms);
    EXPECT_EQ(viewer.frames, Frames{0});

    // One that came too late for the viewer goes no further.
    ASSERT_TRUE(send(1, true, 3));
    clock.advance(120ms);
    hub.deliver_all();
    EXPECT_EQ(relay.endpoint.lifetimes.size(), 1u);
    EXPECT_EQ(relay.frames, (Frames{0, 1}));
    EXPECT_EQ(relay.session.incoming_stats(sender.id, 3)->relay_held_back, 0u)
        << "a frame of sound costs only itself";

    // Where the network does not say (TCP): its lifetime again, less half the
    // round trip it came over.
    relay.session.on_peer_path(sender.id, path());  // a 50 ms round trip
    ASSERT_TRUE(send(2, true, 3));
    Message m = std::move(hub.queue.back());
    hub.queue.pop_back();
    relay.session.on_message(m.from, m.bytes.bytes(), std::nullopt);
    EXPECT_EQ(relay.endpoint.lifetimes.back(), 75ms);
}

TEST_F(RelayTest, AFrameLostOnItsWayFromTheRelayIsAKeyframeNeeded) {
    ASSERT_TRUE(sender.session.relay_through(2, viewer.id, relay.id));
    hub.deliver_all();
    ASSERT_TRUE(send(0, true));
    ASSERT_TRUE(send(1, false));
    hub.deliver_all();
    EXPECT_EQ(viewer.frames, (Frames{0, 1}));

    clock.advance(300ms);
    const int asked = sender.keyframes_needed;
    hub.lose = [&](const Message& m) { return m.from == relay.id; };
    ASSERT_TRUE(send(2, false));
    hub.deliver_all();
    EXPECT_EQ(sender.keyframes_needed, asked + 1) << "asked by the relay as the network said";
    EXPECT_EQ(relay.frames, (Frames{0, 1, 2}));
}

TEST_F(RelayTest, RateControlHearsAViewersPathFromItsRelay) {
    ASSERT_TRUE(sender.session.relay_through(2, viewer.id, relay.id));
    hub.deliver_all();
    relay.session.on_peer_path(viewer.id, path());
    clock.advance(100ms);
    relay.session.on_peer_path(viewer.id, path(1));  // a frame expired
    hub.deliver_all();
    EXPECT_EQ(hub.delivered[wire::MessageKind::RelayedPath], 2);
    EXPECT_EQ(sender.bitrates, Bitrates{1'700'000});
    const auto recent = sender.session.outgoing_stats(2);
    ASSERT_EQ(recent->viewer_paths.size(), 2u);
    EXPECT_EQ(std::ranges::count_if(recent->viewer_paths, &OutgoingViewerPath::relay_congested), 1);

    // Not from the sender's own path to the viewer: no copy of it goes there.
    clock.advance(2s);
    const auto stale = sender.session.outgoing_stats(2);
    EXPECT_FALSE(std::ranges::any_of(stale->viewer_paths, &OutgoingViewerPath::relay_congested));
    sender.session.on_peer_path(viewer.id, path(1));
    clock.advance(100ms);
    sender.session.on_peer_path(viewer.id, path(5));
    EXPECT_EQ(sender.bitrates, Bitrates{1'700'000});
}

TEST_F(RelayTest, ARelaysUplinkCarriesWhatItPassesOn) {
    Party other(hub, clock, 4);
    connect(sender, other);
    connect(relay, other);
    hub.deliver_all();
    watch(other);
    ASSERT_TRUE(sender.session.relay_through(2, viewer.id, relay.id));
    ASSERT_TRUE(sender.session.relay_through(2, other.id, relay.id));
    hub.deliver_all();
    EXPECT_EQ(relay.session.incoming_stats(sender.id, 2)->relaying_to, 2u);

    // Both its paths lose frames at once with 3 Mbit/s through each.
    for (Party* to : {&viewer, &other}) relay.session.on_peer_path(to->id, carried(0));
    clock.advance(100ms);
    for (Party* to : {&viewer, &other}) relay.session.on_peer_path(to->id, carried(37'500, 1));
    EXPECT_EQ(relay.session.uplink_capacity(), 6'000'000u);
    using Ceilings = std::map<PeerId, uint64_t>;
    EXPECT_EQ(relay.endpoint.ceilings, (Ceilings{{viewer.id, 3'000'000}, {other.id, 3'000'000}}));
    EXPECT_FALSE(sender.session.uplink_capacity()) << "not the sender's";
}

TEST_F(RelayTest, ARelayThatStopsWatchingLeavesItsViewersToTheSender) {
    ASSERT_TRUE(sender.session.relay_through(2, viewer.id, relay.id));
    hub.deliver_all();
    clock.advance(300ms);
    const int asked = sender.keyframes_needed;
    relay.session.unsubscribe(sender.id, 2);
    hub.deliver_all();
    EXPECT_EQ(sender.keyframes_needed, asked + 1);
    EXPECT_EQ(sender.session.outgoing_stats(2)->relayed, 0u);
    ASSERT_TRUE(send(0, true));
    EXPECT_EQ(live(sender, viewer), 1u);
    hub.deliver_all();
    EXPECT_EQ(viewer.frames, Frames{0});
}

TEST_F(RelayTest, ARelayThatGoesAwayLeavesItsViewersToTheSender) {
    ASSERT_TRUE(sender.session.relay_through(2, viewer.id, relay.id));
    hub.deliver_all();
    sender.session.on_peer_disconnected(relay.id);
    viewer.session.on_peer_disconnected(relay.id);
    ASSERT_TRUE(send(0, true));
    EXPECT_EQ(live(sender, viewer), 1u);
    EXPECT_EQ(sender.session.outgoing_stats(2)->subscribers, 1u);
}

TEST_F(RelayTest, AViewerThatStopsWatchingIsPassedNothingMore) {
    ASSERT_TRUE(sender.session.relay_through(2, viewer.id, relay.id));
    hub.deliver_all();
    viewer.session.unsubscribe(sender.id, 2);
    hub.deliver_all();
    EXPECT_EQ(hub.delivered[wire::MessageKind::Forward], 2) << "to nobody now";
    EXPECT_EQ(relay.session.incoming_stats(sender.id, 2)->relaying_to, 0u);
    ASSERT_TRUE(send(0, true));
    hub.deliver_all();
    EXPECT_TRUE(relay.endpoint.lifetimes.empty());
}

TEST_F(RelayTest, ChainsOfRelaysPassItOnAtEachHop) {
    Party last(hub, clock, 4);
    for (Party* p : {&sender, &relay, &viewer}) connect(*p, last);
    hub.deliver_all();
    watch(last);
    ASSERT_TRUE(sender.session.relay_through(2, viewer.id, relay.id));
    ASSERT_TRUE(sender.session.relay_through(2, last.id, viewer.id));
    hub.deliver_all();
    for (FrameNumber n = 0; n < 3; ++n) ASSERT_TRUE(send(n, n == 0));
    hub.deliver_all();
    EXPECT_EQ(last.frames, (Frames{0, 1, 2}));
    EXPECT_EQ(live(sender, last), 0u);
}

TEST_F(RelayTest, RefusesARelayItCannotUse) {
    Party stranger(hub, clock, 4);
    connect(sender, stranger);
    hub.deliver_all();
    EXPECT_FALSE(sender.session.relay_through(9, viewer.id, relay.id)) << "no such stream";
    EXPECT_FALSE(sender.session.relay_through(2, viewer.id, stranger.id)) << "does not watch";
    EXPECT_FALSE(sender.session.relay_through(2, stranger.id, relay.id)) << "does not watch";
    EXPECT_FALSE(sender.session.relay_through(2, viewer.id, viewer.id));
    ASSERT_TRUE(sender.session.relay_through(2, viewer.id, relay.id));
    EXPECT_FALSE(sender.session.relay_through(2, relay.id, viewer.id)) << "a loop";
    EXPECT_TRUE(sender.session.relay_through(2, viewer.id, std::nullopt));
    EXPECT_TRUE(sender.session.relay_through(2, relay.id, viewer.id));
}

TEST_F(RelayTest, WhatARelayPassesOnIsSaidAgainWhenALinkLostARace) {
    ASSERT_TRUE(sender.session.relay_through(2, viewer.id, relay.id));
    hub.deliver_all();
    sender.session.on_peer_rerouted(relay.id);
    hub.deliver_all();
    EXPECT_EQ(hub.delivered[wire::MessageKind::Forward], 2);
    EXPECT_EQ(relay.session.incoming_stats(sender.id, 2)->relaying_to, 1u);
}

// ── The tree ────────────────────────────────────────────────────────────────

namespace {

/// A sender and three viewers of its screen and its sound, all connected to
/// each other as a room is.
class TreeTest : public ::testing::Test {
protected:
    TreeTest() {
        for (size_t i = 0; i < parties.size(); ++i) {
            for (size_t j = i + 1; j < parties.size(); ++j) connect(*parties[i], *parties[j]);
        }
        EXPECT_TRUE(sender.session.add_stream(screen(2), kBitrate));
        EXPECT_TRUE(sender.session.add_stream(mic()));
        hub.deliver_all();
        for (Party* viewer : {&a, &b, &c}) {
            for (StreamId stream : {2, 3})
                EXPECT_TRUE(viewer->session.subscribe(sender.id, stream));
            hub.deliver_all();
        }
    }

    static void connect(Party& x, Party& y) {
        x.session.on_peer_connected(y.id);
        y.session.on_peer_connected(x.id);
    }

    /// The paths to the three carry `bits` each for a second, every one of
    /// them having its say, then lose frames at once: the sender's uplink is
    /// full at three times that.
    void fill_uplink(uint64_t bits = 2'000'000) {
        for (int sample = 0; sample <= 11; ++sample) {
            bytes_ += bits / 80;
            for (Party* to : {&a, &b, &c}) {
                PathStats s = carried(bytes_, sample == 11 ? 1 : 0);
                if (const auto it = rtts.find(to); it != rtts.end()) s.srtt_us = it->second;
                sender.session.on_peer_path(to->id, s);
            }
            if (sample < 11) clock.advance(100ms);
        }
        ASSERT_EQ(sender.session.uplink_capacity(), 3 * bits);
        hub.deliver_all();
    }

    uint64_t bytes_ = 0;
    /// The sender's round trip to those not 50 ms from it, µs.
    std::unordered_map<const Party*, uint32_t> rtts;

    size_t relaying_to(const Party& relay, StreamId stream = 2) const {
        return relay.session.incoming_stats(sender.id, stream)->relaying_to;
    }

    ManualClock clock{Timestamp{100s}};
    Hub hub;
    Party sender{hub, clock, 1};
    Party a{hub, clock, 2};
    Party b{hub, clock, 3};
    Party c{hub, clock, 4};
    std::array<Party*, 4> parties{&sender, &a, &b, &c};
};

}  // namespace

TEST_F(TreeTest, AShortUplinkHandsViewersToRelaysUntilItCarriesOneCopy) {
    fill_uplink();
    // The last to come first, to the first: the fewest hops, then the fewest
    // passed on to.
    EXPECT_EQ(sender.session.outgoing_stats(2)->relayed, 2u);
    EXPECT_EQ(relaying_to(a), 2u);
    EXPECT_EQ(relaying_to(b), 0u);
    EXPECT_EQ(relaying_to(c), 0u);
    // Its peers hear of its uplink, to choose by.
    EXPECT_EQ(hub.delivered[wire::MessageKind::Uplink], 3);
}

TEST_F(TreeTest, TheOneCopyLeftClimbsPastItsPartOfTheUplink) {
    fill_uplink();
    ASSERT_EQ(sender.session.outgoing_stats(2)->relayed, 2u);
    // Found full while the copies were starting, the uplink is known narrower
    // than it is; the one path left from here follows its own rate control.
    const auto part = static_cast<uint32_t>(3 * 2'000'000 * SharedUplink::kCopies);
    for (int sample = 0; sample < 400; ++sample) {
        clock.advance(100ms);
        bytes_ += 100'000;
        sender.session.on_peer_path(a.id, carried(bytes_));
    }
    EXPECT_TRUE(sender.session.uplink_capacity());
    EXPECT_GT(sender.session.outgoing_stats(2)->bitrate, part);
}

TEST_F(TreeTest, ARelayTooFarForFramesToArriveInTimeIsPassedOver) {
    // Through a, 120 ms from here, a frame would take 60 ms and at least
    // 1.5 × 70 for a repair: more than three quarters of the 150 ms it lives.
    rtts[&a] = 120'000;
    fill_uplink();
    EXPECT_EQ(relaying_to(a), 0u);
    EXPECT_EQ(relaying_to(b), 1u) << "c; a, through b or c, would be as late";
    EXPECT_EQ(sender.session.outgoing_stats(2)->relayed, 1u);
}

TEST_F(TreeTest, AViewerItsRelayIsTooFarFromGoesAnotherWay) {
    fill_uplink();
    ASSERT_EQ(relaying_to(a), 2u);
    // a is 100 ms from c: 25 ms to a, then 150 for a repair, is too late.
    PathStats distant = path();
    distant.srtt_us = 100'000;
    a.session.on_peer_path(c.id, distant);
    hub.deliver_all();
    EXPECT_EQ(relaying_to(a), 1u);
    EXPECT_EQ(relaying_to(b), 1u) << "c, through b";
    EXPECT_EQ(sender.session.outgoing_stats(2)->relayed, 2u);
}

TEST_F(TreeTest, AQueueOnTheWayDoesNotMakeARelayTooFar) {
    fill_uplink();
    ASSERT_EQ(relaying_to(a), 2u);
    // A queue in the sender's uplink, 200 ms of it: rate control's to empty,
    // the path to a no longer for it.
    clock.advance(100ms);
    bytes_ += 25'000;
    PathStats queued = carried(bytes_);
    queued.srtt_us = 250'000;
    sender.session.on_peer_path(a.id, queued);
    a.session.on_peer_path(c.id, path());
    hub.deliver_all();
    EXPECT_EQ(relaying_to(a), 2u);
}

TEST_F(TreeTest, SoundStaysDirect) {
    fill_uplink();
    EXPECT_EQ(sender.session.outgoing_stats(3)->relayed, 0u);
    EXPECT_EQ(relaying_to(a, 3), 0u);
}

TEST_F(TreeTest, AnUplinkWithRoomForEveryCopyHandsNobodyOn) {
    fill_uplink(20'000'000);  // 17 Mbit/s for each copy, of the 8 its stream may take
    EXPECT_EQ(sender.session.outgoing_stats(2)->relayed, 0u);
}

TEST_F(TreeTest, ANewViewerThroughAShortUplinkGoesStraightToARelay) {
    fill_uplink();
    Party d(hub, clock, 5);
    for (Party* p : parties) connect(*p, d);
    hub.deliver_all();
    ASSERT_TRUE(d.session.subscribe(sender.id, 2));
    hub.deliver_all();
    EXPECT_EQ(sender.session.outgoing_stats(2)->relayed, 3u);
    EXPECT_EQ(relaying_to(a), 3u);
    const size_t messages = sender.session.outgoing_stats(2)->messages;
    FrameInfo key;
    key.keyframe = true;
    key.capture_time = clock.now();
    ASSERT_TRUE(sender.session.send_frame(2, key, payload_for(0)));
    EXPECT_EQ(sender.session.outgoing_stats(2)->messages, messages + 1) << "to the relay alone";
}

TEST_F(TreeTest, ARelayWhoseUplinkFillsHandsAViewerOn) {
    fill_uplink();
    // The relay's own uplink was found full: of the two it passes the screen
    // on to, the last goes to another viewer, the sender's having no room.
    sender.session.on_message(a.id, wire::encode_control(wire::Uplink{3'000'000}).bytes());
    hub.deliver_all();
    EXPECT_EQ(relaying_to(a), 1u);
    EXPECT_EQ(relaying_to(b), 1u);
    EXPECT_EQ(sender.session.outgoing_stats(2)->relayed, 2u);

    // Its uplink no longer known to be full, it is a relay as any other again.
    sender.session.on_message(a.id, wire::encode_control(wire::Uplink{}).bytes());
    Party d(hub, clock, 5);
    for (Party* p : parties) connect(*p, d);
    hub.deliver_all();
    ASSERT_TRUE(d.session.subscribe(sender.id, 2));
    hub.deliver_all();
    EXPECT_EQ(relaying_to(a), 2u);
}

TEST_F(TreeTest, AFullRelaysViewerComesBackWhereTheSendersUplinkIsNotShort) {
    fill_uplink();
    // A minute on, the sender's uplink is not known to be short any more.
    clock.advance(SharedUplink::kMemory + 1s);
    sender.session.on_peer_path(a.id, carried(bytes_));
    ASSERT_FALSE(sender.session.uplink_capacity());

    const int asked = sender.keyframes_needed;
    sender.session.on_message(a.id, wire::encode_control(wire::Uplink{3'000'000}).bytes());
    hub.deliver_all();
    EXPECT_EQ(sender.session.outgoing_stats(2)->relayed, 1u);
    EXPECT_EQ(relaying_to(a), 1u);
    EXPECT_EQ(sender.keyframes_needed, asked + 1) << "sent to from here again";
}

TEST_F(TreeTest, ARelayThatLeavesHasItsViewersHandedOn) {
    fill_uplink();
    ASSERT_EQ(relaying_to(a), 2u);
    a.session.unsubscribe(sender.id, 2);
    hub.deliver_all();
    // The two left go one through the other, not both through the uplink.
    EXPECT_EQ(sender.session.outgoing_stats(2)->subscribers, 2u);
    EXPECT_EQ(sender.session.outgoing_stats(2)->relayed, 1u);
    EXPECT_EQ(relaying_to(b), 1u);

    // And one that goes away likewise: the last is sent to from here.
    sender.session.on_peer_disconnected(b.id);
    c.session.on_peer_disconnected(b.id);
    EXPECT_EQ(sender.session.outgoing_stats(2)->relayed, 0u);
}

TEST_F(TreeTest, TheUplinkForgottenIsToldToo) {
    fill_uplink();
    clock.advance(SharedUplink::kMemory + 1s);
    sender.session.on_peer_path(a.id, carried(bytes_));
    EXPECT_FALSE(sender.session.uplink_capacity());
    hub.deliver_all();
    EXPECT_EQ(hub.delivered[wire::MessageKind::Uplink], 6);
}

TEST_F(TreeTest, AViewerItsRelayIsNotConnectedToGoesThroughAnother) {
    // c is not connected to a, which the sender would hand it to first.
    a.session.on_peer_disconnected(c.id);
    c.session.on_peer_disconnected(a.id);
    fill_uplink();
    // Said to each Forward naming it that was on its way: the later ones are
    // no news to the sender.
    EXPECT_GE(hub.delivered[wire::MessageKind::CannotReach], 1);
    EXPECT_EQ(sender.session.outgoing_stats(2)->relayed, 2u);
    EXPECT_EQ(relaying_to(a), 1u);
    EXPECT_EQ(relaying_to(b), 1u) << "c, through b";
}

TEST_F(TreeTest, ASenderWithoutRelaysSendsEveryCopy) {
    Party lone(hub, clock, 5, SessionConfig{.relays = false});
    for (Party* p : {&a, &b}) connect(lone, *p);
    ASSERT_TRUE(lone.session.add_stream(screen(2), kBitrate));
    hub.deliver_all();
    for (Party* p : {&a, &b}) ASSERT_TRUE(p->session.subscribe(lone.id, 2));
    hub.deliver_all();
    uint64_t bytes = 0;
    for (int sample = 0; sample <= 11; ++sample) {
        bytes += 25'000;
        for (Party* to : {&a, &b}) lone.session.on_peer_path(to->id, carried(bytes, sample == 11));
        if (sample < 11) clock.advance(100ms);
    }
    ASSERT_EQ(lone.session.uplink_capacity(), 4'000'000u);
    EXPECT_EQ(lone.session.outgoing_stats(2)->relayed, 0u);
}

// ── A forwarder (SFU) ───────────────────────────────────────────────────────

namespace {

/// A sender, three viewers and a server that forwards, connected to them all;
/// the viewers are strangers to each other.
class ForwarderTest : public ::testing::Test {
protected:
    ForwarderTest() : ForwarderTest(false) {}

    explicit ForwarderTest(bool fixed_server, uint64_t forwarding_budget = 0,
                           bool direct_window = false)
        : sender(hub, clock, 1,
                 fixed_server || direct_window
                     ? SessionConfig{.window_forwarder =
                                         [](const PeerId& id) { return id == make_peer(9); },
                                     .prefer_direct_window = direct_window}
                     : SessionConfig{}),
          server(hub, clock, 9,
                 SessionConfig{.forwarder = true, .forwarding_budget_bps = forwarding_budget}) {
        for (Party* p : {&server, &a, &b, &c}) connect(sender, *p);
        for (Party* p : {&a, &b, &c}) connect(server, *p);
        auto share = screen(2);
        if (fixed_server || direct_window) share.label = "window";
        EXPECT_TRUE(sender.session.add_stream(share, kBitrate));
        EXPECT_TRUE(sender.session.add_stream(mic()));
        hub.deliver_all();
    }

    static void connect(Party& x, Party& y) {
        x.session.on_peer_connected(y.id);
        y.session.on_peer_connected(x.id);
    }

    void watch(std::initializer_list<Party*> viewers) {
        for (Party* viewer : viewers) {
            for (StreamId stream : {2, 3})
                EXPECT_TRUE(viewer->session.subscribe(sender.id, stream));
            hub.deliver_all();
        }
    }

    /// The paths to the three carry 2 Mbit/s each for a second, then lose
    /// frames at once: the sender's uplink is full at 6.
    void fill_uplink() {
        for (int sample = 0; sample <= 11; ++sample) {
            bytes_ += 25'000;
            for (Party* to : {&a, &b, &c})
                sender.session.on_peer_path(to->id, carried(bytes_, sample == 11 ? 1 : 0));
            if (sample < 11) clock.advance(100ms);
        }
        ASSERT_EQ(sender.session.uplink_capacity(), 6'000'000u);
        hub.deliver_all();
    }

    Result<void> send(FrameNumber number, bool keyframe) {
        FrameInfo info;
        info.number = number;
        info.keyframe = keyframe;
        info.capture_time = clock.now();
        if (!keyframe && number > 0) info.references = {number - 1};
        return sender.session.send_frame(2, info, payload_for(number));
    }

    size_t relaying_to(const Party& relay) const {
        const auto stats = relay.session.incoming_stats(sender.id, 2);
        return stats ? stats->relaying_to : 0;
    }
    bool server_watches() const {
        const auto stats = server.session.incoming_stats(sender.id, 2);
        return stats && stats->subscribed;
    }

    uint64_t bytes_ = 0;
    ManualClock clock{Timestamp{100s}};
    Hub hub;
    Party sender;
    Party server;
    Party a{hub, clock, 2};
    Party b{hub, clock, 3};
    Party c{hub, clock, 4};
};

class FixedForwarderTest : public ForwarderTest {
protected:
    FixedForwarderTest() : ForwarderTest(true) {}
};

class DirectWindowTest : public ForwarderTest {
protected:
    DirectWindowTest() : ForwarderTest(false, 4'000'000, true) {}
};

class BudgetedForwarderTest : public ForwarderTest {
protected:
    BudgetedForwarderTest() : ForwarderTest(true, 4'000'000) {}

    void sample(std::initializer_list<Party*> viewers, uint64_t expired = 0) {
        clock.advance(1s);
        for (Party* viewer : viewers) server.session.on_peer_path(viewer->id, path(expired));
        hub.deliver_all();
    }

    uint32_t target() const { return sender.session.outgoing_stats(2)->bitrate; }
};

}  // namespace

TEST_F(DirectWindowTest, UsesDirectVideoWhenTheViewerCanBeReached) {
    watch({&a});
    EXPECT_FALSE(server_watches());
    ASSERT_TRUE(send(0, true));
    hub.deliver_all();
    EXPECT_EQ(a.frames, (Frames{0}));
    EXPECT_EQ(sender.session.outgoing_stats(2)->relayed, 0u);
    const auto stats = sender.session.outgoing_stats(2);
    ASSERT_EQ(stats->viewer_paths.size(), 1u);
    EXPECT_EQ(stats->viewer_paths.front().next_hop, a.id);
}

TEST_F(DirectWindowTest, ReturnsToDirectAfterTheTransportRecovers) {
    watch({&a, &b});
    sender.endpoint.carried.insert(b.id);
    sender.session.on_peer_rerouted(b.id);
    hub.deliver_all();
    ASSERT_TRUE(send(0, true));
    hub.deliver_all();
    EXPECT_EQ(relaying_to(server), 1u);
    EXPECT_EQ(b.frames, (Frames{0}));
    sender.endpoint.carried.erase(b.id);
    sender.session.on_peer_rerouted(b.id);
    hub.deliver_all();
    ASSERT_TRUE(send(1, true));
    hub.deliver_all();
    EXPECT_EQ(a.frames, (Frames{0, 1}));
    EXPECT_EQ(b.frames, (Frames{0, 1}));
    EXPECT_EQ(relaying_to(server), 0u);
}

TEST_F(DirectWindowTest, ReachesTheViewerWhenTheServerLinkReturns) {
    sender.endpoint.carried.insert(b.id);
    watch({&a, &b});
    ASSERT_EQ(relaying_to(server), 1u);
    server.session.on_peer_disconnected(b.id);
    b.session.on_peer_disconnected(server.id);
    connect(server, b);
    hub.deliver_all();
    ASSERT_TRUE(send(0, true));
    hub.deliver_all();
    ASSERT_EQ(a.frames, (Frames{0}));
    ASSERT_TRUE(b.frames.empty());
    clock.advance(2s);
    b.session.tick();
    hub.deliver_all();
    EXPECT_EQ(relaying_to(server), 1u);
    ASSERT_TRUE(send(1, true));
    hub.deliver_all();
    EXPECT_EQ(a.frames, (Frames{0, 1}));
    EXPECT_EQ(b.frames, (Frames{1}));
}

TEST_F(DirectWindowTest, UsesTheRoomServerWhenCopiesFillTheUplink) {
    watch({&a, &b, &c});
    fill_uplink();
    EXPECT_EQ(relaying_to(server), 3u);
    EXPECT_TRUE(server_watches());
    ASSERT_TRUE(send(0, true));
    hub.deliver_all();
    for (Party* viewer : {&a, &b, &c}) EXPECT_EQ(viewer->frames, (Frames{0}));
}

TEST_F(BudgetedForwarderTest, SharesTheBudgetAndReturnsItWhenViewersLeave) {
    watch({&a});
    for (int i = 0; i < 5; ++i) sample({&a});
    EXPECT_EQ(target(), 4'000'000u);

    watch({&b, &c});
    ASSERT_EQ(relaying_to(server), 3u);
    sample({&a, &b, &c});
    EXPECT_EQ(target(), 1'333'333u);
    for (int i = 0; i < 5; ++i) sample({&a, &b, &c});
    EXPECT_EQ(target(), 1'333'333u);

    b.session.unsubscribe(sender.id, 2);
    c.session.unsubscribe(sender.id, 2);
    hub.deliver_all();
    ASSERT_EQ(relaying_to(server), 1u);
    for (int i = 0; i < 5; ++i) sample({&a});
    EXPECT_EQ(target(), 4'000'000u);

    sample({&a}, 1);
    EXPECT_LT(target(), 4'000'000u) << "a congested path can still lower the target";
}

TEST_F(FixedForwarderTest, UsesOneServerCopyWithoutDirectFallback) {
    watch({&a, &b});
    ASSERT_EQ(relaying_to(server), 2u);
    const auto stats = sender.session.outgoing_stats(2);
    ASSERT_EQ(stats->viewer_paths.size(), 2u);
    for (const auto& viewer : stats->viewer_paths) EXPECT_EQ(viewer.next_hop, server.id);
    ASSERT_TRUE(send(0, true));
    hub.deliver_all();
    EXPECT_EQ(sender.session.outgoing_stats(2)->messages, 1u);
    EXPECT_EQ(a.frames, (Frames{0}));
    EXPECT_EQ(b.frames, (Frames{0}));

    sender.session.on_peer_disconnected(server.id);
    a.session.on_peer_disconnected(server.id);
    b.session.on_peer_disconnected(server.id);
    hub.deliver_all();
    ASSERT_TRUE(send(1, true));
    hub.deliver_all();
    EXPECT_EQ(sender.session.outgoing_stats(2)->messages, 1u);
}

TEST_F(FixedForwarderTest, AFullServerStillForwardsToNewViewers) {
    sender.session.on_message(server.id, wire::encode_control(wire::Uplink{3'000'000}).bytes());
    watch({&a, &b});
    ASSERT_EQ(relaying_to(server), 2u);
    ASSERT_TRUE(send(0, true));
    hub.deliver_all();
    EXPECT_EQ(sender.session.outgoing_stats(2)->messages, 1u);
    EXPECT_EQ(a.frames, (Frames{0}));
    EXPECT_EQ(b.frames, (Frames{0}));
}

TEST_F(FixedForwarderTest, RetriesWhenTheViewerReachesTheServerLate) {
    server.session.on_peer_disconnected(b.id);
    b.session.on_peer_disconnected(server.id);
    watch({&a, &b});
    ASSERT_EQ(relaying_to(server), 1u);

    connect(server, b);
    clock.advance(2s);
    sender.session.tick();
    hub.deliver_all();
    ASSERT_EQ(relaying_to(server), 2u);
    ASSERT_TRUE(send(0, true));
    hub.deliver_all();
    EXPECT_EQ(sender.session.outgoing_stats(2)->messages, 1u);
    EXPECT_EQ(b.frames, (Frames{0}));
}

TEST_F(FixedForwarderTest, RestoresAViewerWhoseForwarderConnectionWasLost) {
    watch({&a, &b});
    ASSERT_EQ(relaying_to(server), 2u);
    server.session.on_peer_disconnected(b.id);
    b.session.on_peer_disconnected(server.id);
    connect(server, b);
    hub.deliver_all();
    ASSERT_EQ(relaying_to(server), 1u);

    ASSERT_TRUE(send(0, true));
    hub.deliver_all();
    ASSERT_EQ(a.frames, (Frames{0}));
    ASSERT_TRUE(b.frames.empty());
    const int forwards = hub.delivered[wire::MessageKind::Forward];

    // The viewer can still talk to the host, so it asks for a keyframe
    // without subscribing again.
    clock.advance(250ms);
    b.session.tick();
    hub.deliver_all();
    EXPECT_EQ(hub.delivered[wire::MessageKind::Forward], forwards);
    const int requests = sender.keyframes_needed;
    clock.advance(1750ms);
    b.session.tick();
    hub.deliver_all();
    EXPECT_EQ(hub.delivered[wire::MessageKind::Forward], forwards + 1);
    EXPECT_EQ(relaying_to(server), 2u);
    EXPECT_EQ(sender.keyframes_needed, requests + 1);

    clock.advance(250ms);
    b.session.tick();
    hub.deliver_all();
    EXPECT_EQ(hub.delivered[wire::MessageKind::Forward], forwards + 1);
    ASSERT_TRUE(send(1, true));
    hub.deliver_all();
    EXPECT_EQ(b.frames, (Frames{1}));
    EXPECT_EQ(a.frames, (Frames{0, 1}));
    EXPECT_EQ(sender.session.outgoing_stats(2)->messages, 2u);

    clock.advance(2s);
    b.session.tick();
    hub.deliver_all();
    EXPECT_EQ(hub.delivered[wire::MessageKind::Forward], forwards + 1);
}

TEST_F(ForwarderTest, AShortUplinkHandsEveryViewerToTheForwarder) {
    watch({&a, &b, &c});
    fill_uplink();
    const OutgoingStreamStats stats = *sender.session.outgoing_stats(2);
    EXPECT_EQ(stats.subscribers, 3u) << "the forwarder is no viewer";
    EXPECT_EQ(stats.relayed, 3u);
    EXPECT_EQ(relaying_to(server), 3u);
    EXPECT_TRUE(server_watches());
    // Sound stays direct.
    EXPECT_EQ(sender.session.outgoing_stats(3)->relayed, 0u);
}

TEST_F(ForwarderTest, ItPassesFramesOnFromAKeyframeAndKeepsNone) {
    watch({&a, &b, &c});
    fill_uplink();
    const size_t messages = sender.session.outgoing_stats(2)->messages;
    for (FrameNumber n = 0; n < 4; ++n) {
        ASSERT_TRUE(send(n, n == 0));
        hub.deliver_all();
    }
    EXPECT_EQ(sender.session.outgoing_stats(2)->messages, messages + 4) << "one copy a frame";
    for (Party* viewer : {&a, &b, &c}) EXPECT_EQ(viewer->frames, (Frames{0, 1, 2, 3}));
    EXPECT_TRUE(server.frames.empty());
    EXPECT_EQ(server.session.incoming_stats(sender.id, 2)->relayed_messages, 12u);
    // Sealed end to end: the viewers have the key, the forwarder not.
    EXPECT_EQ(hub.delivered[wire::MessageKind::FrameKey], 3);
    for (Party* viewer : {&a, &b, &c})
        EXPECT_EQ(viewer->session.incoming_stats(sender.id, 2)->opened, 4u);
    // Nor does it ask for keyframes of its own as time passes.
    const size_t requests = sender.session.outgoing_stats(2)->keyframe_requests;
    for (int i = 0; i < 50; ++i) {
        clock.advance(20ms);
        server.session.tick();
        hub.deliver_all();
    }
    EXPECT_EQ(sender.session.outgoing_stats(2)->keyframe_requests, requests);
}

TEST_F(ForwarderTest, ViewersTheServerCarriesAnywayGoThroughItsForwarder) {
    sender.endpoint.carried = {a.id, b.id};
    watch({&a, &b, &c});
    EXPECT_FALSE(sender.session.uplink_capacity());
    EXPECT_EQ(sender.session.outgoing_stats(2)->relayed, 2u);
    EXPECT_EQ(relaying_to(server), 2u) << "a and b, not c";
}

// However far the server and whatever is known of the paths to them: their
// frames go through it either way. As they first subscribe, nothing is.
TEST_F(ForwarderTest, CarriedViewersGoThroughItsForwarderHoweverFar) {
    sender.endpoint.carried = {a.id, b.id};
    PathStats distant = path();
    distant.srtt_us = 100'000;  // 50 ms to it, and a repair from there late
    sender.session.on_peer_path(server.id, distant);
    watch({&a, &b});
    EXPECT_EQ(sender.session.outgoing_stats(2)->relayed, 2u);
    EXPECT_EQ(relaying_to(server), 2u);
    // Nor taken back as the server finds the path on from it as long.
    server.session.on_peer_path(a.id, distant);
    hub.deliver_all();
    EXPECT_EQ(hub.delivered[wire::MessageKind::RelayedPath], 1);
    EXPECT_EQ(sender.session.outgoing_stats(2)->relayed, 2u);
    EXPECT_EQ(relaying_to(server), 2u);
}

TEST_F(ForwarderTest, AForwarderLeftWithNobodyIsLetGo) {
    watch({&a, &b, &c});
    fill_uplink();
    ASSERT_TRUE(server_watches());
    for (Party* viewer : {&a, &b, &c}) {
        viewer->session.unsubscribe(sender.id, 2);
        hub.deliver_all();
    }
    EXPECT_EQ(sender.session.outgoing_stats(2)->subscribers, 0u);
    EXPECT_FALSE(server_watches());
    const size_t messages = sender.session.outgoing_stats(2)->messages;
    ASSERT_TRUE(send(0, true));
    EXPECT_EQ(sender.session.outgoing_stats(2)->messages, messages) << "sent to nobody";
}

TEST_F(ForwarderTest, AViewerTheForwarderCannotReachGoesAnotherWay) {
    server.session.on_peer_disconnected(c.id);
    c.session.on_peer_disconnected(server.id);
    watch({&a, &b, &c});
    fill_uplink();
    EXPECT_GE(hub.delivered[wire::MessageKind::CannotReach], 1);
    EXPECT_EQ(relaying_to(server), 2u) << "a and b";
    // c through a or b, which are not connected to it either: back from the sender.
    EXPECT_EQ(sender.session.outgoing_stats(2)->relayed, 2u);
}

TEST_F(ForwarderTest, AServerThatLeavesHandsItsViewersBack) {
    watch({&a, &b, &c});
    fill_uplink();
    ASSERT_EQ(relaying_to(server), 3u);
    sender.session.on_peer_disconnected(server.id);
    for (Party* viewer : {&a, &b, &c}) viewer->session.on_peer_disconnected(server.id);
    hub.deliver_all();
    // From the sender again — the viewers, strangers to each other, cannot
    // pass it on — from a keyframe.
    EXPECT_EQ(sender.session.outgoing_stats(2)->subscribers, 3u);
    for (FrameNumber n = 0; n < 2; ++n) {
        ASSERT_TRUE(send(n, n == 0));
        hub.deliver_all();
    }
    for (Party* viewer : {&a, &b, &c}) EXPECT_EQ(viewer->frames, (Frames{0, 1}));
}
