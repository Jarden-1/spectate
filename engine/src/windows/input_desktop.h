// The calling thread on whichever desktop takes input now — the user's, or
// the secure one of the lock and login screens and UAC — while this process
// may open it (SYSTEM may; a user's process only the user's). A thread that
// owns no window or hook can move between desktops: the capture's and the
// pointer's do.

#pragma once

#include <windows.h>

#include <array>
#include <cwchar>

namespace ratcast::win {

class InputDesktop {
public:
    InputDesktop() : home_(GetThreadDesktop(GetCurrentThreadId())) {}
    ~InputDesktop() {
        if (!current_) return;
        SetThreadDesktop(home_);
        CloseDesktop(current_);
    }
    InputDesktop(const InputDesktop&) = delete;
    InputDesktop& operator=(const InputDesktop&) = delete;

    /// Whether the thread's original desktop still takes input, without moving.
    bool home_takes_input() const {
        const HDESK active = OpenInputDesktop(0, FALSE, DESKTOP_READOBJECTS);
        if (!active) return false;
        std::array<wchar_t, 128> home_name{}, active_name{};
        DWORD needed = 0;
        const bool same = home_ &&
                          GetUserObjectInformationW(home_, UOI_NAME, home_name.data(),
                                                    DWORD(sizeof(home_name)), &needed) &&
                          GetUserObjectInformationW(active, UOI_NAME, active_name.data(),
                                                    DWORD(sizeof(active_name)), &needed) &&
                          std::wcscmp(home_name.data(), active_name.data()) == 0;
        CloseDesktop(active);
        return same;
    }

    /// Onto the input desktop; false where this process may not open it, or
    /// this thread may not move.
    bool follow() {
        HDESK desktop = OpenInputDesktop(0, FALSE, GENERIC_ALL);
        if (!desktop) return false;
        if (!SetThreadDesktop(desktop)) {
            CloseDesktop(desktop);
            return false;
        }
        if (current_) CloseDesktop(current_);
        current_ = desktop;
        return true;
    }

private:
    HDESK home_;
    HDESK current_ = nullptr;
};

}  // namespace ratcast::win
