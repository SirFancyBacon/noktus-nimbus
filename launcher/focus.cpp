#include "focus.hpp"

// windows.h is kept to this file: its macros (CopyFile, DrawText and the like) would rename the launcher's own words.
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <iterator>
#include <string_view>
#endif

namespace noktus::launcher {

#ifdef _WIN32

namespace {

DWORD ProcessId(SDL_Process *process) {
    return static_cast<DWORD>(SDL_GetNumberProperty(SDL_GetProcessProperties(process), SDL_PROP_PROCESS_PID_NUMBER, 0));
}

struct Search {
    DWORD id = 0;
    bool  found = false;
};

// The console host's window, which the game gets as a console program started from the launcher, a windowed one: it can belong to
// the game's process, but it isn't the game's window.
bool IsConsole(HWND window) {
    wchar_t name[32] = {};
    return GetClassNameW(window, name, static_cast<int>(std::size(name))) > 0 && std::wstring_view(name) == L"ConsoleWindowClass";
}

// A visible top-level window of the process's own, not one owned by another window, nor its console.
BOOL CALLBACK FindShown(HWND window, LPARAM param) {
    auto &search = *reinterpret_cast<Search *>(param);
    DWORD owner = 0;
    GetWindowThreadProcessId(window, &owner);
    if (owner == search.id && IsWindowVisible(window) && GetWindow(window, GW_OWNER) == nullptr && !IsConsole(window)) {
        search.found = true;
        return FALSE;
    }
    return TRUE;
}

} // namespace

void AllowForeground(SDL_Process *process) {
    if (const DWORD id = ProcessId(process); id != 0) {
        AllowSetForegroundWindow(id);
    }
}

bool ShowsWindow(SDL_Process *process) {
    Search search;
    search.id = ProcessId(process);
    if (search.id == 0) {
        return true; // nothing to look for: don't wait
    }
    EnumWindows(FindShown, reinterpret_cast<LPARAM>(&search));
    return search.found;
}

#else

void AllowForeground(SDL_Process *) {}

bool ShowsWindow(SDL_Process *) {
    return true;
}

#endif

} // namespace noktus::launcher
