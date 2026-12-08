#pragma once

#include "call_controller.h"

#include <gtest/gtest.h>

#include <QCoreApplication>

#include <atomic>
#include <chrono>
#include <thread>
#include <utility>

#include "ratcast/engine/pattern_source.h"
#include "ratcast/engine/tone_source.h"
#include "ratcast/engine/virtual_output.h"

namespace ratcast::app::test {
using namespace std::chrono_literals;
using State = CallController::State;

/// Run the event loop until `predicate` holds, or `timeout` passes.
template <typename Predicate>
bool wait_for(Predicate predicate, std::chrono::milliseconds timeout = 10s) {
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    while (std::chrono::steady_clock::now() < deadline) {
        QCoreApplication::processEvents();
        if (predicate()) return true;
        std::this_thread::sleep_for(5ms);
    }
    return predicate();
}

/// Pictures that run out: the pattern, a few frames of it, then the end.
class ShortPattern final : public VideoSource {
public:
    ~ShortPattern() override { stop(); }
    Result<void> start(Sink sink, EndHandler ended) override {
        thread_ = std::thread([sink = std::move(sink), ended = std::move(ended)] {
            const PatternConfig pattern{PixelFormat::NV12, 320, 240, 30, 1};
            for (uint64_t i = 0; i < 10; ++i) {
                sink(draw_pattern(pattern, i, SteadyClock::instance().now()));
                std::this_thread::sleep_for(33ms);
            }
            ended({});
        });
        return {};
    }
    void stop() override {
        if (thread_.joinable()) thread_.join();
    }

private:
    std::thread thread_;
};

/// Screens kept on, by every side: the system's left alone.
inline std::atomic<int> g_screens_kept{0};

class KeptAwake final : public ScreenAwake {
public:
    KeptAwake() { ++g_screens_kept; }
    ~KeptAwake() override { --g_screens_kept; }
    bool held() const noexcept override { return true; }
};

/// Calls the system is told of, by every side, and how often told again.
inline std::atomic<int> g_calls_told{0};
inline std::atomic<int> g_calls_updated{0};

class Told final : public InCall {
public:
    Told() { ++g_calls_told; }
    ~Told() override { --g_calls_told; }
    void update() override { ++g_calls_updated; }
};

/// The test's own: loopback, its own protocol, nothing kept, a pattern for
/// the screen and a tone for its sound, another for each voice, a speaker
/// that plays to nobody.
inline CallController::Environment environment() {
    const auto* test = ::testing::UnitTest::GetInstance()->current_test_info();
    CallController::Environment environment;
    environment.call.bind_address = "127.0.0.1";
    environment.call.protocol =
        std::string("ratcast-test/") + test->test_suite_name() + "." + test->name();
    environment.call.watch_network = false;
    environment.call.built_in_servers = {};
    environment.call.dht = false;  // a room met by its secret: at a test's server, if any
    environment.open_share = [](const ScreenShareConfig& config,
                                std::stop_token) -> Result<ScreenShareSources> {
        ScreenShareSources sources{.pictures = std::make_unique<PatternSource>(
                                       PatternConfig{PixelFormat::NV12, 320, 240, 30, 1})};
        if (config.sound) {
            sources.sound = std::make_unique<ToneSource>(ToneConfig{.format = {48'000, 2}});
        }
        return sources;
    };
    environment.open_speaker = [](const std::string&) {
        return std::make_unique<VirtualOutput>(VirtualOutputConfig{});
    };
    environment.open_microphone = [](const std::string&) {
        return std::make_unique<ToneSource>(ToneConfig{.frequency = 300, .level = 0.3f});
    };
    environment.open_camera = [](const std::string&) {
        return std::make_unique<PatternSource>(PatternConfig{PixelFormat::NV12, 160, 120, 30, 1});
    };
    environment.keep_screen_awake = [] { return std::make_unique<KeptAwake>(); };
    // Tones for voices: not for the echo canceller or the noise suppressor.
    environment.voice.processing.echo_cancellation = false;
    environment.voice.processing.noise_suppression = false;
    return environment;
}

class CallControllerTest : public ::testing::Test {
protected:
    void SetUp() override {
        VideoEncoderConfig probe;
        probe.width = 320;
        probe.height = 240;
        if (!open_video_encoder(probe)) GTEST_SKIP() << "no AV1 encoder here";
        if (!open_audio_encoder({})) GTEST_SKIP() << "no Opus here";
        for (CallController* side : {&ann_, &bob_, &carl_}) side->setEnvironment(environment());
        ann_.setName("Ann");
        bob_.setName("Bob");
        carl_.setName("Carl");
        bob_.setVideo(&bob_view_);
    }

    /// Ann's room made, and its invite on loopback.
    /// Ann's new room, and its link by the address it listens on: no server
    /// to meet at by its secret.
    QString make_room() {
        ann_.create();
        EXPECT_EQ(ann_.state(), State::InRoom) << ann_.notice().toStdString();
        EXPECT_EQ(ann_.invites().size(), 2) << "its secret, and the address it listens on";
        return address(ann_);
    }

    /// `side`'s room's link by the address it listens on, on loopback.
    static QString address(const CallController& side) {
        for (const QString& invite : side.invites())
            if (invite.startsWith("https://ratcast.app/r/#127.0.0.1:")) return invite;
        return {};
    }

    /// Bob in Ann's room, each knowing the other by name.
    void both_in() {
        bob_.join(make_room());
        ASSERT_TRUE(wait_for(
            [&] { return !member(ann_, "Bob").isEmpty() && !member(bob_, "Ann").isEmpty(); }));
    }

    static int members(const CallController& side) { return side.memberList().rowCount(); }
    /// The member of `side` called `name`; empty if none is.
    static QVariantMap member(const CallController& side, const QString& name) {
        for (int row = 0; row < members(side); ++row) {
            const QVariantMap member = side.memberList().get(row);
            if (member.value("name") == name) return member;
        }
        return {};
    }
    /// The id the others know `side` by, as `other` lists it.
    static QString id_of(const CallController& other, const QString& name) {
        return member(other, name).value("peerId").toString();
    }

    VideoView bob_view_;
    CallController ann_;
    CallController bob_;
    CallController carl_;
};

}  // namespace ratcast::app::test
