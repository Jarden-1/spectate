#include "openh264/video_encoder.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <span>
#include <utility>

#include <wels/codec_api.h>

#include "ffmpeg/av.h"
#include "ratcast/engine/video_convert.h"
#include "video/picture_spacing.h"

namespace ratcast::openh264 {
namespace {

struct EncoderDeleter {
    void operator()(ISVCEncoder* encoder) const noexcept { WelsDestroySVCEncoder(encoder); }
};

using NativeEncoder = std::unique_ptr<ISVCEncoder, EncoderDeleter>;

class Encoder final : public VideoEncoder {
public:
    Encoder(NativeEncoder encoder, const VideoEncoderConfig& config)
        : encoder_(std::move(encoder)),
          config_(config),
          spacing_(config.frame_rate_num, config.frame_rate_den) {}

    bool initialize() {
        SEncParamExt options{};
        if (encoder_->GetDefaultParams(&options) != cmResultSuccess) return false;
        const int width = static_cast<int>(config_.width);
        const int height = static_cast<int>(config_.height);
        options.iPicWidth = width;
        options.iPicHeight = height;
        options.iUsageType = CAMERA_VIDEO_REAL_TIME;
        options.iRCMode = RC_BITRATE_MODE;
        options.iTemporalLayerNum = 1;
        options.iSpatialLayerNum = 1;
        // Ratcast owns the keyframe schedule. Automatic scene cuts also
        // break the bandwidth budget on rapidly changing screen content.
        options.bEnableSceneChangeDetect = false;
        options.bEnableFrameSkip = false;
        options.uiIntraPeriod = config_.keyframe_interval;
        options.iMaxQp = 51;
        options.iMultipleThreadIdc = 0;
        const double nominal_fps =
            static_cast<double>(config_.frame_rate_num) / config_.frame_rate_den;
        options.fMaxFrameRate =
            static_cast<float>(std::clamp(nominal_fps, 1.0, double(options.fMaxFrameRate)));
        // The library clamps its configured frame rate. Compensate its
        // per-picture budget without limiting the rate of submitted frames.
        nominal_rate_ratio_ = options.fMaxFrameRate / nominal_fps;
        applied_rate_ = requested_rate();
        options.iTargetBitrate = applied_rate_;
        options.iMaxBitrate = UNSPECIFIED_BIT_RATE;
        auto& layer = options.sSpatialLayers[0];
        layer.iVideoWidth = width;
        layer.iVideoHeight = height;
        layer.fFrameRate = options.fMaxFrameRate;
        layer.iSpatialBitrate = options.iTargetBitrate;
        layer.iMaxSpatialBitrate = options.iMaxBitrate;
        layer.uiProfileIdc = PRO_BASELINE;
        AVCodecContext color{};
        av::set_color_space(color, config_.color_space);
        layer.bVideoSignalTypePresent = true;
        layer.uiVideoFormat = VF_UNDEF;
        layer.bFullRange = color.color_range == AVCOL_RANGE_JPEG;
        layer.bColorDescriptionPresent = true;
        layer.uiColorPrimaries = static_cast<unsigned char>(color.color_primaries);
        layer.uiTransferCharacteristics = static_cast<unsigned char>(color.color_trc);
        layer.uiColorMatrix = static_cast<unsigned char>(color.colorspace);
        return encoder_->InitializeExt(&options) == cmResultSuccess;
    }

    const VideoEncoderInfo& info() const noexcept override { return info_; }

