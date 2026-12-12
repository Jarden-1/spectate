// Android hardware backend. The non-video entries follow engine/src/ffmpeg_unavailable.cpp.
#include "mobile_encoder.h"
#include "about/libraries_backend.h"
#include "android/mediacodec_encoder.h"
#include "ratcast/engine/file_source.h"
#include "ratcast/engine/media_writer.h"
#include "ratcast/engine/video_convert.h"
#include "video/codec_backend.h"

namespace ratcast {

Result<std::unique_ptr<FileSource>> open_file_source(const FileSourceOptions&, Clock&) {
    return fail(Errc::Unavailable);
}

Result<std::unique_ptr<MediaWriter>> open_media_writer(const MediaWriterConfig&) {
    return fail(Errc::Unavailable);
}

struct FrameScaler::State {};

FrameScaler::FrameScaler() = default;
FrameScaler::~FrameScaler() = default;

Result<VideoFrame> FrameScaler::scale(const VideoFrame&, uint32_t, uint32_t) {
    return fail(Errc::Unavailable);
}

namespace backend {
namespace {

const char* encoder_name(Codec codec) {
    switch (codec) {
        case Codec::H264: return "h264_mediacodec";
        case Codec::H265: return "hevc_mediacodec";
        default: return nullptr;
    }
}

}  // namespace

std::vector<std::string> video_encoder_candidates(Codec codec) {
    if (const auto* name = encoder_name(codec)) return {name};
    return {};
}

Result<std::unique_ptr<VideoEncoder>> open_video_encoder(const VideoEncoderConfig& config) {
    const auto* name = encoder_name(config.codec);
    if (!name || !config.allow_hardware || (!config.encoder.empty() && config.encoder != name))
        return fail(Errc::Unavailable);
    auto encoder = android::open_mediacodec_encoder(config);
    if (!encoder) return fail(encoder.error());
    std::unique_ptr<VideoEncoder> wrapped = std::make_unique<MobileEncoder>(std::move(*encoder));
    return wrapped;
}

Result<std::unique_ptr<VideoDecoder>> open_video_decoder(const VideoDecoderConfig&) {
    // video_codec.cpp tries the Android hardware decoder before this fallback.
    return fail(Errc::Unavailable);
}

std::vector<Codec> video_decoders() { return {}; }

void set_codec_logging(bool) {}

std::string codec_library() { return "Android MediaCodec"; }

}  // namespace backend
}  // namespace ratcast
