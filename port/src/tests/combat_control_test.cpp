// Enemy control (combat/control.hpp): reactions from a model's key table, a hold's steps, downed monsters hit as columns, handles that a
// later monster in the place doesn't answer to, and requests taken once.

#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "combat/control.hpp"

namespace {

using namespace dc::combat;

class CombatControl : public ::testing::Test {
protected:
    void TearDown() override {
        ReleaseAll();
        ForgetMotionKeys();
    }
};

// A skeleton's table: an idle, a fall and a get-up of their own, and placeholders on the idle's frames (as many models keep them).
const std::vector<MotionKey> kSkeleton = {
    {.name = "idle", .start = 0, .end = 40, .speed = 1.0f},
    {.name = "damage_1", .start = 40, .end = 55, .speed = 1.0f},
    {.name = "damage_2", .start = 55, .end = 115, .speed = 1.0f},
    {.name = "get_up", .start = 115, .end = 145, .speed = 1.0f},
};

// A dasher's: its fall and get-up are placeholders on its idle's frames, so it can't fall.
const std::vector<MotionKey> kDasher = {
    {.name = "idle", .start = 0, .end = 40},
    {.name = "damage", .start = 40, .end = 50},
    {.name = "damage_2", .start = 0, .end = 40},
    {.name = "get_up", .start = 0, .end = 40},
};

} // namespace

TEST_F(CombatControl, ADownFromAFallAndAGetUpOfTheirOwn) {
    const auto down = DownReaction(kSkeleton, nullptr, 120);
    ASSERT_TRUE(down);
    EXPECT_EQ(down->name, "down");
    EXPECT_EQ(down->state, State::Downed);
    EXPECT_EQ(StateName(down->state), "downed");
    ASSERT_EQ(down->steps.size(), 2u);
    EXPECT_EQ(down->steps[0].motion, "damage_2");
    EXPECT_EQ(down->steps[1].motion, "get_up");
    EXPECT_FALSE(DownReaction(kDasher, nullptr, 120)) << "placeholders on the idle's frames can't fall";
}

// With its marks, the fall and get-up keep their speed and the roll on the ground fits the down's length, at most 3x.
TEST_F(CombatControl, ADownWithMarksFitsItsRollToTheLength) {
    const DownMarks marks{.ground = 10, .still = 40, .upright = 12};
    const auto      down = DownReaction(kSkeleton, &marks, 52);
    ASSERT_TRUE(down);
    ASSERT_EQ(down->steps.size(), 3u);
    EXPECT_EQ(down->steps[0].until, 10);
    EXPECT_TRUE(down->steps[1].carry_on);
    EXPECT_EQ(down->steps[1].until, 40);
    EXPECT_FLOAT_EQ(down->steps[1].speed, 1.0f) << "30 frames to roll in the 30 ticks left over: as fast as it plays";
    EXPECT_EQ(down->steps[2].until, 12);
    const auto short_down = DownReaction(kSkeleton, &marks, 25);
    EXPECT_FLOAT_EQ(short_down->steps[1].speed, 3.0f) << "never faster than 3x";
    const DownMarks wrong{.ground = 40, .still = 10, .upright = 12};
    EXPECT_EQ(DownReaction(kSkeleton, &wrong, 52)->steps.size(), 2u) << "marks that don't fit: played whole";
}

TEST_F(CombatControl, AStaggerFromAHitReaction) {
    const auto stagger = StaggerReaction("e03a", kDasher);
    ASSERT_TRUE(stagger);
    EXPECT_EQ(stagger->name, "stagger");
    EXPECT_EQ(stagger->state, State::Staggered);
    EXPECT_EQ(StateName(stagger->state), "staggered");
    ASSERT_EQ(stagger->steps.size(), 2u);
    EXPECT_EQ(stagger->steps[0].motion, "damage");
    EXPECT_EQ(stagger->steps[1].motion, "idle");
    EXPECT_EQ(stagger->steps[1].loop_ticks, 50);
    const std::vector<MotionKey> utan = {{.name = "idle", .start = 0, .end = 40},
                                         {.name = "damage_left_foot_enter", .start = 40, .end = 60},
                                         {.name = "panting_loop", .start = 60, .end = 80},
                                         {.name = "damage_left_foot_return", .start = 80, .end = 100}};
    const auto kneel = StaggerReaction("c14a", utan);
    ASSERT_TRUE(kneel);
    EXPECT_EQ(kneel->lock_on, "face");
    EXPECT_EQ(kneel->steps[1].loop_ticks, 120);
    const std::vector<MotionKey> idle_only = {{.name = "idle", .start = 0, .end = 10}};
    EXPECT_FALSE(StaggerReaction("e99a", idle_only)) << "no hit reaction, no stagger";
}

