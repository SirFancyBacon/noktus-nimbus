// What each hit is (combat/hits.hpp): retail's moves by action, an event's own move, step and values, descriptions kept by slot, shots
// carrying their firing event's, and the documents' new fields.

#include <gtest/gtest.h>

#include <string>

#include <nlohmann/json.hpp>

#include "combat/actions.hpp"
#include "combat/hits.hpp"
#include "combat/monsters.hpp"
#include "enemies/species.hpp"

namespace {

using dc::combat::Character;
using namespace dc::combat::hits;

constexpr const char *kNoActions = R"({"schema_version": 2, "kind": "combat_actions", "characters": {}})";

class CombatHits : public ::testing::Test {
protected:
    void TearDown() override {
        Clear();
        dc::combat::LoadActionsText(kNoActions);
        dc::combat::monsters::LoadMonstersText(R"({"schema_version": 2, "kind": "combat_monsters", "monsters": {}})");
    }
};

} // namespace

// Retail's moves, by the actions its code plays them with.
TEST_F(CombatHits, RetailsMovesByAction) {
    EXPECT_EQ(RetailMove(Character::Toan, 36, false).move, Move::Combo);
    EXPECT_EQ(RetailMove(Character::Toan, 39, false).step, 4);
    EXPECT_EQ(RetailMove(Character::Toan, 40, false).move, Move::Finisher);
    EXPECT_EQ(RetailMove(Character::Toan, 40, false).step, 5);
    EXPECT_EQ(RetailMove(Character::Toan, 24, false).move, Move::Charged);
    EXPECT_EQ(RetailMove(Character::Toan, 24, false).step, 2);
    EXPECT_EQ(RetailMove(Character::Goro, 14, false).move, Move::Charged);
    EXPECT_EQ(RetailMove(Character::Ungaga, 39, false).move, Move::Finisher);
    EXPECT_EQ(RetailMove(Character::Ungaga, 39, false).step, 3);
    EXPECT_EQ(RetailMove(Character::Ungaga, 14, false).move, Move::Charged);
    EXPECT_EQ(RetailMove(Character::Xiao, 13, true).move, Move::Shot);
    EXPECT_EQ(RetailMove(Character::Ruby, 16, false).move, Move::Charged);
    EXPECT_EQ(RetailMove(Character::Toan, 41, false).move, Move::Unknown) << "an action retail's moves don't name";
    EXPECT_EQ(RetailMove(Character::Osmond, 13, false).move, Move::Unknown);
}

TEST_F(CombatHits, MovesByName) {
    EXPECT_EQ(MoveName(Move::Finisher), "finisher");
    EXPECT_EQ(MoveName(Move::Unknown), "");
    EXPECT_EQ(MoveNamed("blast"), Move::Blast);
    EXPECT_FALSE(MoveNamed(""));
    EXPECT_FALSE(MoveNamed("charge"));
}

// An event's hits: retail's move for its action, or its own; its step; its poise and stamina; its place in the track.
TEST_F(CombatHits, AnEventsHitsCarryItsMoveAndValues) {
    std::string why;
    ASSERT_TRUE(dc::combat::LoadActionsText(R"({"schema_version": 2, "kind": "combat_actions", "characters": {"toan": {"actions": [
        {"action": 39, "events": [{"type": "sound", "from": 0, "to": 1, "sound": 1},
                                  {"type": "attack", "from": 5, "to": 8, "points": ["dcol1"], "radius": 2.8, "poise": 40, "stamina": 12.5}]},
        {"action": 50, "events": [{"type": "attack", "from": 0, "to": 3, "points": ["dcol0"], "radius": 3, "move": "special", "step": 2}]},
        {"action": 40, "events": [{"type": "attack", "from": 0, "to": 3, "points": ["dcol0"], "radius": 3, "move": "charged"}]}]}}})",
                                            &why))
        << why;
    const auto &track = dc::combat::Events(Character::Toan);
    ASSERT_EQ(track.size(), 4u);

    const Hit combo = FromEvent(Character::Toan, false, track[1], "dcol1");
    EXPECT_EQ(combo.attacker, Attacker::Character);
    EXPECT_EQ(combo.who, 0);
    EXPECT_EQ(combo.move, Move::Combo);
    EXPECT_EQ(combo.step, 4);
    EXPECT_EQ(combo.action, 39);
    EXPECT_EQ(combo.event, 1);
    EXPECT_EQ(combo.point, "dcol1");
    EXPECT_EQ(combo.poise, 40.0f);
    EXPECT_EQ(combo.stamina, 12.5f);

    const Hit special = FromEvent(Character::Toan, false, track[2], "dcol0");
    EXPECT_EQ(special.move, Move::Special) << "an action retail's moves don't name, named by its event";
    EXPECT_EQ(special.step, 2);
    EXPECT_EQ(special.poise, 0.0f) << "no values: none";

    const Hit renamed = FromEvent(Character::Toan, false, track[3], "dcol0");
    EXPECT_EQ(renamed.move, Move::Charged) << "the event's own move over retail's finisher";
    EXPECT_EQ(renamed.step, 0) << "and not retail's step, which was the finisher's";
}

