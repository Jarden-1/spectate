#pragma once

#include "ratcast/engine/video_codec.h"

namespace ratcast::openh264 {

Result<std::unique_ptr<VideoEncoder>> open_encoder(const VideoEncoderConfig& config);

}  // namespace ratcast::openh264