// A step played once ends at its motion's end (or its until), never on its first tick; a loop after its ticks; then the hold releases.
TEST_F(CombatControl, AHoldPlaysItsStepsAndReleases) {
    const Reaction reaction{.name = "test", .steps = {{.motion = "damage_1"}, {.motion = "idle", .loop_ticks = 3}, {.motion = "get_up", .until = 5}}};
    EXPECT_EQ(Hold(2, reaction).action, HoldAction::Play);
    EXPECT_TRUE(Held(2));
    EXPECT_EQ(HeldReaction(2)->name, "test");
    EXPECT_EQ(StepHold(2, 15.0f, true).action, HoldAction::None) << "not on the tick it started";
    const HoldTick second = StepHold(2, 15.0f, true);
    EXPECT_EQ(second.action, HoldAction::Play);
    EXPECT_EQ(second.step, 1u);
    EXPECT_EQ(StepHold(2, 0.0f, false).action, HoldAction::None);
    EXPECT_EQ(StepHold(2, 0.0f, false).action, HoldAction::None);
    const HoldTick third = StepHold(2, 0.0f, false);
    EXPECT_EQ(third.action, HoldAction::Play) << "the loop's third tick";
    EXPECT_EQ(third.step, 2u);
    EXPECT_EQ(HeldStep(2), 2u);
    EXPECT_EQ(StepHold(2, 3.0f, false).action, HoldAction::None);
    EXPECT_EQ(StepHold(2, 5.0f, false).action, HoldAction::Release) << "at its until";
    // An until past the motion's end: it ends at the end.
    Hold(2, {.name = "late", .steps = {{.motion = "damage_1", .until = 500}}});
    EXPECT_EQ(StepHold(2, 10.0f, false).action, HoldAction::None);
    EXPECT_EQ(StepHold(2, 14.0f, true).action, HoldAction::Release);
    EXPECT_FALSE(Held(2));
    EXPECT_EQ(Hold(2, Reaction{.name = "none"}).action, HoldAction::Release) << "a reaction with no steps";
    EXPECT_EQ(Hold(16, reaction).action, HoldAction::Release) << "no such place";
}

TEST_F(CombatControl, ALyingMonsterIsHitAsAColumn) {
    const float sphere[3] = {0.0f, 1.0f, 0.0f};
    const float level[3] = {2.0f, 10.0f, 0.0f}; // a swing at its standing height, above it
    EXPECT_TRUE(ReachesDowned(level, 1.5f, sphere, 1.0f, 0.0f, 12.0f));
    EXPECT_FALSE(ReachesDowned(level, 1.5f, sphere, 1.0f, 0.0f, 5.0f)) << "above the height it stood";
    const float far[3] = {5.0f, 10.0f, 0.0f};
    EXPECT_FALSE(ReachesDowned(far, 1.5f, sphere, 1.0f, 0.0f, 12.0f)) << "too far across the ground";
}

// A handle names its monster until it's gone; a later monster in the place has another; a request is taken once and dropped with it.
TEST_F(CombatControl, HandlesAndRequests) {
    EXPECT_EQ(EnemyAt(3), nullptr);
    MonsterStarted(3, 12, "e03a");
    const Enemy *first = EnemyAt(3);
    ASSERT_NE(first, nullptr);
    const int handle = first->handle;
    EXPECT_EQ(handle % kMonsterSlots, 3);
    EXPECT_EQ(EnemyOf(handle)->species, 12);
    EXPECT_EQ(Enemies().size(), 1u);

    EXPECT_TRUE(Ask(3, {.kind = Request::Kind::Hold, .reaction = {.name = "down", .steps = {{.motion = "damage_2"}}}}));
    EXPECT_FALSE(Ask(4, {.kind = Request::Kind::Release})) << "no monster there";
    const auto request = TakeRequest(3);
    ASSERT_TRUE(request);
    EXPECT_EQ(request->reaction.name, "down");
    EXPECT_FALSE(TakeRequest(3)) << "taken once";
    EXPECT_FALSE(Asked(3));
    Ask(3, {.kind = Request::Kind::Hold, .reaction = {.name = "down", .steps = {{.motion = "damage_2"}}}});
    EXPECT_TRUE(Asked(3));
    Ask(3, {.kind = Request::Kind::Release});
    EXPECT_EQ(TakeRequest(3)->kind, Request::Kind::Release) << "a release replaces a hold not yet taken up";

    Hold(3, {.name = "stagger", .steps = {{.motion = "damage"}}});
    Ask(3, {.kind = Request::Kind::Release});
    MonsterGone(3);
    EXPECT_EQ(EnemyOf(handle), nullptr);
    EXPECT_FALSE(Held(3)) << "its hold dropped with it";
    EXPECT_FALSE(TakeRequest(3)) << "and its request";

    MonsterStarted(3, 12, "e03a");
    EXPECT_NE(EnemyAt(3)->handle, handle) << "a later monster in the place";
    EXPECT_EQ(EnemyOf(handle), nullptr);
    EXPECT_EQ(EnemyOf(-1), nullptr);
    ReleaseAll();
    EXPECT_TRUE(Enemies().empty());
}

TEST_F(CombatControl, MotionsByName) {
    UseMotionKeys("e03a", kSkeleton);
    EXPECT_EQ(MotionIndex("e03a", "get_up"), 3);
    EXPECT_EQ(MotionIndex("e03a", "fly"), -1);
    EXPECT_TRUE(MotionKeys("no_model_here").empty()) << "a model without a table in the data";
}
