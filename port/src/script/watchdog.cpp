#include "lua.h"

#include "script/watchdog.hpp"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#endif

namespace dc::script {

#ifdef _WIN32
namespace {

// CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, from Windows 10 1803's SDK: older SDKs lack the name.
constexpr DWORD kHighResolution = 0x00000002;

HANDLE MakeTimer() {
    HANDLE timer = CreateWaitableTimerExW(nullptr, nullptr, kHighResolution, TIMER_ALL_ACCESS);
    if (timer == nullptr) { // a Windows without them: an ordinary timer, its step the system's
        timer = CreateWaitableTimerExW(nullptr, nullptr, 0, TIMER_ALL_ACCESS);
    }
    return timer;
}

} // namespace
#endif

Watchdog::Watchdog(lua_State *state, Interrupt interrupt) : state_(state), interrupt_(interrupt) {
#ifdef _WIN32
    wake_event_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    timer_ = MakeTimer();
    if (wake_event_ == nullptr || timer_ == nullptr) {
        std::fputs("scripts: no handle left for the scripts' watchdog\n", stderr); // nothing a script's budget could stand on
        std::abort();
    }
#endif
    thread_ = std::thread([this] { Watch(); });
}

Watchdog::~Watchdog() {
    {
        const std::lock_guard lock(mutex_);
        quit_ = true;
    }
    Wake();
    thread_.join();
#ifdef _WIN32
    CloseHandle(timer_);
    CloseHandle(wake_event_);
#endif
}

void Watchdog::Wake() {
#ifdef _WIN32
    SetEvent(wake_event_);
#else
    wake_.notify_one();
#endif
}

void Watchdog::Arm(std::chrono::steady_clock::time_point deadline) {
    {
        const std::lock_guard lock(mutex_);
        deadline_ = deadline;
        armed_ = true;
        fired_ = false;
    }
    Wake();
}

void Watchdog::Disarm() {
    const std::lock_guard lock(mutex_);
    armed_ = false;
    lua_callbacks(state_)->interrupt = nullptr;
}

void Watchdog::Raise() {
    const std::lock_guard lock(mutex_);
    lua_callbacks(state_)->interrupt = interrupt_;
}

void Watchdog::Lower() {
    const std::lock_guard lock(mutex_);
    if (!fired_) {
        lua_callbacks(state_)->interrupt = nullptr;
    }
}

bool Watchdog::Fired() {
    const std::lock_guard lock(mutex_);
    return fired_;
}

#ifdef _WIN32
void Watchdog::Watch() {
    std::unique_lock lock(mutex_);
    while (!quit_) {
        if (!armed_) {
            lock.unlock();
            WaitForSingleObject(wake_event_, INFINITE);
            lock.lock();
            continue;
        }
        const auto deadline = deadline_;
        const auto now = std::chrono::steady_clock::now();
        if (now < deadline) {
            // The timer counts in 100 ns steps, negative for a time from now; a wake (Arm again, or quitting) looks afresh.
            const auto    left = std::chrono::duration_cast<std::chrono::nanoseconds>(deadline - now).count();
            LARGE_INTEGER due{};
            due.QuadPart = -std::max<long long>(1, (left + 99) / 100);
            lock.unlock();
            const HANDLE waits[] = {static_cast<HANDLE>(wake_event_), static_cast<HANDLE>(timer_)};
            const bool   set = SetWaitableTimer(timer_, &due, 0, nullptr, nullptr, FALSE) != 0;
            WaitForMultipleObjects(set ? 2 : 1, waits, FALSE, set ? INFINITE : 1);
            lock.lock();
            continue; // looked at again: fired below only once the deadline has passed and still stands
        }
        if (armed_ && deadline_ == deadline) {
            lua_callbacks(state_)->interrupt = interrupt_;
            armed_ = false;
            fired_ = true;
        }
    }
}
#else
void Watchdog::Watch() {
    std::unique_lock lock(mutex_);
    while (!quit_) {
        if (!armed_) {
            wake_.wait(lock);
            continue;
        }
        // Set only if this deadline still stands as it passes: not disarmed, nor armed again with another, meanwhile.
        const auto deadline = deadline_;
        if (wake_.wait_until(lock, deadline) == std::cv_status::timeout && armed_ && deadline_ == deadline) {
            lua_callbacks(state_)->interrupt = interrupt_;
            armed_ = false;
            fired_ = true;
        }
    }
}
#endif

} // namespace dc::script
