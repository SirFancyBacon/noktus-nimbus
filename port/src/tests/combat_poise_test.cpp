// Enemy poise (combat/poise.hpp): meters breaking and refilling, the regen pause and rate, what a hit makes an enemy do, the damage taken
// while downed or staggered, the reaction a break brings, and the rules document.

#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "combat/control.hpp"
#include "combat/poise.hpp"

namespace {

using namespace dc::combat;

class CombatPoise : public ::testing::Test {
protected:
    void TearDown() override {
        ForgetAllPoise();
        ClearSpeciesPoise();
        LoadRulesText(R"({"schema_version": 2, "kind": "combat_rules"})");
    }
};

const std::vector<MotionKey> kSkeleton = {
    {.name = "idle", .start = 0, .end = 40, .speed = 1.0f},
    {.name = "damage_1", .start = 40, .end = 55, .speed = 1.0f},
    {.name = "damage_2", .start = 55, .end = 115, .speed = 1.0f},
    {.name = "get_up", .start = 115, .end = 145, .speed = 1.0f},
};

} // namespace

// A meter starts full on its first hit, breaks at 0 (refilling), and a hit of no poise damage does nothing.
TEST_F(CombatPoise, AMeterBreaksAndRefills) {
    EXPECT_EQ(PoiseMeter(4), nullptr);
    EXPECT_FALSE(LandPoise(4, 30.0f, 0.0f));
    EXPECT_EQ(PoiseMeter(4), nullptr) << "no poise damage, no meter";
    EXPECT_FALSE(LandPoise(4, 30.0f, 12.0f));
    EXPECT_FLOAT_EQ(PoiseMeter(4)->poise, 18.0f);
    EXPECT_FALSE(LandPoise(4, 30.0f, 12.0f));
    EXPECT_TRUE(LandPoise(4, 30.0f, 12.0f)) << "past 0: broken";
    EXPECT_FLOAT_EQ(PoiseMeter(4)->poise, 30.0f) << "and full again";
    ForgetPoise(4);
    EXPECT_EQ(PoiseMeter(4), nullptr);
    EXPECT_FALSE(LandPoise(16, 30.0f, 50.0f)) << "no such place";
}

// After a hit the meter waits its size times the pause, then comes back at the rate, never past full.
TEST_F(CombatPoise, AMeterWaitsThenRegains) {
    Rules rules;
    rules.regen_pause = 1.0f / 30.0f; // 30 poise: 1 s, 60 ticks
    rules.regen_rate = 60.0f;         // 1 a tick
    LandPoise(2, 30.0f, 10.0f);
    for (int tick = 0; tick < 60; tick++) {
        StepPoise(2, rules);
    }
    EXPECT_FLOAT_EQ(PoiseMeter(2)->poise, 20.0f) << "still pausing";
    StepPoise(2, rules);
    EXPECT_FLOAT_EQ(PoiseMeter(2)->poise, 21.0f);
    for (int tick = 0; tick < 50; tick++) {
        StepPoise(2, rules);
    }
    EXPECT_FLOAT_EQ(PoiseMeter(2)->poise, 30.0f) << "never past full";
}

TEST_F(CombatPoise, WhatAHitMakesAnEnemyDo) {
    const Rules   rules;
    PoiseSettings every{.meter = 30.0f};
    EXPECT_EQ(Judge(every, rules, 5.0f, false), Outcome::Retail);
    EXPECT_EQ(Judge(every, rules, 5.0f, true), Outcome::Break);
    PoiseSettings heavy{.meter = 55.0f, .flinch = Flinch::Heavy};
    EXPECT_EQ(Judge(heavy, rules, 14.0f, false), Outcome::Unmoved) << "under heavy_poise (15)";
    EXPECT_EQ(Judge(heavy, rules, 15.0f, false), Outcome::Retail);
    PoiseSettings never{.meter = 150.0f, .flinch = Flinch::Never, .on_break = Break::Stagger};
    EXPECT_EQ(Judge(never, rules, 99.0f, false), Outcome::Unmoved);
    EXPECT_EQ(Judge(never, rules, 99.0f, true), Outcome::Break);
    PoiseSettings unbreaking{.meter = 30.0f, .flinch = Flinch::Never, .on_break = Break::None};
    EXPECT_EQ(Judge(unbreaking, rules, 99.0f, true), Outcome::Unmoved) << "a break that does nothing: judged as its flinch says";
}

