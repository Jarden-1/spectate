#pragma once

#include "ratcast/engine/video_codec.h"

#include <memory>

// Destruction can enter blocking Android codec and EGL teardown. Preserve
// synchronous replacement on the publisher thread when changing resolution.
class MobileEncoder final : public ratcast::VideoEncoder {
public:
    explicit MobileEncoder(std::unique_ptr<ratcast::VideoEncoder> encoder);
    ~MobileEncoder() override;

    const ratcast::VideoEncoderInfo& info() const noexcept override { return encoder_->info(); }
    ratcast::Result<void> encode(const ratcast::VideoFrame& picture, bool keyframe, Sink sink) override {
        return encoder_->encode(picture, keyframe, sink);
    }
    void set_bitrate(uint32_t bitrate) override { encoder_->set_bitrate(bitrate); }
    ratcast::Result<void> flush(Sink sink) override { return encoder_->flush(sink); }
    static bool stopping();

private:
    std::unique_ptr<ratcast::VideoEncoder> encoder_;
};
