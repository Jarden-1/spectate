#pragma once

#include "ratcast/engine/video_codec.h"

#include <memory>

// Surface encoders may block in EGL during screen-off. Keep codec calls
// serialized on a dedicated thread, without retaining publisher callbacks.
class MobileEncoder final : public ratcast::VideoEncoder {
public:
    explicit MobileEncoder(std::unique_ptr<ratcast::VideoEncoder> encoder);
    ~MobileEncoder() override;

    const ratcast::VideoEncoderInfo& info() const noexcept override { return info_; }
    ratcast::Result<void> encode(const ratcast::VideoFrame& picture, bool keyframe,
                                 Sink sink) override;
    void set_bitrate(uint32_t bitrate) override;
    ratcast::Result<void> flush(Sink sink) override;
    static bool stopping();
    static bool stalled();

private:
    struct Worker;
    ratcast::VideoEncoderInfo info_;
    std::unique_ptr<ratcast::VideoEncoder> encoder_;
    std::shared_ptr<Worker> worker_;
};
