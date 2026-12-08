#include "media_session_fixture.h"

#include <optional>

using namespace ratcast;
using namespace ratcast::test;
using namespace std::chrono_literals;

// ── Playing in step ─────────────────────────────────────────────────────────

namespace {

/// Another host's clock: `base`'s, `ahead` of it.
class OffsetClock final : public Clock {
public:
    OffsetClock(const Clock& base, Duration ahead) : base_(base), ahead_(ahead) {}
    Timestamp now() const noexcept override { return base_.now() + ahead_; }

private:
    const Clock& base_;
    const Duration ahead_;
};

/// The sender's frames are captured on a clock an hour ahead of its session's.
constexpr Duration kCaptureAhead = 1h;
/// The viewers' clocks, against the sender's session's: no two hosts agree.
constexpr Duration kNearAhead = 1000s;
constexpr Duration kFarAhead = -7s;
/// How far each is from the sender, one way.
constexpr Duration kNearWay = 10ms;
constexpr Duration kFarWay = 50ms;

/// A sender and two viewers, each on a clock of its own.
class InStepTest : public ::testing::Test {
protected:
    InStepTest() {
        for (Party* viewer : {&nearby, &distant}) {
            viewer->session.on_peer_connected(sender.id);
            sender.session.on_peer_connected(viewer->id);
        }
        hub.deliver_all();
    }

    /// `viewer` needs `latency` from a capture to playing it, as the sender's
    /// capture clock sees it: so much more on its own clock. Its probe goes,
    /// is answered, and what it needs told, `one_way` each hop.
    void need(Party& viewer, Duration latency) {
        viewer.session.set_playout_need(sender.id, latency + ahead(viewer));
        for (int hop = 0; hop < 3; ++hop) {
            clock.advance(&viewer == &nearby ? kNearWay : kFarWay);
            hub.deliver_queued();
        }
        hub.deliver_all();  // the delay, if it changed: when it comes does not matter
    }

    /// The viewer's clock less the sender's capture clock.
    Duration ahead(const Party& viewer) const {
        return (&viewer == &nearby ? kNearAhead : kFarAhead) - kCaptureAhead;
    }

    std::optional<CommonPlayout> playout(const Party& viewer) const {
        return viewer.session.common_playout(sender.id);
    }

    /// Let `d` pass, a tick every 10 ms.
    void advance(Duration d) {
        for (Duration passed{}; passed < d; passed += 10ms) {
            clock.advance(10ms);
            for (Party* party : {&sender, &nearby, &distant}) party->session.tick();
            hub.deliver_all();
        }
    }

    ManualClock clock{Timestamp{100s}};
    OffsetClock capture{clock, kCaptureAhead};
    OffsetClock near_clock{clock, kNearAhead};
    OffsetClock far_clock{clock, kFarAhead};
    Hub hub;
    Party sender{hub, clock, 1, SessionConfig{.capture_clock = &capture}};
    Party nearby{hub, near_clock, 2};
    Party distant{hub, far_clock, 3};
};

}  // namespace

TEST_F(InStepTest, ViewersPlayAShareAtTheMostAnyOfThemNeeds) {
    need(nearby, 60ms);
    need(distant, 150ms);
    const Duration delay = 150ms + CommonDelay::kMargin;
    ASSERT_TRUE(playout(nearby));
    ASSERT_TRUE(playout(distant));
    EXPECT_EQ(playout(nearby)->delay, delay);
    EXPECT_EQ(playout(distant)->delay, delay);
    // Each on its own clock — the same moment.
    EXPECT_EQ(playout(nearby)->offset, delay + ahead(nearby));
    EXPECT_EQ(playout(distant)->offset, delay + ahead(distant));
}

TEST_F(InStepTest, AViewerAloneKeepsItsOwnTime) {
    need(nearby, 60ms);
    EXPECT_FALSE(playout(nearby));
    EXPECT_EQ(hub.delivered[wire::MessageKind::PlayoutDelay], 0);
}

TEST_F(InStepTest, AViewerThatStopsOrLeavesNoLongerCounts) {
    need(nearby, 60ms);
    need(distant, 150ms);
    distant.session.set_playout_need(sender.id, std::nullopt);
    hub.deliver_all();
    EXPECT_FALSE(playout(nearby)) << "alone again";

    need(distant, 150ms);
    ASSERT_TRUE(playout(nearby));
    sender.session.on_peer_disconnected(distant.id);
    hub.deliver_all();
    EXPECT_FALSE(playout(nearby));
}

TEST_F(InStepTest, ANeedIsToldAsItChanges) {
    need(nearby, 60ms);
    need(distant, 150ms);
    const int told = hub.delivered[wire::MessageKind::PlayoutNeed];
    distant.session.set_playout_need(sender.id, 153ms + ahead(distant));
    hub.deliver_all();
    EXPECT_EQ(hub.delivered[wire::MessageKind::PlayoutNeed], told) << "no news";

    distant.session.set_playout_need(sender.id, 300ms + ahead(distant));
    hub.deliver_all();
    EXPECT_EQ(hub.delivered[wire::MessageKind::PlayoutNeed], told + 1);
    EXPECT_EQ(playout(nearby)->delay, 300ms + CommonDelay::kMargin) << "up at once";

    // Down only once it stayed down.
    distant.session.set_playout_need(sender.id, 150ms + ahead(distant));
    hub.deliver_all();
    advance(CommonDelay::kLowerAfter - 100ms);
    EXPECT_EQ(playout(nearby)->delay, 300ms + CommonDelay::kMargin);
    advance(200ms);
    EXPECT_EQ(playout(nearby)->delay, 150ms + CommonDelay::kMargin);
}

TEST_F(InStepTest, AClockIsProbedOftenAtFirstThenEverySecondUntilNoLongerPlayed) {
    nearby.session.set_playout_need(sender.id, 60ms + ahead(nearby));
    advance(1s);
    EXPECT_EQ(hub.delivered[wire::MessageKind::ClockProbe], 5);
    advance(2s);
    EXPECT_EQ(hub.delivered[wire::MessageKind::ClockProbe], 7);
    EXPECT_EQ(hub.delivered[wire::MessageKind::ClockEcho], 7);

    nearby.session.set_playout_need(sender.id, std::nullopt);
    advance(3s);
    EXPECT_EQ(hub.delivered[wire::MessageKind::ClockProbe], 7);
}

TEST_F(InStepTest, NeedAndDelayAreSaidAgainWhenALinkLostARace) {
    need(nearby, 60ms);
    need(distant, 150ms);
    const int needs = hub.delivered[wire::MessageKind::PlayoutNeed];
    const int delays = hub.delivered[wire::MessageKind::PlayoutDelay];
    nearby.session.on_peer_rerouted(sender.id);
    sender.session.on_peer_rerouted(nearby.id);
    hub.deliver_all();
    EXPECT_EQ(hub.delivered[wire::MessageKind::PlayoutNeed], needs + 1);
    EXPECT_EQ(hub.delivered[wire::MessageKind::PlayoutDelay], delays + 1);
    EXPECT_EQ(playout(nearby)->delay, 150ms + CommonDelay::kMargin);
}
