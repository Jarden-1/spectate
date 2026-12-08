#pragma once

#include "media_session_fixture.h"

#include <gtest/gtest.h>

namespace ratcast::test {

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

    ManualClock clock{Timestamp{std::chrono::seconds(100)}};
    Hub hub;
    /// Every copy from the sender: its viewers here are not connected to each
    /// other, and the tree is TreeTest's.
    Party sender{hub, clock, 1, SessionConfig{.relays = false}};
    Party receiver{hub, clock, 2};
};

}  // namespace ratcast::test
