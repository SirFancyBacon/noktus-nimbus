// The player's guard (combat/guard.hpp): how long it has been up, through the tick a guarded hit breaks it off; a hit's timing by the
// rules' perfect guard; and what a hit's stamina cost leaves the gauge, a guarded hit costing more than it holds breaking the guard.

#include <gtest/gtest.h>

#include "combat/guard.hpp"

namespace {

using namespace dc::combat;

TEST(CombatGuard, TheClockCountsTheGuardUp) {
    GuardClock clock;
    EXPECT_EQ(clock.Ticks(), 0);
    clock.Step(false);
    EXPECT_EQ(clock.Ticks(), 0) << "no guard";
    clock.Step(true);
    clock.Step(true);
    clock.Step(true);
    EXPECT_EQ(clock.Ticks(), 3);
    clock.Step(false);
    EXPECT_EQ(clock.Ticks(), 0) << "lowered: a new guard counts from the start";
    clock.Step(true);
    EXPECT_EQ(clock.Ticks(), 1);
}

TEST(CombatGuard, AGuardedHitDoesntRestartTheCount) {
    GuardClock clock;
    for (int tick = 0; tick < 5; ++tick) {
        clock.Step(true);
    }
    clock.Carry(); // the hit breaks the guard off; the next tick raises it again
    clock.Step(true);
    EXPECT_EQ(clock.Ticks(), 6) << "one guard";
    clock.Carry();
    clock.Step(false); // not raised again at once: the count goes on through that tick
    EXPECT_EQ(clock.Ticks(), 7);
    clock.Step(false);
    EXPECT_EQ(clock.Ticks(), 0) << "carried one tick only";
    clock.Carry();
    clock.Step(true);
    EXPECT_EQ(clock.Ticks(), 1) << "nothing to carry with no guard up";
    clock.Reset();
    EXPECT_EQ(clock.Ticks(), 0);
}

TEST(CombatGuard, TimingByThePerfectGuard) {
    EXPECT_EQ(TimingOf(false, 3, 0.25f), GuardTiming::None);
    EXPECT_EQ(TimingOf(true, 3, 0.0f), GuardTiming::Held) << "no perfect guard in the rules";
    EXPECT_EQ(TimingOf(true, 15, 0.25f), GuardTiming::Perfect) << "15 ticks is a quarter second";
    EXPECT_EQ(TimingOf(true, 16, 0.25f), GuardTiming::Held);
    EXPECT_EQ(TimingOf(true, 0, 0.25f), GuardTiming::Held) << "a guard not up (a kind 3 hit just after it's lowered)";
}

TEST(CombatGuard, AHitsCostAndAGuardBreak) {
    GaugeSpent spent = SpendOnHit(60.0f, 25.0f, true);
    EXPECT_FLOAT_EQ(spent.gauge, 35.0f);
    EXPECT_FALSE(spent.broken);
    EXPECT_FALSE(spent.emptied);
    spent = SpendOnHit(60.0f, 60.0f, true);
    EXPECT_FLOAT_EQ(spent.gauge, 0.0f) << "all it holds: emptied, the guard holding";
    EXPECT_FALSE(spent.broken);
    EXPECT_TRUE(spent.emptied);
    spent = SpendOnHit(60.0f, 61.0f, true);
    EXPECT_TRUE(spent.broken) << "more than it holds";
    EXPECT_FLOAT_EQ(spent.gauge, 0.0f);
    EXPECT_TRUE(spent.emptied);
    spent = SpendOnHit(20.0f, 50.0f, false);
    EXPECT_FALSE(spent.broken) << "an open hit breaks no guard";
    EXPECT_FLOAT_EQ(spent.gauge, 0.0f);
    EXPECT_TRUE(spent.emptied);
    spent = SpendOnHit(0.0f, 0.0f, true);
    EXPECT_FALSE(spent.broken) << "no cost, no break";
    EXPECT_FALSE(spent.emptied) << "nothing taken";
    spent = SpendOnHit(40.0f, -5.0f, true);
    EXPECT_FLOAT_EQ(spent.gauge, 40.0f) << "a cost below 0 is none";
}

} // namespace
