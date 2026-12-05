#include <windows.h>

#include <shellapi.h>

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace {

struct Handle {
    HANDLE value = nullptr;
    ~Handle() {
        if (value) CloseHandle(value);
    }
};

int launch_companion() {
    int count = 0;
    wchar_t** args = CommandLineToArgvW(GetCommandLineW(), &count);
    if (!args || count != 5) {
        if (args) LocalFree(args);
        return 1;
    }
    const std::wstring application = args[2];
    std::wstring command = L"\"" + application + L"\" --profile game --game-window " + args[3] +
                           L" --game-session " + args[4];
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
        attributes =
            InitializeProcThreadAttributeList(start.lpAttributeList, 1, 0, &bytes) != FALSE;
        isolated = attributes && UpdateProcThreadAttribute(
                                     start.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_PARENT_PROCESS,
                                     &shell.value, sizeof(shell.value), nullptr, nullptr);
    }
    start.StartupInfo.cb = isolated ? sizeof(start) : sizeof(STARTUPINFOW);
    PROCESS_INFORMATION child{};
    const bool started = CreateProcessW(application.c_str(), command.data(), nullptr, nullptr,
                                        FALSE, isolated ? EXTENDED_STARTUPINFO_PRESENT : 0, nullptr,
                                        nullptr, &start.StartupInfo, &child) != FALSE;
    if (attributes) DeleteProcThreadAttributeList(start.lpAttributeList);
    if (!started) return 1;
    Handle process{child.hProcess};
    CloseHandle(child.hThread);
    WaitForSingleObject(process.value, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(process.value, &code);
    return static_cast<int>(code);
}

}  // namespace

int main(int argc, char** argv) {
    return argc == 5 && std::string_view(argv[1]) == "--launch-companion" ? launch_companion() : 1;
}