TEST_F(CombatHits, AnEventsMoveAndValuesAreChecked) {
    const auto refused = [](const std::string &fields) {
        return !dc::combat::LoadActionsText(R"({"schema_version": 2, "kind": "combat_actions", "characters": {"toan": {"actions": [
            {"action": 39, "events": [{"type": "attack", "from": 5, "to": 8, "points": ["dcol1"], "radius": 2.8, )" + fields + "}]}]}}}");
    };
    EXPECT_FALSE(refused(R"("move": "finisher", "step": 3, "poise": 1000, "stamina": 0)"));
    EXPECT_TRUE(refused(R"("move": "attack")")) << "a monster's move";
    EXPECT_TRUE(refused(R"("move": "blast")"));
    EXPECT_TRUE(refused(R"("step": 0)"));
    EXPECT_TRUE(refused(R"("step": 1.5)"));
    EXPECT_TRUE(refused(R"("poise": -1)"));
    EXPECT_TRUE(refused(R"("stamina": 1001)"));
    // A shot's too.
    EXPECT_TRUE(dc::combat::LoadActionsText(R"({"schema_version": 2, "kind": "combat_actions", "characters": {"xiao": {"actions": [
        {"action": 13, "events": [{"type": "shot", "shot": "pebble", "from": 5, "to": 5, "point": "dcol0", "speed": 4, "poise": 10}]}]}}})"));
    EXPECT_EQ(dc::combat::Events(Character::Xiao)[0].poise, 10.0f);
}

// Armour and invincibility windows (docs/COMBAT_FRAMEWORK.md, "Armour").
TEST_F(CombatHits, ArmourAndInvincibilityEvents) {
    std::string why;
    ASSERT_TRUE(dc::combat::LoadActionsText(R"({"schema_version": 2, "kind": "combat_actions", "characters": {"goro": {"actions": [
        {"action": 36, "events": [{"type": "armor", "from": 0, "to": 20, "armor": 50}, {"type": "invincible", "after": 2, "until": 6}]}]}}})",
                                            &why))
        << why;
    const auto &track = dc::combat::Events(Character::Goro);
    ASSERT_EQ(track.size(), 2u);
    EXPECT_EQ(track[0].type, dc::combat::Event::Type::Armor);
    EXPECT_EQ(track[0].armor, 50.0f);
    EXPECT_EQ(track[1].type, dc::combat::Event::Type::Invincible);
    EXPECT_FALSE(dc::combat::LoadActionsText(R"({"schema_version": 2, "kind": "combat_actions", "characters": {"goro": {"actions": [
        {"action": 36, "events": [{"type": "armor", "from": 0, "to": 20}]}]}}})"))
        << "armour needs its amount";
    EXPECT_FALSE(dc::combat::LoadActionsText(R"({"schema_version": 2, "kind": "combat_actions", "characters": {"goro": {"actions": [
        {"action": 36, "events": [{"type": "armor", "from": 0, "to": 20, "armor": 1001}]}]}}})"));
    EXPECT_FALSE(dc::combat::LoadActionsText(R"({"schema_version": 2, "kind": "combat_actions", "characters": {"goro": {"actions": [
        {"action": 36, "events": [{"type": "armor", "from": 0, "to": 20, "armor": 0}]}]}}})"))
        << "armour of 0 would be none";
}

