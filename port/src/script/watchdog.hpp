#pragma once

/**
 * @file
 * The scripts' time budget without a cost while it lasts: a thread of its own sets the VM's interrupt once a deadline passes (Luau allows
 * the interrupt to be set from any thread), so a script runs with no interrupt at all, at full speed, until its time is up, and then stops
 * at its next call or loop's turn.
 */

#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>

struct lua_State;

namespace dc::script {

class Watchdog {
public:
    using Interrupt = void (*)(lua_State *state, int gc);

    Watchdog(lua_State *state, Interrupt interrupt);
    ~Watchdog();
    Watchdog(const Watchdog &) = delete;
    Watchdog &operator=(const Watchdog &) = delete;

    /** Until Disarm, the interrupt is set once deadline passes. */
    void Arm(std::chrono::steady_clock::time_point deadline);

    /** No deadline, and the interrupt unset, whoever set it. */
    void Disarm();

    /** Sets the interrupt now, from the VM's own thread as a script runs: one past its memory is stopped at its next call or loop's turn. */
    void Raise();

    /** Unsets what Raise set, unless the deadline has passed meanwhile: the script may go on (its memory was garbage, collected). */
    void Lower();

    /** Whether the deadline has passed since Arm. */
    [[nodiscard]] bool Fired();

private:
    void Watch();

    lua_State                            *state_;
    Interrupt                             interrupt_;
    std::mutex                            mutex_;
    std::condition_variable               wake_;
    std::chrono::steady_clock::time_point deadline_;
    bool                                  armed_ = false;
    bool                                  fired_ = false; // the deadline passed since Arm
    bool                                  quit_ = false;
    std::thread                           thread_; // last: it starts once the rest is set
};

} // namespace dc::script
