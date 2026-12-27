#include "lua.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <thread>
#include <vector>

#include "script/vm.hpp"
#include "script/watchdog.hpp"

// The scripts' time budget (script/watchdog.hpp): its thread sets the VM's interrupt once an armed deadline passes, close to it on every
// system (on Windows through a high-resolution timer, not the system's ~16 ms step), and never for a deadline disarmed or replaced.
namespace dc::test {
namespace {

using Clock = std::chrono::steady_clock;

void Interrupt(lua_State *, int) {}

// Waits for the watchdog to fire, up to a second; returns how long after the deadline it did.
std::chrono::microseconds LatenessOf(script::Watchdog &watchdog, Clock::time_point deadline) {
    while (!watchdog.Fired() && Clock::now() < deadline + std::chrono::seconds(1)) {
        std::this_thread::yield();
    }
    return std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - deadline);
}

} // namespace

TEST(ScriptWatchdog, ItSetsTheInterruptOnceTheDeadlinePasses) {
    script::Vm       vm;
    script::Watchdog watchdog(vm.State(), Interrupt);
    const auto       deadline = Clock::now() + std::chrono::milliseconds(2);
    watchdog.Arm(deadline);
    LatenessOf(watchdog, deadline);
    ASSERT_TRUE(watchdog.Fired());
    EXPECT_GE(Clock::now(), deadline);
    EXPECT_EQ(lua_callbacks(vm.State())->interrupt, &Interrupt);
    watchdog.Disarm();
    EXPECT_EQ(lua_callbacks(vm.State())->interrupt, nullptr);
}

TEST(ScriptWatchdog, ADisarmedDeadlineNeverFires) {
    script::Vm       vm;
    script::Watchdog watchdog(vm.State(), Interrupt);
    const auto       deadline = Clock::now() + std::chrono::milliseconds(200);
    watchdog.Arm(deadline);
    watchdog.Disarm();
    if (Clock::now() >= deadline) {
        GTEST_SKIP() << "the machine stalled past the deadline before it was disarmed";
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(250));
    EXPECT_FALSE(watchdog.Fired());
    EXPECT_EQ(lua_callbacks(vm.State())->interrupt, nullptr);
}

TEST(ScriptWatchdog, ALaterDeadlineReplacesAnEarlierOne) {
    script::Vm       vm;
    script::Watchdog watchdog(vm.State(), Interrupt);
    const auto       earlier = Clock::now() + std::chrono::milliseconds(20);
    watchdog.Arm(earlier);
    const auto later = Clock::now() + std::chrono::milliseconds(300);
    watchdog.Arm(later);
    if (Clock::now() >= earlier) {
        GTEST_SKIP() << "the machine stalled past the first deadline before the second was armed";
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(60));
    EXPECT_FALSE(watchdog.Fired()) << "the first deadline was replaced";
    LatenessOf(watchdog, later);
    EXPECT_TRUE(watchdog.Fired());
}

// The thread waiting on a far deadline is woken for a nearer one, not left to sleep through it.
TEST(ScriptWatchdog, AnEarlierDeadlineReplacesALaterOne) {
    script::Vm       vm;
    script::Watchdog watchdog(vm.State(), Interrupt);
    watchdog.Arm(Clock::now() + std::chrono::seconds(10));
    std::this_thread::sleep_for(std::chrono::milliseconds(5)); // the thread is waiting on the far one by now
    const auto nearer = Clock::now() + std::chrono::milliseconds(2);
    watchdog.Arm(nearer);
    EXPECT_LT(LatenessOf(watchdog, nearer), std::chrono::milliseconds(500));
    EXPECT_TRUE(watchdog.Fired());
}

// Destroying it while it waits on a far deadline doesn't wait that deadline out.
TEST(ScriptWatchdog, ItGoesAtOnceWhileArmed) {
    script::Vm vm;
    const auto start = Clock::now();
    {
        script::Watchdog watchdog(vm.State(), Interrupt);
        watchdog.Arm(Clock::now() + std::chrono::seconds(10));
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    EXPECT_LT(Clock::now() - start, std::chrono::seconds(2));
}

// The median of many stops, so a busy machine's odd late one doesn't decide it: with the system's ~16 ms timer step (Windows' ordinary
// timers) most stops come several milliseconds late, which this fails.
TEST(ScriptWatchdog, ItStopsWithinAFewMillisecondsOfTheDeadline) {
    script::Vm                             vm;
    script::Watchdog                       watchdog(vm.State(), Interrupt);
    std::vector<std::chrono::microseconds> lateness;
    for (int i = 0; i < 21; ++i) {
        const auto deadline = Clock::now() + std::chrono::milliseconds(2);
        watchdog.Arm(deadline);
        lateness.push_back(LatenessOf(watchdog, deadline));
        watchdog.Disarm();
    }
    std::ranges::nth_element(lateness, lateness.begin() + lateness.size() / 2);
    EXPECT_LT(lateness[lateness.size() / 2], std::chrono::milliseconds(4)) << "the median stop's lateness";
}

} // namespace dc::test
