#pragma once

#include "ratcast/client/call.h"
#include "ratcast/client/camera.h"
#include "ratcast/client/screen_share.h"
#include "ratcast/client/voice.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <map>
#include <mutex>
#include <span>
#include <thread>
#include <utility>
#include <vector>

#include "ratcast/engine/pattern_source.h"
#include "ratcast/engine/tone_source.h"
#include "ratcast/engine/virtual_output.h"

namespace ratcast::test {
using namespace std::chrono_literals;

/// A call on loopback, of this test's own protocol: calls of other tests
/// running alongside never connect to it.
inline CallConfig config(std::optional<RatsUrl> dial = std::nullopt) {
    const auto* test = ::testing::UnitTest::GetInstance()->current_test_info();
    return CallConfig{
        .bind_address = "127.0.0.1",
        .dial = std::move(dial),
        .built_in_servers = {},
        .protocol = std::string("ratcast-test/") + test->test_suite_name() + "." + test->name(),
        .watch_network = false,
    };
}

/// A member of a room on loopback.
inline CallConfig room(std::optional<RatsUrl> dial = std::nullopt) {
    CallConfig config = ratcast::test::config(std::move(dial));
    config.mesh = true;
    return config;
}

template <typename Predicate>
bool wait_for(Predicate predicate, std::chrono::milliseconds timeout = 10s) {
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    while (std::chrono::steady_clock::now() < deadline) {
        if (predicate()) return true;
        std::this_thread::sleep_for(5ms);
    }
    return predicate();
}

/// Sound that runs out: a few blocks of the tone, then the end.
class ShortSound final : public AudioSource {
public:
    ~ShortSound() override { stop(); }

    const AudioFormat& format() const noexcept override { return tone_.format; }

    Result<void> start(Sink sink, EndHandler ended) override {
        thread_ = std::thread([this, sink = std::move(sink), ended = std::move(ended)] {
            for (uint64_t block = 0; block < 5; ++block) {
                sink(draw_tone(tone_, block * 480, 480, SteadyClock::instance().now()));
            }
            ended({});
        });
        return {};
    }

    void stop() override {
        if (thread_.joinable()) thread_.join();
    }

private:
    const ToneConfig tone_{};
    std::thread thread_;
};

/// One side of a call: what it played and what it was told.
class Side {
public:
    ~Side() { hang_up(); }

    void start(CallConfig config, bool pictures = true, bool camera = true) {
        if (pictures) {
            config.playback.pictures = [this](VideoFrame) {
                std::lock_guard lock(mutex_);
                ++pictures_;
            };
        }
        if (camera) {
            config.playback.cameras = [this](const PeerId& peer) -> VideoPlayer::Sink {
                {
                    std::lock_guard lock(mutex_);
                    cameras_asked_.push_back(peer);
                }
                return [this](VideoFrame) {
                    std::lock_guard lock(mutex_);
                    ++camera_pictures_;
                };
            };
        }
        config.playback.sound = &speaker_;
        config.playback.heard = [this](const PeerId& peer, Timestamp, Timestamp) {
            std::lock_guard lock(mutex_);
            ++heard_;
            ++heard_from_[peer];
        };
        Result<std::unique_ptr<Call>> started = Call::start(std::move(config), handlers());
        ASSERT_TRUE(started) << to_string(started.error());
        call_ = std::move(*started);
    }

    void publish_pattern(uint32_t width = 320, uint32_t height = 240) {
        VideoPublisherConfig video;
        video.label = "pattern";
        video.encoder.bitrate = 1'000'000;
        video.start_bitrate = 1'000'000;
        ASSERT_TRUE(call_->publish(
            std::make_unique<PatternSource>(PatternConfig{PixelFormat::NV12, width, height, 30, 1}),
            video));
    }

    void publish_voice() {
        ASSERT_TRUE(ratcast::publish_voice(
            *call_, std::make_unique<ToneSource>(ToneConfig{.level = 0.5f})));
    }

    /// A voice and a camera, as one in a call has.
    void publish_voice_and_camera() {
        publish_voice();
        ASSERT_TRUE(publish_camera(*call_, std::make_unique<PatternSource>(
                                               PatternConfig{PixelFormat::NV12, 160, 120, 30, 1})));
    }

    void publish_tone() {
        ASSERT_TRUE(call_->publish(std::make_unique<ToneSource>(ToneConfig{.level = 0.5f}),
                                   AudioPublisherConfig{.label = "tone"}));
    }

    void hang_up() { call_.reset(); }

