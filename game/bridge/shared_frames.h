#pragma once

#include <windows.h>
#include <algorithm>
#include <cstdint>
#include <string>

extern "C" {
#include <libswscale/swscale.h>
}

#include "ratcast/engine/video_frame.h"

namespace spectate {

constexpr DWORD max_width = 2560;
constexpr DWORD max_height = 1440;
constexpr DWORD header_bytes = 24;
constexpr DWORD mapping_bytes = header_bytes + max_width * max_height * 4;

struct Handle {
    HANDLE value = nullptr;
    ~Handle() { if (value) CloseHandle(value); }
};

class Frames {
public:
    explicit Frames(const std::string& key) {
        mapping_.value = CreateFileMappingA(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0,
                                             mapping_bytes, ("Local\\BazzarSpectate-" + key).c_str());
        if (mapping_.value)
            bytes_ = static_cast<uint8_t*>(MapViewOfFile(mapping_.value, FILE_MAP_WRITE, 0, 0, mapping_bytes));
        mutex_.value = CreateMutexA(nullptr, FALSE, ("Local\\BazzarSpectate-lock-" + key).c_str());
    }

    ~Frames() {
        sws_freeContext(scaler_);
        if (bytes_) UnmapViewOfFile(bytes_);
    }

    bool ready() const { return bytes_ && mutex_.value; }

    void clear() {
        if (!ready()) return;
        const DWORD lock = WaitForSingleObject(mutex_.value, 50);
        if (lock != WAIT_OBJECT_0 && lock != WAIT_ABANDONED) return;
        auto* header = reinterpret_cast<uint32_t*>(bytes_);
        header[0] = ++sequence_;
        header[1] = 0;
        header[2] = 0;
        reinterpret_cast<int64_t*>(bytes_ + 16)[0] = 0;
        ReleaseMutex(mutex_.value);
    }

    void write(const ratcast::VideoFrame& incoming) {
        if (!ready()) return;
        auto frame = ratcast::download_frame(incoming, pool_);
        if (!frame || !frame->width() || !frame->height()) return;
        const auto format = frame->format();
        if (format != ratcast::PixelFormat::I420 && format != ratcast::PixelFormat::NV12) return;
        const int width = static_cast<int>(frame->width());
        const int height = static_cast<int>(frame->height());
        const int output_width = (std::min)(width, static_cast<int>(max_width));
        const int output_height = (std::min)(height, static_cast<int>(max_height));
        scaler_ = sws_getCachedContext(scaler_, width, height,
                                       format == ratcast::PixelFormat::I420 ? AV_PIX_FMT_YUV420P : AV_PIX_FMT_NV12,
                                       output_width, output_height, AV_PIX_FMT_RGBA, SWS_BILINEAR,
                                       nullptr, nullptr, nullptr);
        if (!scaler_) return;
        const auto colors = frame->color_space();
        const int* matrix = sws_getCoefficients(colors.matrix == ratcast::ColorMatrix::BT709
                                                    ? SWS_CS_ITU709 : SWS_CS_ITU601);
        sws_setColorspaceDetails(scaler_, matrix, colors.range == ratcast::ColorRange::Full,
                                 matrix, 1, 0, 1 << 16, 1 << 16);
        const DWORD lock = WaitForSingleObject(mutex_.value, 0);
        if (lock != WAIT_OBJECT_0 && lock != WAIT_ABANDONED) return;
        const uint8_t* source[4]{};
        int strides[4]{};
        for (size_t i = 0; i < ratcast::plane_count(format); ++i) {
            source[i] = frame->plane(i).data;
            strides[i] = static_cast<int>(frame->plane(i).stride);
        }
        uint8_t* destination[4]{bytes_ + header_bytes};
        int destination_strides[4]{output_width * 4};
        if (sws_scale(scaler_, source, strides, 0, height, destination, destination_strides) > 0) {
            auto* header = reinterpret_cast<uint32_t*>(bytes_);
            header[0] = ++sequence_;
            header[1] = output_width;
            header[2] = output_height;
            reinterpret_cast<int64_t*>(bytes_ + 16)[0] =
                std::chrono::duration_cast<std::chrono::milliseconds>(frame->capture_time().time_since_epoch()).count();
        }
        ReleaseMutex(mutex_.value);
    }

private:
    Handle mapping_;
    Handle mutex_;
    uint8_t* bytes_ = nullptr;
    uint32_t sequence_ = 0;
    SwsContext* scaler_ = nullptr;
    ratcast::BufferPool pool_;
};

}  // namespace spectate
