#include <windows.h>
#include <shellapi.h>

#include <array>
#include <atomic>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>


#include "ratcast/client/rats_url.h"
#include "ratcast/client/screen_share.h"
#include "windows/graphics_capture.h"
#include "shared_frames.h"

namespace {

using spectate::Frames;
using spectate::Handle;

int launch_companion() {
    int count = 0;
    wchar_t** args = CommandLineToArgvW(GetCommandLineW(), &count);
    if (!args || count != 5) {
        if (args) LocalFree(args);
        return 1;
    }
    const std::wstring application = args[2];
    std::wstring command = L"\"" + application + L"\" --profile game --game-window " +
        args[3] + L" --game-session " + args[4];
    LocalFree(args);

    DWORD shell_pid = 0;
    if (const HWND shell = GetShellWindow()) GetWindowThreadProcessId(shell, &shell_pid);
    Handle shell{shell_pid ? OpenProcess(PROCESS_CREATE_PROCESS, FALSE, shell_pid) : nullptr};
    STARTUPINFOEXW start{};
    SIZE_T bytes = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &bytes);
    std::vector<std::byte> storage(bytes);
    bool attributes = false;
    bool isolated = false;
    if (shell.value && !storage.empty()) {
        start.lpAttributeList = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage.data());
        attributes = InitializeProcThreadAttributeList(start.lpAttributeList, 1, 0, &bytes) != FALSE;
        isolated = attributes && UpdateProcThreadAttribute(start.lpAttributeList, 0,
            PROC_THREAD_ATTRIBUTE_PARENT_PROCESS, &shell.value, sizeof(shell.value), nullptr, nullptr);
    }
    start.StartupInfo.cb = isolated ? sizeof(start) : sizeof(STARTUPINFOW);
    PROCESS_INFORMATION child{};
    const bool started = CreateProcessW(application.c_str(), command.data(), nullptr, nullptr, FALSE,
        isolated ? EXTENDED_STARTUPINFO_PRESENT : 0, nullptr, nullptr, &start.StartupInfo, &child) != FALSE;
    if (attributes) DeleteProcThreadAttributeList(start.lpAttributeList);
    if (!started) return 1;
    Handle process{child.hProcess};
    CloseHandle(child.hThread);
    WaitForSingleObject(process.value, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(process.value, &code);
    return static_cast<int>(code);
}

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
    if (argc > 1 && std::string_view(argv[1]) == "--launch-companion") return launch_companion();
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