TEST_F(CombatPoise, DamageWhileDownedOrStaggered) {
    const Rules    rules;
    const Reaction down{.name = "down", .state = State::Downed};
    const Reaction stagger{.name = "stagger", .state = State::Staggered};
    EXPECT_FLOAT_EQ(HeldDamage(nullptr, nullptr, rules), 1.0f);
    EXPECT_FLOAT_EQ(HeldDamage(&down, nullptr, rules), 1.5f);
    EXPECT_FLOAT_EQ(HeldDamage(&stagger, nullptr, rules), 1.3f);
    const PoiseSettings tough{.meter = 100.0f, .damage_bonus = 1.1f};
    EXPECT_FLOAT_EQ(HeldDamage(&down, &tough, rules), 1.1f) << "the species' own";
}

// A break's down is fitted to the rules' length by the species' marks; one that can't fall staggers.
TEST_F(CombatPoise, TheReactionABreakBrings) {
    const Rules         rules; // 2 s
    const PoiseSettings marked{.meter = 30.0f, .down = DownMarks{.ground = 10, .still = 40, .upright = 12}};
    const auto          down = KnockReaction("e03a", kSkeleton, true, &marked, rules);
    ASSERT_TRUE(down);
    EXPECT_EQ(down->state, State::Downed);
    ASSERT_EQ(down->steps.size(), 3u) << "fitted by its marks";
    EXPECT_FLOAT_EQ(down->steps[1].speed, 1.0f) << "2 s leaves the roll time to spare: never slower than it plays";
    Rules quick;
    quick.down_seconds = 0.5f;
    EXPECT_FLOAT_EQ(KnockReaction("e03a", kSkeleton, true, &marked, quick)->steps[1].speed, 3.0f) << "half a second: rolled at most 3x";
    EXPECT_EQ(KnockReaction("e03a", kSkeleton, true, nullptr, rules)->steps.size(), 2u) << "no marks: played whole";
    EXPECT_EQ(KnockReaction("e03a", kSkeleton, false, &marked, rules)->state, State::Staggered);
    const std::vector<MotionKey> dasher = {{.name = "idle", .start = 0, .end = 40}, {.name = "damage", .start = 40, .end = 50}};
    EXPECT_EQ(KnockReaction("e02a", dasher, true, nullptr, rules)->state, State::Staggered) << "can't fall";
    EXPECT_FALSE(KnockReaction("e99a", std::vector<MotionKey>{{.name = "idle", .start = 0, .end = 10}}, true, nullptr, rules));
}

TEST_F(CombatPoise, TheRulesDocument) {
    std::string why;
    EXPECT_FLOAT_EQ(CurrentRules().heavy_poise, 15.0f);
    ASSERT_TRUE(LoadRulesText(R"({"schema_version": 2, "kind": "combat_rules", "heavy_poise": 20, "down_seconds": 3.5, "thrown_poise": 12})", &why)) << why;
    EXPECT_FLOAT_EQ(CurrentRules().heavy_poise, 20.0f);
    EXPECT_FLOAT_EQ(CurrentRules().down_seconds, 3.5f);
    EXPECT_FLOAT_EQ(CurrentRules().thrown_poise, 12.0f);
    EXPECT_FLOAT_EQ(CurrentRules().regen_rate, 13.0f) << "left out: its default";
    EXPECT_FLOAT_EQ(CurrentRules().perfect_guard, 0.0f) << "no perfect guard unless the rules give one";
    ASSERT_TRUE(LoadRulesText(R"({"schema_version": 2, "kind": "combat_rules", "perfect_guard": 0.25})", &why)) << why;
    EXPECT_FLOAT_EQ(CurrentRules().perfect_guard, 0.25f);
    EXPECT_FALSE(LoadRulesText(R"({"schema_version": 2, "kind": "combat_rules", "perfect_guard": 6})", &why)) << "at most 5 seconds";
    EXPECT_FALSE(LoadRulesText(R"({"schema_version": 2, "kind": "combat_rules", "down_seconds": 0})", &why)) << "out of range";
    EXPECT_FLOAT_EQ(CurrentRules().heavy_poise, 15.0f) << "a refused document leaves the defaults";
    EXPECT_FALSE(LoadRulesText(R"({"schema_version": 2, "kind": "combat_moves"})"));
}

TEST_F(CombatPoise, SpeciesPoise) {
    EXPECT_EQ(SpeciesPoise(7), nullptr);
    SetSpeciesPoise(7, PoiseSettings{.meter = 40.0f, .flinch = Flinch::Heavy});
    ASSERT_NE(SpeciesPoise(7), nullptr);
    EXPECT_EQ(SpeciesPoise(7)->flinch, Flinch::Heavy);
    SetSpeciesPoise(7, std::nullopt);
    EXPECT_EQ(SpeciesPoise(7), nullptr);
}
