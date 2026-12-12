#include "media/spectate_stream_quality.h"

#include <gtest/gtest.h>

#include <string>

#include "ratcast/client/size_adapter.h"

namespace ratcast::app {
namespace {

using namespace std::chrono_literals;

TEST(SpectateStreamQuality, MatchesFrameRateBitrateAndResolution) {
    const auto original = spectate_game_share_config(1440, 60);
    const auto reduced = spectate_game_share_config(1440, 30);
    EXPECT_EQ(original.video.frame_rate_num, 60u);
    EXPECT_EQ(original.video.bitrate, 8'000'000u);
    EXPECT_TRUE(original.protect_single_viewer_loss);
    EXPECT_FALSE(ScreenShareConfig{}.protect_single_viewer_loss);
    EXPECT_EQ(original.high_resolution_min_bitrate, 5'000'000u);
    EXPECT_EQ(reduced.video.frame_rate_num, 30u);
    EXPECT_EQ(reduced.max_lines, 1440u);
    EXPECT_EQ(reduced.video.bitrate, 4'500'000u);
    EXPECT_EQ(reduced.size_adaptation_bitrate, 2'800'000u);
    EXPECT_EQ(reduced.high_resolution_min_bitrate, 3'000'000u);
    EXPECT_EQ(reduced.latency, original.latency);
    EXPECT_EQ(spectate_game_share_config(1080, 30).video.bitrate, 2'800'000u);
    EXPECT_EQ(spectate_game_share_config(720, 30).video.bitrate, 1'800'000u);
    EXPECT_EQ(spectate_game_share_config(0, 55).video.bitrate, original.video.bitrate);
}

TEST(SpectateStreamQuality, HigherBitrateCapsApplyOnlyTo1440pAt60Fps) {
    for (const int cap : {12, 16}) {
        const auto profile = spectate_game_share_config(1440, 60, cap);
        EXPECT_EQ(profile.video.bitrate, uint32_t(cap) * 1'000'000u);
        EXPECT_EQ(profile.max_lines, 1440u);
        EXPECT_EQ(profile.video.frame_rate_num, 60u);
        EXPECT_EQ(profile.high_resolution_min_bitrate, 5'000'000u);
        EXPECT_FALSE(profile.bitrate_by_size);
        EXPECT_EQ(spectate_game_share_config(1440, 30, cap).video.bitrate, 4'500'000u);
        EXPECT_EQ(spectate_game_share_config(1080, 60, cap).video.bitrate, 4'000'000u);
        EXPECT_EQ(spectate_game_share_config(720, 60, cap).video.bitrate, 2'500'000u);
    }
    EXPECT_EQ(spectate_game_share_config(1440, 60, -1).video.bitrate, 8'000'000u);
    EXPECT_EQ(spectate_game_share_config(1440, 60, 100).video.bitrate, 8'000'000u);
}

TEST(SpectateStreamQuality, ReducedProfileCanRetainOrRecover1440pWithinFourMegabits) {
    const auto resolution_at = [](int fps) {
        const auto profile = spectate_game_share_config(1440, fps);
        SizeAdapter adapter({.max_lines = profile.max_lines,
                             .frame_rate = profile.video.frame_rate_num,
                             .at_1080p = profile.size_adaptation_bitrate,
                             .high_resolution_min_bitrate = profile.high_resolution_min_bitrate},
                            Timestamp{});
        for (int second = 1; second <= 20; ++second) {
            adapter.update(Timestamp{} + 1s * second, 2560, 1440, 2'900'000, {});
        }
        EXPECT_EQ(adapter.lines(), 1080u);
        for (int second = 21; second <= 47; ++second) {
            adapter.update(Timestamp{} + 1s * second, 2560, 1440, 4'000'000, {});
        }
        return adapter.lines();
    };
    EXPECT_EQ(resolution_at(60), 1080u);
    EXPECT_EQ(resolution_at(30), 1440u);
}

TEST(SpectateStreamQuality, RequiresGameDropsAndPressureOnRelevantPaths) {
    const PeerId first{};
    const auto second = PeerId::from_hex(std::string(64, '1')).value();
    const auto unrelated = PeerId::from_hex(std::string(64, '2')).value();
    SentStreamReport video;
    video.viewer_paths = {{first}, {second}};
    std::vector<PathReport> paths{{.peer = first, .busy = true, .queue = 120ms},
                                  {.peer = second},
                                  {.peer = unrelated, .expired = 100}};
    EXPECT_FALSE(spectate_shared_path_congested(video, paths));
    video.dropped = 20;
    EXPECT_FALSE(spectate_shared_path_congested(video, paths));
    paths[1].expired = 3;
    EXPECT_TRUE(spectate_shared_path_congested(video, paths));
    video.viewer_paths = {{first}, {first}};  // a relay carrying two viewers
    paths[1].expired = 0;
    EXPECT_TRUE(spectate_shared_path_congested(video, paths));
    video.viewer_paths = {{first}};
    EXPECT_TRUE(spectate_shared_path_congested(video, paths));
    paths[0].busy = false;
    EXPECT_FALSE(spectate_shared_path_congested(video, paths));
}

TEST(SpectateStreamQuality, RelayFeedbackUsesEachViewerEvenWhenHostUplinkIsClear) {
    const PeerId relay{};
    SentStreamReport video;
    video.viewer_paths = {{relay, true}, {relay, false}};
    EXPECT_FALSE(spectate_shared_path_congested(video, {}));
    video.viewer_paths[1].relay_congested = true;
    EXPECT_TRUE(spectate_shared_path_congested(video, {}));
}

TEST(SpectateStreamQuality, ViewerHintUsesMissingOrLatePicturesAndIgnoresDecodeDrops) {
    ReceivedVideoReport video{.width = 1920, .dropped = 15};
    EXPECT_FALSE(spectate_viewer_missing_pictures(video));
    video.lost = 3;
    EXPECT_TRUE(spectate_viewer_missing_pictures(video));
    video.lost = 0;
    video.late = 3;
    EXPECT_TRUE(spectate_viewer_missing_pictures(video));
    video.width = 0;
    EXPECT_FALSE(spectate_viewer_missing_pictures(video));
}

TEST(SpectateStreamQuality, WaitsForStableEvidenceAndShowsOnlyOncePerStream) {
    SpectateQualityHint hint;
    for (int sample = 0; sample < 9; ++sample) EXPECT_FALSE(hint.sample(1s, true));
    EXPECT_FALSE(hint.sample(3s, true)) << "background suspension breaks the sequence";
    for (int sample = 0; sample < 4; ++sample) EXPECT_FALSE(hint.sample(1s, true));
    EXPECT_FALSE(hint.sample(1s, false)) << "a good sample clears accumulated congestion";
    for (int sample = 0; sample < 4; ++sample) EXPECT_FALSE(hint.sample(1s, true));
    EXPECT_TRUE(hint.sample(1s, true));
    EXPECT_FALSE(hint.sample(1s, true));
    EXPECT_FALSE(hint.sample(1s, false));
    EXPECT_FALSE(hint.sample(1s, true));
}

}  // namespace
}  // namespace ratcast::app
