#include "lua.h"

#include "script/watchdog.hpp"

namespace dc::script {

Watchdog::Watchdog(lua_State *state, Interrupt interrupt) : state_(state), interrupt_(interrupt), thread_([this] { Watch(); }) {}

Watchdog::~Watchdog() {
    {
        const std::lock_guard lock(mutex_);
        quit_ = true;
    }
    wake_.notify_one();
    thread_.join();
}

void Watchdog::Arm(std::chrono::steady_clock::time_point deadline) {
    {
        const std::lock_guard lock(mutex_);
        deadline_ = deadline;
        armed_ = true;
        fired_ = false;
    }
    wake_.notify_one();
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

} // namespace dc::script
