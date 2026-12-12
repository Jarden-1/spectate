#include "spectate_stream_quality.h"

#include <algorithm>
#include <chrono>

namespace ratcast::app {
namespace {

using namespace std::chrono_literals;
constexpr auto kSettle = 5s;
constexpr auto kConfirm = 5s;
constexpr auto kMaxSample = 2s;
constexpr auto kCongestedQueue = 100ms;

}  // namespace

ScreenShareConfig spectate_game_share_config(int lines, int frame_rate, int bitrate_mbps) {
    const bool reduced = frame_rate == 30;
    ScreenShareConfig config;
    config.window = true;
    config.protect_single_viewer_loss = true;
    config.sound = false;
    config.bitrate_by_size = false;
    config.video.frame_rate_num = reduced ? 30 : 60;
    switch (lines) {
        case 720:
            config.max_lines = 720;
            config.video.bitrate = reduced ? 1'800'000 : 2'500'000;
            break;
        case 1080:
            config.max_lines = 1080;
            config.video.bitrate = reduced ? 2'800'000 : 4'000'000;
            break;
        default:
            config.max_lines = 1440;
            config.video.bitrate = reduced ? 4'500'000 : 8'000'000;
            if (!reduced && (bitrate_mbps == 12 || bitrate_mbps == 16))
                config.video.bitrate = uint32_t(bitrate_mbps) * 1'000'000;
            break;
    }
    config.size_adaptation_bitrate = reduced ? 2'800'000 : 5'000'000;
    config.high_resolution_min_bitrate = reduced ? 3'000'000 : 5'000'000;
    // Leave time for another repair round on a relayed connection.
    config.latency = 300ms;
    return config;
}

bool spectate_shared_path_congested(const SentStreamReport& video,
                                    const std::vector<PathReport>& paths) {
    if (video.viewer_paths.empty()) return false;
    const size_t affected =
        std::ranges::count_if(video.viewer_paths, [&](const OutgoingViewerPath& viewer) {
            if (viewer.relay_congested) return true;
            const auto path = std::ranges::find(paths, viewer.next_hop, &PathReport::peer);
            return video.dropped > 0 && path != paths.end() &&
                   (path->expired > 0 || (path->busy && path->queue >= kCongestedQueue));
        });
    // One isolated path in a room with several watchers is not enough.
    // A congested hop to the relay may carry pictures for multiple watchers.
    return affected >= std::min(size_t{2}, video.viewer_paths.size());
}

bool spectate_viewer_missing_pictures(const ReceivedVideoReport& video) {
    return video.width > 0 && (video.lost >= 3 || video.late >= 3);
}

bool SpectateQualityHint::sample(Duration interval, bool impaired) {
    if (notified_ || interval <= Duration::zero()) return false;
    if (interval > kMaxSample) {
        impaired_ = {};
        return false;
    }
    if (elapsed_ < kSettle) {
        elapsed_ += interval;
        return false;
    }
    impaired_ = impaired ? impaired_ + interval : Duration{};
    notified_ = impaired_ >= kConfirm;
    return notified_;
}

}  // namespace ratcast::app