    Result<void> encode(const VideoFrame& picture, bool keyframe, Sink sink) override {
        if (picture.format() == PixelFormat::BGRA || picture.width() != config_.width ||
            picture.height() != config_.height || picture.color_space() != config_.color_space)
            return fail(Errc::InvalidArgument);
        if (picture.gpu() || picture.format() != PixelFormat::I420) {
            auto mapped = convert_frame(picture, PixelFormat::I420, config_.color_space);
            if (!mapped) return fail(mapped.error());
            return encode(*mapped, keyframe, sink);
        }

        spacing_.add(picture.capture_time());
        const int rate = requested_rate();
        if (rate_changed_ || std::abs(double(rate) / applied_rate_ - 1) > 0.1) {
            SBitrateInfo target{SPATIAL_LAYER_ALL, rate};
            if (encoder_->SetOption(ENCODER_OPTION_BITRATE, &target) != cmResultSuccess)
                return fail(Errc::Internal);
            applied_rate_ = rate;
            rate_changed_ = false;
        }
        if ((keyframe || force_keyframe_) && encoder_->ForceIntraFrame(true) != cmResultSuccess)
            return fail(Errc::Internal);
        force_keyframe_ = false;

        SSourcePicture source{};
        source.iColorFormat = videoFormatI420;
        source.iPicWidth = static_cast<int>(config_.width);
        source.iPicHeight = static_cast<int>(config_.height);
        source.uiTimeStamp = std::chrono::duration_cast<std::chrono::milliseconds>(
                                 picture.capture_time().time_since_epoch())
                                 .count();
        for (size_t plane = 0; plane < picture.plane_count(); ++plane) {
            source.pData[plane] = const_cast<unsigned char*>(picture.plane(plane).data);
            source.iStride[plane] = static_cast<int>(picture.plane(plane).stride);
        }
        SFrameBSInfo frame{};
        if (encoder_->EncodeFrame(&source, &frame) != cmResultSuccess ||
            frame.iFrameSizeInBytes <= 0)
            return fail(Errc::Internal);

        EncodedVideo out;
        out.info.number = number_++;
        out.info.capture_time = picture.capture_time();
        out.info.keyframe = frame.eFrameType == videoFrameTypeIDR;
        if (!out.info.keyframe && out.info.number > 0) out.info.references = {out.info.number - 1};
        out.payload = allocate_frame_payload(static_cast<size_t>(frame.iFrameSizeInBytes));
        for (int i = 0; i < frame.iLayerNum; ++i) {
            const auto& layer = frame.sLayerInfo[i];
            size_t size = 0;
            for (int nal = 0; nal < layer.iNalCount; ++nal)
                size += static_cast<size_t>(layer.pNalLengthInByte[nal]);
            out.payload.append(std::span(layer.pBsBuf, size));
        }
        sink(std::move(out));
        return {};
    }

    void set_bitrate(uint32_t value) override {
        if (value == 0 || value == config_.bitrate) return;
        config_.bitrate = value;
        rate_changed_ = true;
    }

    Result<void> flush(Sink) override {
        force_keyframe_ = true;
        return {};
    }

private:
    int requested_rate() const {
        const double rate = spacing_.told_bitrate(config_.bitrate) * nominal_rate_ratio_;
        return static_cast<int>(std::clamp(rate, 1.0, double(std::numeric_limits<int>::max())));
    }

    NativeEncoder encoder_;
    VideoEncoderConfig config_;
    const VideoEncoderInfo info_{"libopenh264", Codec::H264, false, PixelFormat::I420};
    PictureSpacing spacing_;
    double nominal_rate_ratio_ = 1;
    int applied_rate_ = 0;
    FrameNumber number_ = 0;
    bool rate_changed_ = false;
    bool force_keyframe_ = true;
};

}  // namespace

Result<std::unique_ptr<VideoEncoder>> open_encoder(const VideoEncoderConfig& config) {
    ISVCEncoder* encoder = nullptr;
    if (WelsCreateSVCEncoder(&encoder) != cmResultSuccess) return fail(Errc::Unavailable);
    auto result = std::make_unique<Encoder>(NativeEncoder(encoder), config);
    if (!result->initialize()) return fail(Errc::Unavailable);
    return std::unique_ptr<VideoEncoder>(std::move(result));
}

}  // namespace ratcast::openh264
