#include <gtest/gtest.h>

#include <cmath>
#include <numbers>

#include "input/movement_feel.hpp"

namespace dc::test {

using namespace dc::input;

namespace {

constexpr float kPi = std::numbers::pi_v<float>;

float Gap(float a, float b) {
    return std::abs(std::remainder(a - b, 2.0f * kPi));
}

} // namespace

TEST(MovementFeel, AHalfTurnEasesInAboutElevenTicks) {
    float facing = 0.0f;
    float last_step = 10.0f;
    int   ticks = 0;
    while (Gap(facing, kPi * 0.999f) > 1e-5f && ticks < 60) {
        const float before = facing;
        facing = TurnStep(facing, kPi * 0.999f);
        const float step = Gap(facing, before);
        EXPECT_LE(step, last_step + 1e-5f); // never quicker than the tick before: it eases out
        last_step = step;
        ++ticks;
    }
    EXPECT_GE(ticks, 9);
    EXPECT_LE(ticks, 12); // the PS2's took 12, in even steps
}

// Small turns as quick as the PS2's, or a tick more, so an attack straight after one goes where it would have.
TEST(MovementFeel, SmallTurnsAreAboutAsQuickAsThePs2s) {
    const auto ticks_to = [](float degrees) {
        const float to = degrees * kPi / 180.0f;
        float       facing = 0.0f;
        int         ticks = 0;
        while (Gap(facing, to) > 1e-6f && ticks < 60) {
            facing = TurnStep(facing, to);
            ++ticks;
        }
        return ticks;
    };
    EXPECT_LE(ticks_to(45.0f), 4); // the PS2's 3
    EXPECT_LE(ticks_to(90.0f), 6); // the PS2's 6
    EXPECT_EQ(ticks_to(5.0f), 1);
}

TEST(MovementFeel, TurnsTheShortWayRound) {
    // From just left of behind to just right of it: through behind, not round the front.
    const float from = kPi - 0.1f;
    const float to = -kPi + 0.1f;
    const float next = TurnStep(from, to);
    EXPECT_LT(Gap(next, to), Gap(from, to));
    EXPECT_GT(std::abs(next), kPi - 0.1f);
}

TEST(MovementFeel, ADiagonalRunsAsFarOutAsAStraightPush) {
    EXPECT_TRUE(StickRuns(1.0f, 0.0f));
    EXPECT_FALSE(StickRuns(0.8f, 0.0f));
    // The PS2's sum ran at 0.43 on each axis (0.61 from the centre); by distance it doesn't.
    EXPECT_FALSE(StickRuns(0.43f, 0.43f));
    EXPECT_TRUE(StickRuns(0.62f, 0.62f));
    EXPECT_FLOAT_EQ(StickTilt(0.6f, 0.8f), 1.0f);
    EXPECT_FLOAT_EQ(StickTilt(1.0f, 1.0f), 1.0f);
}

TEST(MovementFeel, LockOnFramingEasesToTheEdgeOfWhatItLeavesAlone) {
    const float range = 15.0f * kPi / 180.0f;
    // Inside the turn it leaves alone: nothing.
    EXPECT_FLOAT_EQ(LockOnFraming(0.0f, 0.2f, range), 0.0f);
    // Outside: towards behind the player, never past the edge, closing smoothly.
    float       angle = 0.0f;
    const float want = 2.0f;
    float       last = Gap(angle, want);
    for (int tick = 0; tick < 200; ++tick) {
        angle = LockOnFraming(angle, want, range);
        const float gap = Gap(angle, want);
        EXPECT_LE(gap, last + 1e-6f);
        EXPECT_GE(gap, range - 1e-4f);
        last = gap;
    }
    EXPECT_NEAR(last, range, 1e-3f);
    // The PS2's range of up to 90 degrees is held to 20: the camera stays nearly behind the player.
    EXPECT_NE(LockOnFraming(0.0f, 1.2f, 1.5f), 0.0f);
}

} // namespace dc::test
