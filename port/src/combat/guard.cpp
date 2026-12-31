#include "combat/guard.hpp"

#include <algorithm>
#include <cmath>

#include "combat/poise.hpp"

namespace dc::combat {

void GuardClock::Step(bool up) {
    if (up) {
        ++ticks_;
    } else if (carried_) {
        // The tick the guard was broken off: the game raises it again as the next tick's input is read.
        ++ticks_;
    } else {
        ticks_ = 0;
    }
    carried_ = false;
}

void GuardClock::Carry() {
    carried_ = ticks_ > 0;
}

void GuardClock::Reset() {
    ticks_ = 0;
    carried_ = false;
}

GuardTiming TimingOf(bool guarded, int guard_ticks, float perfect_seconds) {
    if (!guarded) {
        return GuardTiming::None;
    }
    const int window = static_cast<int>(std::lround(perfect_seconds * static_cast<float>(kTicksPerSecond)));
    return guard_ticks > 0 && guard_ticks <= window ? GuardTiming::Perfect : GuardTiming::Held;
}

GaugeSpent SpendOnHit(float gauge, float cost, bool guarded) {
    cost = std::max(cost, 0.0f);
    if (guarded && cost > gauge) {
        return {.gauge = 0.0f, .broken = true, .emptied = true};
    }
    const float left = std::max(gauge - cost, 0.0f);
    return {.gauge = left, .broken = false, .emptied = cost > 0.0f && left <= 0.0f};
}

} // namespace dc::combat
