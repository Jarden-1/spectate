#pragma once

#include "ratcast/client/call_monitor.h"
#include "ratcast/client/screen_share.h"

namespace ratcast::app {

/// One profile configures both the game capture ceiling and the video encoder.
ScreenShareConfig spectate_game_share_config(int lines, int frame_rate, int bitrate_mbps = 8);

bool spectate_shared_path_congested(const SentStreamReport& video,
                                    const std::vector<PathReport>& paths);
bool spectate_viewer_missing_pictures(const ReceivedVideoReport& video);

/// Accumulate consecutive evidence after the stream settles. Notify once
/// until the owner resets the tracker for a new share or viewer stream.
class SpectateQualityHint {
public:
    bool sample(Duration interval, bool impaired);

private:
    Duration elapsed_{};
    Duration impaired_{};
    bool notified_ = false;
};

}  // namespace ratcast::app