// A description follows its slot until the slot holds a new record; slots out of range are ignored.
TEST_F(CombatHits, DescriptionsAreKeptBySlot) {
    Describe(5, {.attacker = Attacker::Bomb, .move = Move::Blast});
    ASSERT_NE(Find(5), nullptr);
    EXPECT_EQ(Find(5)->move, Move::Blast);
    EXPECT_EQ(Find(6)->attacker, Attacker::None);
    Reset(5);
    EXPECT_EQ(Find(5)->attacker, Attacker::None);
    Describe(-1, {.attacker = Attacker::Bomb});
    Describe(kSlots, {.attacker = Attacker::Bomb});
    EXPECT_EQ(Find(-1), nullptr);
    EXPECT_EQ(Find(kSlots), nullptr);
}

// A shot carries the firing set as it starts; one started with none carries nothing, though its slot carried a shot before.
TEST_F(CombatHits, AShotCarriesItsFiringEvent) {
    const int shooter = 0;
    BeginFiring({.attacker = Attacker::Character, .who = 3, .move = Move::Charged, .step = 1, .action = 16, .poise = 30.0f});
    Load(&shooter, 2);
    EndFiring();
    ASSERT_NE(Carried(&shooter, 2), nullptr);
    EXPECT_EQ(Carried(&shooter, 2)->move, Move::Charged);
    EXPECT_EQ(Carried(&shooter, 2)->poise, 30.0f);
    EXPECT_EQ(Carried(&shooter, 3), nullptr);
    Load(&shooter, 2);
    EXPECT_EQ(Carried(&shooter, 2), nullptr) << "the slot's next shot, fired by no event";
}

TEST_F(CombatHits, NamesForATrace) {
    EXPECT_EQ(Name({.attacker = Attacker::Character, .who = 0, .move = Move::Finisher, .step = 5, .action = 40, .point = "dcol1", .poise = 40.0f}),
              "Toan finisher 5 (action 40, dcol1), poise 40, stamina 0");
    EXPECT_EQ(Name({.attacker = Attacker::Monster, .who = 3, .move = Move::Attack, .action = 12, .point = "dcol0"}), "monster 3 attack (action 12, dcol0)");
    EXPECT_EQ(Name({.attacker = Attacker::Bomb, .move = Move::Blast}), "bomb blast");
    EXPECT_EQ(Name({}), "an undescribed hit");
}

// A monster's attack's poise and stamina, read and written back; left out, none.
TEST_F(CombatHits, AMonstersAttackCarriesPoiseAndStamina) {
    std::string why;
    ASSERT_TRUE(dc::combat::monsters::LoadMonstersText(R"({"schema_version": 2, "kind": "combat_monsters", "monsters": {"vanilla:cave_bat": {
        "attacks": [{"action": 12, "after": 2, "until": 6, "point": "dcol0", "radius": 3.5, "damage": 15, "poise": 25, "stamina": 30},
                    {"action": 13, "after": 2, "until": 6, "point": "dcol0", "radius": 3.5, "damage": 15}]}}})",
                                                    &why))
        << why;
    const auto *bat = dc::combat::monsters::Find(dc::enemies::SpeciesEntry("vanilla:cave_bat"));
    ASSERT_NE(bat, nullptr);
    ASSERT_EQ(bat->attacks->size(), 2u);
    EXPECT_EQ((*bat->attacks)[0].poise, 25.0f);
    EXPECT_EQ((*bat->attacks)[0].stamina, 30.0f);
    EXPECT_EQ((*bat->attacks)[1].poise, 0.0f);
    const nlohmann::json written = dc::combat::monsters::ToJson(*bat);
    EXPECT_EQ(written["attacks"][0]["poise"], 25);
    EXPECT_FALSE(written["attacks"][1].contains("poise")) << "none written as none";
    EXPECT_FALSE(dc::combat::monsters::LoadMonstersText(R"({"schema_version": 2, "kind": "combat_monsters", "monsters": {"vanilla:cave_bat": {
        "attacks": [{"action": 12, "after": 2, "until": 6, "point": "dcol0", "radius": 3.5, "damage": 15, "poise": -5}]}}})"));
}