    Call& operator*() { return *call_; }
    Call* operator->() { return call_.get(); }
    librats::HostEndpoint address() const { return {"127.0.0.1", call_->port()}; }

    size_t pictures() {
        std::lock_guard lock(mutex_);
        return pictures_;
    }
    size_t heard() {
        std::lock_guard lock(mutex_);
        return heard_;
    }
    size_t heard_from(const PeerId& peer) {
        std::lock_guard lock(mutex_);
        const auto it = heard_from_.find(peer);
        return it != heard_from_.end() ? it->second : 0;
    }
    /// The loudest sample the speaker plays over `span`, from a little after
    /// now: what was pulled before is played out first.
    float loudest(std::chrono::milliseconds span = 200ms) {
        std::this_thread::sleep_for(50ms);
        loudest_ = 0.0f;
        std::this_thread::sleep_for(span);
        return loudest_;
    }
    size_t camera_pictures() {
        std::lock_guard lock(mutex_);
        return camera_pictures_;
    }
    /// The peers whose cameras it was asked where to show, in order.
    std::vector<PeerId> cameras_asked() {
        std::lock_guard lock(mutex_);
        return cameras_asked_;
    }
    /// What it was told, in order: "joined", "playing tone", "ended tone",
    /// "source 2 ended", ...
    std::vector<std::string> events() {
        std::lock_guard lock(mutex_);
        return events_;
    }
    bool told(const std::string& event) {
        const std::vector<std::string> all = events();
        return std::ranges::find(all, event) != all.end();
    }
    size_t told_times(const std::string& event) {
        return static_cast<size_t>(std::ranges::count(events(), event));
    }
    /// What came of fetching the file of `id`, once it did.
    std::optional<Result<std::string>> fetched(const FileId& id) {
        std::lock_guard lock(mutex_);
        const auto it = fetched_.find(id);
        return it != fetched_.end() ? std::optional(it->second) : std::nullopt;
    }
    uint64_t received(const FileId& id) {
        std::lock_guard lock(mutex_);
        return received_[id];
    }

private:
    CallHandlers handlers() {
        return CallHandlers{
            .joined = [this](const PeerId&) { tell("joined"); },
            .left = [this](const PeerId&) { tell("left"); },
            .lost = [this](const PeerId&) { tell("lost"); },
            .playing =
                [this](const PeerId&, const StreamDescription& stream, Result<void> outcome) {
                    tell((outcome ? "playing " : "failed ") + stream.label);
                },
            .ended = [this](const PeerId&,
                            const StreamDescription& stream) { tell("ended " + stream.label); },
            .presence =
                [this](const PeerId&, const Presence& presence) {
                    tell("presence " + presence.name + (presence.muted ? " muted" : ""));
                },
            .said =
                [this](const ChatMessage& message) {
                    tell("said " + message.name + ": " + message.text);
                },
            .file_progress =
                [this](const FileId& id, uint64_t received, uint64_t) {
                    std::lock_guard lock(mutex_);
                    received_[id] = received;
                },
            .file_fetched =
                [this](const FileId& id, Result<std::string> path) {
                    std::lock_guard lock(mutex_);
                    fetched_.insert_or_assign(id, std::move(path));
                },
            .source_ended =
                [this](StreamId stream, Result<void> outcome) {
                    tell("source " + std::to_string(stream) + (outcome ? " ended" : " failed"));
                },
        };
    }

    void tell(std::string event) {
        std::lock_guard lock(mutex_);
        events_.push_back(std::move(event));
    }

    std::mutex mutex_;
    size_t pictures_ = 0;
    size_t camera_pictures_ = 0;
    std::vector<PeerId> cameras_asked_;
    size_t heard_ = 0;
    std::map<PeerId, size_t> heard_from_;
    std::vector<std::string> events_;
    std::map<FileId, Result<std::string>> fetched_;
    std::map<FileId, uint64_t> received_;
    std::atomic<float> loudest_{0.0f};
    VirtualOutput speaker_{
        VirtualOutputConfig{}, [this](std::span<const float> samples, Timestamp) {
            float block = 0.0f;
            for (const float sample : samples) {
                block = std::max(block, std::abs(sample));
            }
            float most = loudest_.load();
            while (block > most && !loudest_.compare_exchange_weak(most, block)) {}
        }};
    std::unique_ptr<Call> call_;  ///< last: it plays into the rest
};

class CallTest : public ::testing::Test {
protected:
    void SetUp() override {
        if (!open_audio_encoder({})) GTEST_SKIP() << "no Opus here";
    }
};

}  // namespace ratcast::test
