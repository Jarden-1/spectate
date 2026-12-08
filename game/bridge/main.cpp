#include <windows.h>

#include <shellapi.h>
#include <tlhelp32.h>

#include <cstddef>
#include <cstdio>
#include <cwchar>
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

struct Permissions {
    TOKEN_STATISTICS statistics{};
    TOKEN_ELEVATION elevation{};
    DWORD integrity = 0;
};

bool read_permissions(HANDLE process, Permissions& permissions) {
    Handle token;
    DWORD bytes = 0;
    alignas(TOKEN_MANDATORY_LABEL)
        std::byte label_buffer[sizeof(TOKEN_MANDATORY_LABEL) + SECURITY_MAX_SID_SIZE];
    if (!OpenProcessToken(process, TOKEN_QUERY, &token.value) || IsTokenRestricted(token.value) ||
        !GetTokenInformation(token.value, TokenStatistics, &permissions.statistics,
                             sizeof(permissions.statistics), &bytes) ||
        !GetTokenInformation(token.value, TokenElevation, &permissions.elevation,
                             sizeof(permissions.elevation), &bytes) ||
        !GetTokenInformation(token.value, TokenIntegrityLevel, label_buffer, sizeof(label_buffer),
                             &bytes)) {
        return false;
    }
    const PSID sid = reinterpret_cast<const TOKEN_MANDATORY_LABEL*>(label_buffer)->Label.Sid;
    permissions.integrity = *GetSidSubAuthority(sid, *GetSidSubAuthorityCount(sid) - 1);
    return true;
}

HANDLE open_matching_parent(DWORD pid, const Permissions& current) {
    if (!pid) return nullptr;
    const HANDLE process =
        OpenProcess(PROCESS_CREATE_PROCESS | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process) return nullptr;
    Permissions candidate;
    if (read_permissions(process, candidate) &&
        candidate.statistics.AuthenticationId.LowPart ==
            current.statistics.AuthenticationId.LowPart &&
        candidate.statistics.AuthenticationId.HighPart ==
            current.statistics.AuthenticationId.HighPart &&
        candidate.elevation.TokenIsElevated == current.elevation.TokenIsElevated &&
        candidate.integrity == current.integrity) {
        return process;
    }
    CloseHandle(process);
    return nullptr;
}

DWORD parent_pid(DWORD game_pid) {
    Handle snapshot{CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0)};
    if (snapshot.value == INVALID_HANDLE_VALUE) {
        snapshot.value = nullptr;
        return 0;
    }
    PROCESSENTRY32W entry{sizeof(PROCESSENTRY32W)};
    if (!Process32FirstW(snapshot.value, &entry)) return 0;
    do {
        if (entry.th32ProcessID == game_pid) return entry.th32ParentProcessID;
    } while (Process32NextW(snapshot.value, &entry));
    return 0;
}

HANDLE open_game_parent(HWND window, const Permissions& current) {
    DWORD game_pid = 0;
    if (!GetWindowThreadProcessId(window, &game_pid)) return nullptr;
    Handle game{OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, game_pid)};
    if (!game.value) return nullptr;
    const HANDLE parent = open_matching_parent(parent_pid(game_pid), current);
    if (!parent) return nullptr;

    // Reject a parent PID that has been recycled since the game started.
    FILETIME game_created{}, parent_created{}, exited{}, kernel{}, user{};
    if (GetProcessTimes(game.value, &game_created, &exited, &kernel, &user) &&
        GetProcessTimes(parent, &parent_created, &exited, &kernel, &user) &&
        CompareFileTime(&parent_created, &game_created) < 0) {
        return parent;
    }
    CloseHandle(parent);
    return nullptr;
}

int launch_companion() {
    int count = 0;
    wchar_t** args = CommandLineToArgvW(GetCommandLineW(), &count);
    if (!args || count != 5) {
        if (args) LocalFree(args);
        return 1;
    }
    const std::wstring application = args[2];
    const auto game_window =
        reinterpret_cast<HWND>(static_cast<UINT_PTR>(std::wcstoull(args[3], nullptr, 10)));
    std::wstring command = L"\"" + application + L"\" --profile game --game-window " + args[3] +
                           L" --game-session " + args[4];
    LocalFree(args);

    Permissions current;
    Handle parent;
    const char* parent_kind = "bridge";
    if (read_permissions(GetCurrentProcess(), current)) {
        DWORD shell_pid = 0;
        if (const HWND shell = GetShellWindow()) GetWindowThreadProcessId(shell, &shell_pid);
        parent.value = open_matching_parent(shell_pid, current);
        if (parent.value) {
            parent_kind = "desktop";
        } else if ((parent.value = open_game_parent(game_window, current))) {
            parent_kind = "game parent";
        }
    }
    STARTUPINFOEXW start{};
    SIZE_T bytes = 0;
    if (parent.value) InitializeProcThreadAttributeList(nullptr, 1, 0, &bytes);
    std::vector<std::byte> storage(bytes);
    bool attributes = false;
    bool isolated = false;
    if (parent.value && !storage.empty()) {
        start.lpAttributeList = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage.data());
        attributes =
            InitializeProcThreadAttributeList(start.lpAttributeList, 1, 0, &bytes) != FALSE;
        isolated = attributes && UpdateProcThreadAttribute(
                                     start.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_PARENT_PROCESS,
                                     &parent.value, sizeof(parent.value), nullptr, nullptr);
    }
    PROCESS_INFORMATION child{};
    if (isolated) {
        start.StartupInfo.cb = sizeof(start);
        std::wstring isolated_command = command;
        const bool started = CreateProcessW(application.c_str(), isolated_command.data(), nullptr,
                                            nullptr, FALSE, EXTENDED_STARTUPINFO_PRESENT, nullptr,
                                            nullptr, &start.StartupInfo, &child) != FALSE;
        const DWORD error = started ? ERROR_SUCCESS : GetLastError();
        if (!started) {
            std::fprintf(stderr, "Companion launch with %s failed (Win32 %lu)\n", parent_kind,
                         error);
            isolated = false;
        }
    }
    if (attributes) DeleteProcThreadAttributeList(start.lpAttributeList);
    std::fprintf(stderr, "Companion launch parent: %s\n", isolated ? parent_kind : "bridge");
    if (!isolated) {
        STARTUPINFOW fallback{sizeof(fallback)};
        if (!CreateProcessW(application.c_str(), command.data(), nullptr, nullptr, FALSE, 0,
                            nullptr, nullptr, &fallback, &child)) {
            const DWORD error = GetLastError();
            std::fprintf(stderr, "CreateProcessW failed (Win32 %lu)\n", error);
            return 1;
        }
    }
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
