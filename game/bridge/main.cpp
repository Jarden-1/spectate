#include <windows.h>

#include <array>
#include <atomic>
#include <charconv>
#include <cstdint>
#include <iostream>
#include <string>
#include <string_view>

extern "C" {
#include <libswscale/swscale.h>
}

#include "ratcast/client/rats_url.h"
#include "ratcast/client/screen_share.h"
#include "windows/graphics_capture.h"

namespace {

constexpr DWORD max_width = 2560;
constexpr DWORD max_height = 1440;
constexpr DWORD header_bytes = 16;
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
        const DWORD lock = WaitForSingleObject(mutex_.value, 50);
        if (lock != WAIT_OBJECT_0 && lock != WAIT_ABANDONED) return;
        auto* header = reinterpret_cast<uint32_t*>(bytes_);
        header[0] = ++sequence_;
        header[1] = 0;
        header[2] = 0;
        ReleaseMutex(mutex_.value);
    }

    void write(const ratcast::VideoFrame& incoming) {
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

template <typename T>
bool parse_number(std::string_view text, T& number) {
    const auto result = std::from_chars(text.data(), text.data() + text.size(), number);
    return result.ec == std::errc{} && result.ptr == text.data() + text.size();
}

int fail(const char* reason) {
    std::cout << "ERROR " << reason << std::endl;
    return 1;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 6) return fail("invalid arguments");
    const std::string_view mode = argv[1];
    if (mode != "host" && mode != "viewer") return fail("invalid mode");
    const auto link = ratcast::parse_rats_link(argv[2]);
    if (!link || !std::holds_alternative<ratcast::RoomSecret>(link->url) || link->via.size() != 1)
        return fail("invalid room");
    DWORD pid = 0;
    uintptr_t window_value = 0;
    if (!parse_number(argv[3], pid) || !parse_number(argv[4], window_value))
        return fail("invalid process or window");
    Handle parent{OpenProcess(SYNCHRONIZE, FALSE, pid)};
    if (!parent.value) return fail("game process unavailable");
    const auto window = reinterpret_cast<HWND>(window_value);
    if (mode == "host") {
        DWORD owner = 0;
        if (!GetWindowThreadProcessId(window, &owner) || owner != pid)
            return fail("game window unavailable");
    }
    const std::string key = argv[5];
    if (key.size() != 32 || key.find_first_not_of("0123456789abcdef") != std::string::npos)
        return fail("invalid frame channel");
    std::unique_ptr<Frames> frames;
    ratcast::CallConfig config;
    config.dial = link->url;
    config.servers = link->via;
    config.dht = false;
    config.mesh = true;
    config.built_in_servers.clear();
    if (mode == "viewer") {
        frames = std::make_unique<Frames>(key);
        if (!frames->ready()) return fail("frame channel unavailable");
        config.playback.pictures = [&](const ratcast::VideoFrame& frame) { frames->write(frame); };
        config.playback.together = false;
    }
    std::atomic<bool> ended = false;
    auto call = ratcast::Call::start(std::move(config), {
        .ended = [&](const auto&, const auto& stream) {
            if (frames && stream.id == ratcast::kScreenStream) frames->clear();
        },
        .source_ended = [&](auto stream, auto) {
            if (stream == ratcast::kScreenStream) ended = true;
        },
    });
    if (!call) return fail("room connection failed");
    if (mode == "host") {
        auto capture = ratcast::wgc::capture_window(window, {.monitors = false, .gpu = true});
        if (!capture) return fail("window capture failed");
        if (!ratcast::publish_screen_share(**call, {.pictures = std::move(*capture)},
                                           {.window = true, .sound = false, .max_lines = 1080}))
            return fail("video publishing failed");
    }
    std::cout << "READY" << std::endl;
    while (!ended && WaitForSingleObject(parent.value, 250) == WAIT_TIMEOUT) {}
    return 0;
}
