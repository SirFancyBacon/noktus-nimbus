// nlohmann/json before the game headers, whose one-letter macros it cannot stand.
#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "combat/hooks.hpp"
#include "dun/gameloop.hpp"
#include "dungeon/hooks.hpp"
#include "dungeonmap.hpp"
#include "dungeonparts.hpp"
#include "economy/hooks.hpp"
#include "enemies/hooks.hpp"
#include "enemies/species.hpp"
#include "fishing/framework.hpp"
#include "fishing/hooks.hpp"
#include "hooks/hooks.hpp"
#include "item/framework.hpp"
#include "item/hooks.hpp"
#include "item/host.hpp"
#include "itemdata.hpp"
#include "monstorunit.hpp"
#include "platform/datapacks.hpp"
#include "platform/mod_report.hpp"
#include "quest/documents.hpp"
#include "quest/framework.hpp"
#include "tags/tags.hpp"
#include "tests/platform_fixture.hpp"
#include "tests/stub_game.hpp"

namespace dc::test {

using namespace dc::platform;

namespace {

namespace fs = std::filesystem;

struct Counter {
    int                      value = 0;
    std::vector<std::string> seen;
};

hooks::Declaration TestDeclared() {
    return {.id = "test:hook", .kind = hooks::Kind::Value, .input = {{.name = "value", .type = "number"}}, .output = {{.name = "value", .type = "number"}}};
}

std::vector<hooks::FieldAccess<Counter>> TestFields() {
    return {
        {.field = {.name = "value", .type = "number"},
         .number = [](const Counter &counter) { return static_cast<double>(counter.value); },
         .set = [](Counter &counter, double value) { counter.value = static_cast<int>(value); }}
    };
}

std::vector<mod_report::Entry> Problems() {
    std::vector<mod_report::Entry> found;
    std::ranges::copy_if(mod_report::Entries(), std::back_inserter(found), [](const mod_report::Entry &entry) { return entry.kind == mod_report::Kind::Problem; });
    return found;
}

// A data folder with packs beside it, the items and tags loaded, and the rules read from them.
class HookRules : public ::testing::Test {
protected:
    StubGame game;
    fs::path directory = fs::canonical(fs::temp_directory_path()) / std::format("dc_hooks_{}", ProcessId());

    void SetUp() override {
        fs::remove_all(directory);
        fs::create_directories(directory / "data");
        quest::SetGame(&game);
        mod_report::Clear();
    }

    void TearDown() override {
        combat::MonsterKilledHook().Clear();
        combat::EnemyDropsHook().Clear();
        dungeon::FloorGeneratingHook().Clear();
        dungeon::FloorGeneratedHook().Clear();
        dungeon::ChestFillHook().Clear();
        dungeon::FloorLimitHook().Clear();
        dungeon::ThirstDrainHook().Clear();
        economy::GainHook().Clear();
        economy::SpendHook().Clear();
        item::ItemPickupHook().Clear();
        item::BuildUpAllowedHook().Clear();
        quest::Clear();
        quest::SetGame(nullptr);
        datapacks::Clear();
        hooks::LoadRules();
        tags::Clear();
        item::Clear();
        mod_report::Clear();
        fs::remove_all(directory);
    }

    void Write(const std::string &pack, const std::string &path, const nlohmann::json &document) const {
        const fs::path file = directory / "datapacks" / pack / "gameplay" / path;
        fs::create_directories(file.parent_path());
        std::ofstream(file) << document.dump();
    }

    void Load(const std::vector<std::string> &order) const {
        nlohmann::json list = {
            {"schema_version", 1    },
            {"load_order",     order}
        };
        fs::create_directories(directory / "datapacks");
        std::ofstream(directory / "datapacks/datapacks.json") << list.dump();
        datapacks::Load(directory / "data", {});
        item::Load();
        tags::Load();
        hooks::LoadRules();
    }

    static nlohmann::json Rule(const std::string &id, nlohmann::json body) {
        body["schema_version"] = 2;
        body["kind"] = "hook_rule";
        body["id"] = id;
        if (!body.contains("hook")) {
            body["hook"] = "vanilla:combat.monster_damage";
        }
        return body;
    }

    static float Hit(int character, int weapon, int element, float damage, int &immune) {
        return combat::RunMonsterDamage({.character = character, .weapon = weapon, .element = element, .species = 0, .hp = 100, .max_hp = 100, .damage = damage}, immune);
    }

    static float Hit(int character, int weapon, int element, float damage) {
        int immune = 0;
        return Hit(character, weapon, element, damage, immune);
    }
};

} // namespace

TEST(Hooks, HandlersRunByPriorityThenOrderAndAFailingOneIsSwitchedOff) {
    mod_report::Clear();
    hooks::Point<Counter> hook(TestDeclared(), TestFields());
    EXPECT_FALSE(hook.Active()) << "no handler: the one branch";
    EXPECT_EQ(hooks::Find("test:hook"), &hook);
    hook.Add([](Counter &c) { c.seen.push_back("low"); c.value += 1; }, 0, "a");
    hook.Add([](Counter &c) { c.seen.push_back("high"); c.value *= 10; }, 5, "b");
    hook.Add([](Counter &) { throw std::runtime_error("broken"); }, 3, "c");
    hook.Add([](Counter &c) { c.seen.push_back("low2"); c.value += 2; }, 0, "d");
    ASSERT_TRUE(hook.Active());
    Counter counter{.value = 1};
    hook.Run(counter);
    EXPECT_EQ(counter.seen, (std::vector<std::string>{"high", "low", "low2"}));
    EXPECT_EQ(counter.value, 13);
    ASSERT_EQ(Problems().size(), 1u);
    EXPECT_NE(Problems()[0].message.find("broken"), std::string::npos);
    // Switched off for the session: the next run doesn't meet it.
    Counter again{.value = 1};
    hook.Run(again);
    EXPECT_EQ(again.value, 13);
    EXPECT_EQ(Problems().size(), 1u);
    mod_report::Clear();
}

TEST(Hooks, AHandlerAddingOrRunningFromInsideARunIsSafe) {
    hooks::Point<Counter> hook(TestDeclared(), TestFields());
    bool                  added = false;
    hook.Add(
        [&](Counter &c) {
            c.value += 1;
            hook.Run(c); // reaches no handler: they're busy
            if (!added) {
                added = true;
                hook.Add([](Counter &inner) { inner.value += 100; }, 0, "late");
            }
        },
        0, "a");
    Counter counter;
    hook.Run(counter);
    EXPECT_EQ(counter.value, 1) << "the handler added mid-run waits for the next";
    hook.Run(counter);
    EXPECT_EQ(counter.value, 102);
}

TEST(Hooks, ReadingTheRulesAgainKeepsOtherHandlers) {
    hooks::Point<Counter> hook(TestDeclared(), TestFields());
    hook.Add([](Counter &c) { c.value += 1; }, 0, "code");
    hook.AddRule({.id = "a:rule", .source = "a", .hook = "test:hook", .changes = {{.field = "value", .add = 10.0}}});
    Counter counter;
    hook.Run(counter);
    EXPECT_EQ(counter.value, 11);
    hook.ClearRules();
    hook.Run(counter);
    EXPECT_EQ(counter.value, 12);
}

TEST(Hooks, TheTrackedDeclarationsAreTheDump) {
    const fs::path file = fs::canonical(fs::temp_directory_path()) / std::format("dc_hooks_dump_{}.json", ProcessId());
    ASSERT_TRUE(hooks::Dump(file));
    const fs::path tracked = fs::path(__FILE__).parent_path().parent_path().parent_path().parent_path() / "tools/datapacks/hooks.json";
    EXPECT_EQ(nlohmann::json::parse(std::ifstream(tracked)), nlohmann::json::parse(std::ifstream(file)));
    fs::remove(file);
}

TEST(Hooks, MonsterDamageIsCheckedAfterTheHandlers) {
    ASSERT_FALSE(combat::MonsterDamageHook().Active());
    std::vector<float> to;
    combat::MonsterDamageHook().Add([&to](combat::MonsterDamage &hit) { hit.damage = to.back(); }, 0, "test");
    int immune = 1;
    to.push_back(5.0f);
    EXPECT_EQ(combat::RunMonsterDamage({.damage = 0.0f}, immune), 5.0f);
    EXPECT_EQ(immune, 0) << "a hit that does damage after all loses retail's no-damage mark";
    to.push_back(-3.0f);
    EXPECT_EQ(combat::RunMonsterDamage({.damage = 7.0f}, immune), 0.0f) << "never below 0";
    EXPECT_EQ(immune, 1) << "brought to 0 from more: the no-damage mark";
    immune = 0;
    to.push_back(std::numeric_limits<float>::quiet_NaN());
    EXPECT_EQ(combat::RunMonsterDamage({.damage = 7.0f}, immune), 7.0f) << "a number that isn't one leaves retail's";
    EXPECT_EQ(immune, 0);
    // Retail marks some hits that do damage (an item's whose poison didn't take): a hit the handlers leave above 0 keeps its mark.
    immune = 1;
    to.push_back(9.0f);
    EXPECT_EQ(combat::RunMonsterDamage({.damage = 7.0f}, immune), 9.0f);
    EXPECT_EQ(immune, 1);
    to.push_back(std::numeric_limits<float>::quiet_NaN());
    EXPECT_EQ(combat::RunMonsterDamage({.damage = 7.0f}, immune), 7.0f);
    EXPECT_EQ(immune, 1);
    combat::MonsterDamageHook().Clear();
}

TEST(Hooks, PlayerDamageIsCheckedAfterTheHandlers) {
    ASSERT_FALSE(combat::PlayerDamageHook().Active());
    std::vector<int> to;
    combat::PlayerDamageHook().Add(
        [&to](combat::PlayerDamage &hit) {
            hit.damage = to.back();
            // What isn't an output stays the caller's: the hook takes a copy.
            hit.hp = 1;
            hit.species = 3;
        },
        0, "test");
    ASSERT_TRUE(combat::PlayerDamageHook().Active());
    to.push_back(-3);
    EXPECT_EQ(combat::RunPlayerDamage({.damage = 7}), 0) << "never below 0";
    to.push_back(40000);
    EXPECT_EQ(combat::RunPlayerDamage({.damage = 7}), 32767) << "at most 32,767, which AddNowLife's 16-bit amount holds";
    to.push_back(12);
    combat::PlayerDamage hit{.hp = 50, .species = 52, .damage = 7};
    EXPECT_EQ(combat::RunPlayerDamage(hit), 12);
    EXPECT_EQ(hit.hp, 50);
    EXPECT_EQ(hit.species, 52);
    EXPECT_EQ(hit.damage, 7);
    combat::PlayerDamageHook().Clear();
    EXPECT_FALSE(combat::PlayerDamageHook().Active());
}

TEST(Hooks, PlayerHitComesFromItsRecord) {
    using combat::PlayerHitSource;
    const auto from = [](int owner, int monster_no) {
        const combat::PlayerHitFrom found = combat::PlayerHitFromRecord(owner, monster_no);
        return std::pair(found.source, found.slot);
    };
    EXPECT_EQ(from(215, -1), std::pair(PlayerHitSource::Blow, 3)) << "a blow's owner is 200 + 5 * its slot";
    EXPECT_EQ(from(200, 9), std::pair(PlayerHitSource::Blow, 0));
    EXPECT_EQ(from(275, -1), std::pair(PlayerHitSource::Blow, 15));
    EXPECT_EQ(from(280, -1), std::pair(PlayerHitSource::Other, -1)) << "past the 16th slot";
    EXPECT_EQ(from(199, -1), std::pair(PlayerHitSource::Other, -1)) << "not slot 0, as the game's own division would make it";
    EXPECT_EQ(from(-1, 7), std::pair(PlayerHitSource::Shot, 7)) << "a shot's owner is -1, its shooter in monster_no";
    EXPECT_EQ(from(-1, 16), std::pair(PlayerHitSource::Other, -1));
    EXPECT_EQ(from(-1, -1), std::pair(PlayerHitSource::Other, -1)) << "a bomb or a box's trap";
    EXPECT_EQ(from(5, 2), std::pair(PlayerHitSource::Other, -1)) << "an owner no monster has";
}

TEST(Hooks, PlayerHitIsGuarded) {
    EXPECT_TRUE(combat::PlayerHitGuarded(3, 9, true));
    EXPECT_TRUE(combat::PlayerHitGuarded(3, 9, false));
    EXPECT_FALSE(combat::PlayerHitGuarded(3, 8, true)) << "kind 3 needs the full guard; raising it isn't enough";
    EXPECT_TRUE(combat::PlayerHitGuarded(2, 8, true)) << "kind 2 any phase of the guard";
    EXPECT_TRUE(combat::PlayerHitGuarded(4, 10, true));
    EXPECT_FALSE(combat::PlayerHitGuarded(2, 9, false)) << "kind 2 and 4 by the phase as it landed";
    EXPECT_FALSE(combat::PlayerHitGuarded(4, 0, false));
    EXPECT_FALSE(combat::PlayerHitGuarded(5, 9, true)) << "other kinds take no HP";
}

TEST(Hooks, TheHitTakesFromTheSettledHp) {
    EXPECT_EQ(combat::SettledHp(80, 60, 0), 80) << "a still gauge";
    EXPECT_EQ(combat::SettledHp(80, 60, -2), 60) << "a moving gauge: where it's headed, as AddNowLife moves it there first";
    EXPECT_EQ(combat::SettledHp(40, 90, 3), 90);
}

TEST_F(HookRules, ARuleMatchesTheHitAndChangesTheDamage) {
    Write("a", "tags/a.blades.json",
          {
              {"schema_version", 2                        },
              {"kind",           "tag"                    },
              {"id",             "a:blades"               },
              {"of",             "item"                   },
              {"values",         {"vanilla:weapon_dagger"}}
    });
    Write("a", "hooks/a.blades_double.json", Rule("a:blades_double", {
                                                                         {"if",       {{"weapon", "#a:blades"}, {"element", {"fire", "none"}}}},
                                                                         {"multiply", {{"damage", 2}}                                         }
    }));
    Write("a", "hooks/a.toan_plus.json", Rule("a:toan_plus", {
                                                                 {"if",       {{"character", "toan"}}},
                                                                 {"add",      {{"damage", 3}}        },
                                                                 {"priority", -1                     }
    }));
    Load({"a"});
    ASSERT_TRUE(combat::MonsterDamageHook().Active());
    // The dagger with no element: doubled, then Toan's +3 (lower priority, after).
    EXPECT_EQ(Hit(0, game::ITEM_WEAPON_DAGGER, -1, 10.0f), 23.0f);
    // Holy isn't in the list: only the +3.
    EXPECT_EQ(Hit(0, game::ITEM_WEAPON_DAGGER, 4, 10.0f), 13.0f);
    // Xiao, another weapon: nothing.
    EXPECT_EQ(Hit(1, game::ITEM_WEAPON_WOODEN_SLINGSHOT, -1, 10.0f), 10.0f);
    // An item's hit is "item".
    EXPECT_EQ(Hit(-1, -1, 0, 10.0f), 10.0f);
    EXPECT_TRUE(Problems().empty());
}

// A rule by what made the hit (combat/hits.hpp): charged attacks harder; a move no hit is named is a rule that can't be used.
TEST_F(HookRules, ARuleByMoveChangesThoseHitsAlone) {
    Write("a", "hooks/a.charged.json", Rule("a:charged", {
                                                             {"if",       {{"move", {"charged", "finisher"}}}},
                                                             {"multiply", {{"damage", 1.5}}                }
    }));
    Write("a", "hooks/a.typo.json", Rule("a:typo", {
                                                       {"if",  {{"move", "charge"}}},
                                                       {"add", {{"damage", 100}}   }
    }));
    Load({"a"});
    int        immune = 0;
    const auto hit = [&](combat::hits::Move move) {
        return combat::RunMonsterDamage({.character = 0, .weapon = -1, .element = -1, .species = 0, .hp = 100, .max_hp = 100, .move = move, .damage = 10.0f}, immune);
    };
    EXPECT_EQ(hit(combat::hits::Move::Charged), 15.0f);
    EXPECT_EQ(hit(combat::hits::Move::Finisher), 15.0f);
    EXPECT_EQ(hit(combat::hits::Move::Combo), 10.0f);
    EXPECT_EQ(hit(combat::hits::Move::Unknown), 10.0f) << "an undescribed hit is none";
    EXPECT_FALSE(Problems().empty()) << "the typo's rule is reported";
}

// Stamina (game/stamina.hpp): a rule on a move's cost, by kind, and on the refill while guarding.
TEST_F(HookRules, RulesOnStamina) {
    Write("a", "hooks/a.heavy_finish.json", Rule("a:heavy_finish", {
                                                                       {"hook", "vanilla:player.stamina_cost"},
                                                                       {"if",   {{"move", "finisher"}, {"kind", "cost"}}},
                                                                       {"multiply", {{"amount", 2}}}
    }));
    Write("a", "hooks/a.slow_guard.json", Rule("a:slow_guard", {
                                                                   {"hook", "vanilla:player.stamina_regen"},
                                                                   {"if",   {{"guard", "guarded"}}},
                                                                   {"multiply", {{"gain", 0.5}}}
    }));
    Load({"a"});
    const auto cost = [](combat::hits::Move move, bool spend, float amount) {
        return combat::RunStaminaCost({.character = 0, .action = 40, .move = move, .step = 5, .gauge = 80.0f, .cost = spend, .amount = amount});
    };
    EXPECT_EQ(cost(combat::hits::Move::Finisher, true, 25.0f), 50.0f);
    EXPECT_EQ(cost(combat::hits::Move::Finisher, false, 20.0f), 20.0f) << "what it needs: another kind";
    EXPECT_EQ(cost(combat::hits::Move::Combo, true, 25.0f), 25.0f);
    EXPECT_EQ(cost(combat::hits::Move::Finisher, true, 80.0f), 100.0f) << "at most 100";
    EXPECT_EQ(combat::RunStaminaRegen({.character = 0, .speed = 30, .gauge = 50.0f, .guarding = true, .gain = 1.0f}), 0.5f);
    EXPECT_EQ(combat::RunStaminaRegen({.character = 0, .speed = 30, .gauge = 50.0f, .gain = 1.0f}), 1.0f) << "not guarding";
    EXPECT_TRUE(Problems().empty());
}

// Armour (docs/COMBAT_FRAMEWORK.md): a rule takes an armoured character's hits without a reaction, keeping the gauge.
TEST_F(HookRules, ARuleTakesArmouredHitsWithoutAReaction) {
    Write("a", "hooks/a.hyper_armour.json", Rule("a:hyper_armour", {
                                                                       {"hook", "vanilla:combat.player_damage"},
                                                                       {"if",   {{"stance", "armored"}}},
                                                                       {"set",  {{"reaction", "none"}, {"refill", "keep"}, {"immunity", 30}}}
    }));
    Load({"a"});
    const combat::PlayerHitAnswer armoured = combat::RunPlayerHit({.character = 0, .hp = 50, .max_hp = 50, .kind = 3, .armor = 40.0f, .stamina = 30.0f, .damage = 9});
    EXPECT_EQ(armoured.damage, 9);
    EXPECT_FALSE(armoured.react);
    EXPECT_FALSE(armoured.refill);
    EXPECT_EQ(armoured.immunity, 30);
    const combat::PlayerHitAnswer open = combat::RunPlayerHit({.character = 0, .hp = 50, .max_hp = 50, .kind = 3, .stamina = 30.0f, .damage = 9});
    EXPECT_TRUE(open.react) << "no armour: retail's";
    EXPECT_TRUE(open.refill);
    EXPECT_EQ(open.immunity, 20);
    EXPECT_EQ(combat::RunPlayerHit({.character = 0, .hp = 50, .max_hp = 50, .kind = 3, .damage = 9, .immunity = 0}).immunity, 10) << "at least 10";
    EXPECT_TRUE(Problems().empty());
}

// The guard (docs/COMBAT_FRAMEWORK.md): a rule makes a guarded hit cost stamina and keep the gauge, and a perfect guard deal poise back.
TEST_F(HookRules, RulesForAGuardsCostAndAPerfectGuard) {
    Write("a", "hooks/a.guard_cost.json", Rule("a:guard_cost", {
                                                                   {"hook", "vanilla:combat.player_damage"},
                                                                   {"if",   {{"guard", "guarded"}}},
                                                                   {"set",  {{"refill", "keep"}, {"stamina_cost", 30}}}
    }));
    Write("a", "hooks/a.perfect_guard.json", Rule("a:perfect_guard", {
                                                                         {"hook", "vanilla:combat.player_damage"},
                                                                         {"if",   {{"guard_timing", "perfect"}}},
                                                                         {"set",  {{"stamina_cost", 0}, {"attacker_poise", 40}}}
    }));
    Load({"a"});
    const combat::PlayerHitAnswer held = combat::RunPlayerHit(
        {.character = 0, .hp = 50, .max_hp = 50, .kind = 2, .guarded = true, .stamina = 80.0f, .guard_ticks = 40, .timing = combat::GuardTiming::Held});
    EXPECT_FALSE(held.refill);
    EXPECT_FLOAT_EQ(held.stamina_cost, 30.0f);
    EXPECT_FLOAT_EQ(held.attacker_poise, 0.0f);
    const combat::PlayerHitAnswer perfect = combat::RunPlayerHit(
        {.character = 0, .hp = 50, .max_hp = 50, .kind = 2, .guarded = true, .stamina = 80.0f, .guard_ticks = 4, .timing = combat::GuardTiming::Perfect});
    EXPECT_FLOAT_EQ(perfect.stamina_cost, 0.0f) << "the later rule's";
    EXPECT_FLOAT_EQ(perfect.attacker_poise, 40.0f);
    const combat::PlayerHitAnswer open = combat::RunPlayerHit({.character = 0, .hp = 50, .max_hp = 50, .kind = 2, .damage = 9, .stamina_cost = 12.0f});
    EXPECT_TRUE(open.refill) << "open: retail's";
    EXPECT_FLOAT_EQ(open.stamina_cost, 12.0f) << "what the hit came with, unchanged";
    EXPECT_FLOAT_EQ(combat::RunPlayerHit({.character = 0, .hp = 50, .max_hp = 50, .kind = 2, .stamina_cost = 5000.0f}).stamina_cost, 1000.0f) << "at most 1000";
    EXPECT_TRUE(Problems().empty());
}

// A rule by a combo's step, and by a monster's attack: its action and point.
TEST_F(HookRules, ARuleByStepOrByAMonstersAttack) {
    Write("a", "hooks/a.third.json", Rule("a:third", {
                                                         {"if",  {{"move", "combo"}, {"step", 3}}},
                                                         {"add", {{"damage", 5}}                  }
    }));
    Write("a", "hooks/a.bite.json", Rule("a:bite", {
                                                       {"hook", "vanilla:combat.player_damage"},
                                                       {"if",   {{"action", 12}, {"point", "dcol0"}}},
                                                       {"set",  {{"damage", 1}}                    }
    }));
    Load({"a"});
    int        immune = 0;
    const auto swing = [&](int step) {
        return combat::RunMonsterDamage({.character = 0, .weapon = -1, .element = -1, .species = 0, .hp = 100, .max_hp = 100, .move = combat::hits::Move::Combo, .step = step, .damage = 10.0f}, immune);
    };
    EXPECT_EQ(swing(3), 15.0f);
    EXPECT_EQ(swing(2), 10.0f);
    const auto bitten = [](int action, const std::string &point) {
        return combat::RunPlayerDamage({.character = 0, .hp = 50, .max_hp = 50, .move = combat::hits::Move::Attack, .action = action, .point = point, .damage = 9});
    };
    EXPECT_EQ(bitten(12, "dcol0"), 1);
    EXPECT_EQ(bitten(12, "dcol1"), 9);
    EXPECT_EQ(bitten(13, "dcol0"), 9);
    EXPECT_TRUE(Problems().empty());
}

TEST_F(HookRules, SetThenMultiplyThenAddAndAConditionGates) {
    Write("a", "hooks/a.flat.json",
          Rule("a:flat", {
                             {"set",       {{"damage", 50}}      },
                             {"multiply",  {{"damage", 0.5}}     },
                             {"add",       {{"damage", 1}}       },
                             {"condition", {{"pack_loaded", "a"}}}
    }));
    Write("b", "hooks/b.never.json", Rule("b:never", {
                                                         {"set",       {{"damage", 999}}          },
                                                         {"condition", {{"pack_loaded", "nobody"}}}
    }));
    // A condition on the game's state is read too, checked as the hook runs (the stand-in game has no flag set).
    Write("b", "hooks/b.flagged.json", Rule("b:flagged", {
                                                             {"set",       {{"damage", 777}}   },
                                                             {"condition", {{"game_flag", 120}}}
    }));
    Load({"a", "b"});
    EXPECT_EQ(Hit(2, -1, -1, 10.0f), 26.0f);
    EXPECT_TRUE(Problems().empty());
}

TEST_F(HookRules, ARuleThatCantBeUsedIsReportedAndLeftOut) {
    Write("a", "hooks/a.no_hook.json", Rule("a:no_hook", {
                                                             {"hook", "vanilla:no.such"},
                                                             {"set",  {{"damage", 1}}  }
    }));
    Write("a", "hooks/a.bad_field.json", Rule("a:bad_field", {
                                                                 {"if",  {{"colour", "red"}}},
                                                                 {"set", {{"damage", 1}}    }
    }));
    Write("a", "hooks/a.input_only.json", Rule("a:input_only", {
                                                                   {"set", {{"hp", 1}}}
    }));
    Write("a", "hooks/a.nothing.json", Rule("a:nothing", {
                                                             {"if", {{"character", "toan"}}}
    }));
    Write("a", "hooks/a.misnamed.json", Rule("a:other_name", {
                                                                 {"set", {{"damage", 1}}}
    }));
    Write("a", "hooks/vanilla.mine.json", Rule("vanilla:mine", {
                                                                   {"set", {{"damage", 1}}}
    }));
    Write("a", "hooks/a.tag_on_text.json", Rule("a:tag_on_text", {
                                                                     {"if",  {{"character", "#a:people"}}},
                                                                     {"set", {{"damage", 1}}             }
    }));
    Load({"a"});
    EXPECT_FALSE(combat::MonsterDamageHook().Active());
    EXPECT_EQ(Problems().size(), 7u);
}

TEST_F(HookRules, RulesOfOnePriorityRunInThePacksLoadOrder) {
    // b sorts first by name, but a loads first: a's set, then b's multiply.
    Write("a", "hooks/z.set.json", Rule("z:set", {
                                                     {"set", {{"damage", 5}}}
    }));
    Write("b", "hooks/a.double.json", Rule("a:double", {
                                                           {"multiply", {{"damage", 2}}}
    }));
    Load({"a", "b"});
    EXPECT_EQ(Hit(0, -1, -1, 10.0f), 10.0f);
    Load({"b", "a"});
    EXPECT_EQ(Hit(0, -1, -1, 10.0f), 5.0f);
}

TEST_F(HookRules, MatchValuesAreCheckedAgainstTheirField) {
    Write("a", "hooks/a.capital.json", Rule("a:capital", {
                                                             {"if",  {{"character", "Toan"}}},
                                                             {"set", {{"damage", 1}}        }
    }));
    Write("a", "hooks/a.cold.json", Rule("a:cold", {
                                                       {"if",  {{"element", "cold"}}},
                                                       {"set", {{"damage", 1}}      }
    }));
    Write("a", "hooks/a.bread.json", Rule("a:bread", {
                                                         {"if",  {{"weapon", "vanilla:bread"}}},
                                                         {"set", {{"damage", 1}}              }
    }));
    Write("a", "hooks/a.ghost.json", Rule("a:ghost", {
                                                         {"if",  {{"species", "vanilla:no_such_monster"}}},
                                                         {"set", {{"damage", 1}}               }
    }));
    // A custom species no loaded pack has is another pack's: said and left out, the rule matching the rest.
    Write("a", "hooks/a.ghosts.json", Rule("a:ghosts", {
                                                           {"if",  {{"species", {"other:ghost", "vanilla:master_jacket"}}}},
                                                           {"add", {{"damage", 100}}                                }
    }));
    // One value nothing loaded has is said and left out; the rest still match.
    Write("a", "hooks/a.some.json", Rule("a:some", {
                                                       {"if",  {{"weapon", {"other:blade", "vanilla:weapon_dagger"}}}},
                                                       {"add", {{"damage", 1}}                                       }
    }));
    Load({"a"});
    EXPECT_EQ(Hit(0, game::ITEM_WEAPON_DAGGER, -1, 10.0f), 111.0f) << "the Master Jacket, entry 0, still matched";
    EXPECT_EQ(Hit(0, game::ITEM_WEAPON_DAGGER, 0, 10.0f), 111.0f);
    // Capital, cold, bread and vanilla:no_such_monster (retail has none) refused; other:blade and other:ghost said.
    EXPECT_EQ(Problems().size(), 6u);
}

TEST_F(HookRules, ALaterPacksFileOfARuleReplacesTheEarliers) {
    Write("a", "hooks/x.boost.json", Rule("x:boost", {
                                                         {"add", {{"damage", 1}}}
    }));
    Write("b", "hooks/x.boost.json", Rule("x:boost", {
                                                         {"add", {{"damage", 100}}}
    }));
    Load({"a", "b"});
    EXPECT_EQ(Hit(0, -1, -1, 10.0f), 110.0f);
    // Without the packs, no rule and retail's damage.
    Load({});
    EXPECT_FALSE(combat::MonsterDamageHook().Active());
}

TEST(Hooks, MonsterKilledGoesAheadUnlessTheLastWordCancels) {
    mod_report::Clear();
    hooks::Event<combat::MonsterKilled> &hook = combat::MonsterKilledHook();
    ASSERT_FALSE(hook.Active()) << "no handler: the one branch";

    // Its handlers hold this test's locals: taken away however the test ends.
    struct Cleared {
        ~Cleared() { combat::MonsterKilledHook().Clear(); }
    } cleared;

    std::vector<std::string> heard;
    hook.AddBefore(
        [&](combat::MonsterKilled &kill) {
            heard.push_back("first");
            kill.cancelled = true;
            kill.hp = 500;
            // Not outputs: the game keeps its own.
            kill.max_hp = 9999;
            kill.species = 7;
        },
        5, "first");
    hook.AddBefore([](combat::MonsterKilled &) { throw std::runtime_error("broken"); }, 3, "broken");
    hook.AddAfter([&](const combat::MonsterKilled &kill) { heard.push_back(std::format("after {}", kill.hp)); }, 0, "after");
    hook.AddCancelled([&](const combat::MonsterKilled &kill) { heard.push_back(std::format("cancelled {} species {}", kill.hp, kill.species)); }, 0, "cancelled");
    ASSERT_TRUE(hook.Active());

    // Cancelled: it keeps the HP it was given, no more than its real most; the cancelled handlers hear it as the game has it, the
    // after ones don't.
    combat::MonsterKilled kill{.slot = 3, .species = 0, .max_hp = 120, .overkill = 9};
    EXPECT_FALSE(combat::MonsterKillGoesAhead(kill));
    EXPECT_EQ(kill.hp, 120);
    EXPECT_EQ(heard, (std::vector<std::string>{"first", "cancelled 120 species 0"}));
    EXPECT_EQ(kill.max_hp, 120);
    EXPECT_EQ(kill.species, 0);
    ASSERT_EQ(Problems().size(), 1u) << "the broken handler is switched off and reported";
    EXPECT_NE(Problems()[0].message.find("broken"), std::string::npos);

    // A cancel that gives no HP leaves it 1.
    heard.clear();
    hook.AddBefore([](combat::MonsterKilled &kill) { kill.hp = 0; }, 4, "no hp");
    kill = {.max_hp = 120};
    EXPECT_FALSE(combat::MonsterKillGoesAhead(kill));
    EXPECT_EQ(kill.hp, 1);

    // A later handler may undo the cancel: the kill goes ahead with 0 HP, and the after handlers hear it once it's counted.
    heard.clear();
    hook.AddBefore([](combat::MonsterKilled &kill) { kill.cancelled = false; }, -1, "undo");
    kill = {.max_hp = 120};
    EXPECT_TRUE(combat::MonsterKillGoesAhead(kill));
    EXPECT_EQ(kill.hp, 0);
    combat::MonsterWasKilled(kill);
    EXPECT_EQ(heard, (std::vector<std::string>{"first", "after 0"}));
    hook.Clear();
    EXPECT_FALSE(hook.Active());
    mod_report::Clear();
}

TEST_F(HookRules, AHookOfAListTakesNoRules) {
    Write("a", "hooks/a.stock.json", Rule("a:stock", {
                                                         {"hook", "vanilla:shop.stock"  },
                                                         {"if",   {{"shop", "#a:shops"}}},
                                                         {"set",  {{"shop_no", 1}}      }
    }));
    Load({"a"});
    // Refused for what it is before its match (a tag where the field takes none) is looked at.
    ASSERT_EQ(Problems().size(), 1u);
    EXPECT_TRUE(Problems()[0].message.contains("vanilla:shop.stock takes no rules")) << Problems()[0].message;
}

TEST_F(HookRules, AnEventTakesNoRules) {
    Write("a", "hooks/a.spare.json", Rule("a:spare", {
                                                         {"hook", "vanilla:combat.monster_killed"},
                                                         {"set",  {{"hp", 1}}                    }
    }));
    // An if naming a tag is refused for the same reason, not for its field.
    Write("a", "hooks/a.spare_undead.json",
          Rule("a:spare_undead", {
                                     {"hook", "vanilla:combat.monster_killed"},
                                     {"if",   {{"species", "#a:undead"}}     },
                                     {"set",  {{"hp", 1}}                    }
    }));
    Write("a", "hooks/a.no_pickup.json", Rule("a:no_pickup", {
                                                                 {"hook", "vanilla:item.pickup"       },
                                                                 {"if",   {{"item", "vanilla:bread"}} },
                                                                 {"set",  {{"item", "vanilla:cheese"}}}
    }));
    Write("a", "hooks/a.no_use.json", Rule("a:no_use", {
                                                           {"hook", "vanilla:item.use"          },
                                                           {"if",   {{"item", "vanilla:bread"}} },
                                                           {"set",  {{"item", "vanilla:cheese"}}}
    }));
    Write("a", "hooks/a.tough.json", Rule("a:tough", {
                                                         {"hook",     "vanilla:enemy.spawn"},
                                                         {"multiply", {{"max_hp", 2}}      }
    }));
    Load({"a"});
    ASSERT_EQ(Problems().size(), 5u);
    for (const mod_report::Entry &problem : Problems()) {
        EXPECT_NE(problem.message.find("is an event, and rules adjust only value hooks"), std::string::npos) << problem.message;
    }
    EXPECT_FALSE(combat::MonsterKilledHook().Active());
    EXPECT_FALSE(item::ItemPickupHook().Active());
    EXPECT_FALSE(item::ItemUseHook().Active());
    EXPECT_FALSE(enemies::EnemySpawnHook().Active());
}

TEST_F(HookRules, AQuestCountsTheKillsItAsksFor) {
    Write("a", "tags/test.bats.json", {
                                          {"schema_version", 2                   },
                                          {"kind",           "tag"               },
                                          {"id",             "test:bats"         },
                                          {"of",             "monster"           },
                                          {"values",         {"vanilla:cave_bat"}}
    });
    Load({"a"});
    quest::RegisterDocument(nlohmann::json::parse(R"({
        "schema_version": 2, "kind": "quest", "id": "test:hunt", "stages": ["hunting", "done"],
        "counters": [
            { "count": "monsters_killed", "var": "bats", "species": "#test:bats", "while_at": ["hunting"] },
            { "count": "monsters_killed", "var": "skeletons", "species": ["vanilla:skeleton_soldier"] },
            { "count": "monsters_killed", "var": "all" }
        ]
    })"));
    const int bat = enemies::SpeciesEntry("vanilla:cave_bat");
    const int skeleton = enemies::SpeciesEntry("vanilla:skeleton_soldier");
    ASSERT_GE(bat, 0);
    ASSERT_GE(skeleton, 0);
    combat::MonsterWasKilled({.species = bat});
    combat::MonsterWasKilled({.species = bat});
    combat::MonsterWasKilled({.species = skeleton});
    combat::MonsterWasKilled({.species = -1});
    const auto var = [](const std::string &name) {
        const quest::Progress *progress = quest::FindProgress("test:hunt");
        return progress != nullptr && progress->vars.contains(name) ? progress->vars.at(name) : 0;
    };
    EXPECT_EQ(var("bats"), 2);
    EXPECT_EQ(var("skeletons"), 1);
    EXPECT_EQ(var("all"), 4);
    // while_at: none counted once the quest has moved on.
    ASSERT_TRUE(quest::ChangeStage("test:hunt", "done"));
    combat::MonsterWasKilled({.species = bat});
    EXPECT_EQ(var("bats"), 2);
    EXPECT_EQ(var("all"), 5);

    // A species the game lacks, a tag of no monsters, and a fishing field refuse the document.
    for (const char *counter : {R"({ "count": "monsters_killed", "var": "x", "species": "vanilla:fish_3" })",
                                R"({ "count": "monsters_killed", "var": "x", "species": "#test:ghosts" })",
                                R"({ "count": "monsters_killed", "var": "x", "bait": "vanilla:bread" })"}) {
        nlohmann::json document = {
            {"schema_version", 2                               },
            {"kind",           "quest"                         },
            {"id",             "test:bad"                      },
            {"stages",         {"a"}                           },
            {"counters",       {nlohmann::json::parse(counter)}}
        };
        EXPECT_THROW(quest::RegisterDocument(document), std::runtime_error) << counter;
    }
    combat::MonsterKilledHook().Clear();
    quest::Clear();
}

TEST_F(HookRules, AQuestCountsTheItemsPickedUpItAsksFor) {
    Write("a", "tags/test.food.json", {
                                          {"schema_version", 2                                  },
                                          {"kind",           "tag"                              },
                                          {"id",             "test:food"                        },
                                          {"of",             "item"                             },
                                          {"values",         {"vanilla:bread", "vanilla:cheese"}}
    });
    Load({"a"});
    quest::RegisterDocument(nlohmann::json::parse(R"({
        "schema_version": 2, "kind": "quest", "id": "test:gather", "stages": ["gathering", "done"],
        "counters": [
            { "count": "items_picked_up", "var": "food", "item": "#test:food", "while_at": ["gathering"] },
            { "count": "items_picked_up", "var": "drinks", "item": ["vanilla:stamina_drink"] },
            { "count": "items_picked_up", "var": "all" }
        ]
    })"));
    ASSERT_TRUE(item::ItemPickupHook().Active());
    item::ItemWasPickedUp({.item = game::ITEM_BREAD});
    item::ItemWasPickedUp({.source = item::PickupSource::TownBox, .item = game::ITEM_CHEESE, .count = 3});
    item::ItemWasPickedUp({.item = game::ITEM_STAMINA_DRINK});
    item::ItemWasPickedUp({.item = game::ITEM_WEAPON_DAGGER});
    const auto var = [](const std::string &name) {
        const quest::Progress *progress = quest::FindProgress("test:gather");
        return progress != nullptr && progress->vars.contains(name) ? progress->vars.at(name) : 0;
    };
    EXPECT_EQ(var("food"), 4) << "a town box's three cheeses count three";
    EXPECT_EQ(var("drinks"), 1);
    EXPECT_EQ(var("all"), 6);
    // while_at: none counted once the quest has moved on.
    ASSERT_TRUE(quest::ChangeStage("test:gather", "done"));
    item::ItemWasPickedUp({.item = game::ITEM_BREAD});
    EXPECT_EQ(var("food"), 4);
    EXPECT_EQ(var("all"), 7);

    // An item nothing loaded has, a tag of no items, a species, and an item on another counter refuse the document.
    for (const char *counter : {R"({ "count": "items_picked_up", "var": "x", "item": "vanilla:no_such_thing" })",
                                R"({ "count": "items_picked_up", "var": "x", "item": "#test:drinks" })",
                                R"({ "count": "items_picked_up", "var": "x", "species": "vanilla:cave_bat" })",
                                R"({ "count": "monsters_killed", "var": "x", "item": "vanilla:bread" })"}) {
        nlohmann::json document = {
            {"schema_version", 2                               },
            {"kind",           "quest"                         },
            {"id",             "test:bad"                      },
            {"stages",         {"a"}                           },
            {"counters",       {nlohmann::json::parse(counter)}}
        };
        EXPECT_THROW(quest::RegisterDocument(document), std::runtime_error) << counter;
    }
}

TEST_F(HookRules, AQuestCountsTheItemsUsedItAsksFor) {
    Write("a", "tags/test.food.json", {
                                          {"schema_version", 2                                  },
                                          {"kind",           "tag"                              },
                                          {"id",             "test:food"                        },
                                          {"of",             "item"                             },
                                          {"values",         {"vanilla:bread", "vanilla:cheese"}}
    });
    Load({"a"});
    quest::RegisterDocument(nlohmann::json::parse(R"({
        "schema_version": 2, "kind": "quest", "id": "test:feast", "stages": ["eating", "done"],
        "counters": [
            { "count": "items_used", "var": "food", "item": "#test:food", "while_at": ["eating"] },
            { "count": "items_used", "var": "powder", "item": ["vanilla:repair_powder"] },
            { "count": "items_used", "var": "all" }
        ]
    })"));
    ASSERT_TRUE(item::ItemUseHook().Active());
    item::ItemWasUsed({.item = game::ITEM_BREAD});
    item::ItemWasUsed({.item = game::ITEM_CHEESE, .source = item::UseSource::QuickSlot, .action = item::UseAction::Eat});
    item::ItemWasUsed({.item = game::ITEM_REPAIR_POWDER, .action = item::UseAction::Repair, .weapon = game::ITEM_WEAPON_DAGGER});
    item::ItemWasUsed({.item = game::ITEM_BOMB, .source = item::UseSource::QuickSlot, .action = item::UseAction::Throw});
    const auto var = [](const std::string &name) {
        const quest::Progress *progress = quest::FindProgress("test:feast");
        return progress != nullptr && progress->vars.contains(name) ? progress->vars.at(name) : 0;
    };
    EXPECT_EQ(var("food"), 2);
    EXPECT_EQ(var("powder"), 1);
    EXPECT_EQ(var("all"), 4);
    // while_at: none counted once the quest has moved on.
    ASSERT_TRUE(quest::ChangeStage("test:feast", "done"));
    item::ItemWasUsed({.item = game::ITEM_BREAD});
    EXPECT_EQ(var("food"), 2);
    EXPECT_EQ(var("all"), 5);

    // An item nothing loaded has, a tag of no items, and a species refuse the document.
    for (const char *counter : {R"({ "count": "items_used", "var": "x", "item": "vanilla:no_such_thing" })",
                                R"({ "count": "items_used", "var": "x", "item": "#test:drinks" })",
                                R"({ "count": "items_used", "var": "x", "species": "vanilla:cave_bat" })"}) {
        nlohmann::json document = {
            {"schema_version", 2                               },
            {"kind",           "quest"                         },
            {"id",             "test:bad"                      },
            {"stages",         {"a"}                           },
            {"counters",       {nlohmann::json::parse(counter)}}
        };
        EXPECT_THROW(quest::RegisterDocument(document), std::runtime_error) << counter;
    }
    item::ItemUseHook().Clear();
}

TEST_F(HookRules, EnemyDropsKeepTheFloorsKeyAndTheWallet) {
    Load({});
    ASSERT_FALSE(combat::EnemyDropsHook().Active());

    struct Cleared {
        ~Cleared() { combat::EnemyDropsHook().Clear(); }
    } cleared;

    combat::EnemyDrops to;
    // The handler gives a whole context: only the item and the money come back.
    combat::EnemyDropsHook().Add([&to](combat::EnemyDrops &drops) { drops = to; }, 0, "test");
    to = {.species = 5, .drop = combat::DropKind::Money, .rare_roll = 50.0f, .item = game::ITEM_ATTACH_START, .money = 70000};
    combat::EnemyDrops drops{.slot = 3, .species = 1, .drop = combat::DropKind::Rare, .rare_roll = 4.0f, .item = game::ITEM_STAMINA_DRINK};
    combat::RunEnemyDrops(drops);
    EXPECT_EQ(drops.item, game::ITEM_ATTACH_START);
    EXPECT_EQ(drops.money, 0xFFFF) << "the wallet's most";
    EXPECT_EQ(drops.drop, combat::DropKind::Rare);
    EXPECT_EQ(drops.species, 1);
    EXPECT_EQ(drops.rare_roll, 4.0f);
    // A key the monster carried always drops; money beside it may change.
    to = {.item = -1, .money = 5};
    drops = {.drop = combat::DropKind::Key, .item = game::ITEM_HOOK};
    combat::RunEnemyDrops(drops);
    EXPECT_EQ(drops.item, game::ITEM_HOOK);
    EXPECT_EQ(drops.money, 5);
    // An item no pack has leaves retail's; money below 0 is none, an item below 0 none.
    to = {.item = 30000, .money = -4};
    drops = {.drop = combat::DropKind::Money, .money = 40};
    combat::RunEnemyDrops(drops);
    EXPECT_EQ(drops.item, -1);
    EXPECT_EQ(drops.money, 0);
    to = {.item = -7, .money = 40};
    drops = {.drop = combat::DropKind::Attachment, .item = game::ITEM_ATTACH_START};
    combat::RunEnemyDrops(drops);
    EXPECT_EQ(drops.item, -1);
    EXPECT_EQ(drops.money, 40);
    EXPECT_TRUE(Problems().empty());
}

TEST_F(HookRules, ARuleSetsTheDroppedItemByItsId) {
    auto drops_rule = [](const std::string &id, nlohmann::json body) {
        body["hook"] = "vanilla:enemy.drops";
        return Rule(id, std::move(body));
    };
    Write("a", "hooks/a.bread_for_money.json", drops_rule("a:bread_for_money", {
                                                                                   {"if",  {{"drop", "money"}, {"species", "vanilla:skeleton_soldier"}}},
                                                                                   {"set", {{"item", "vanilla:bread"}}                                 }
    }));
    Write("a", "hooks/a.no_fire.json", drops_rule("a:no_fire", {
                                                                   {"if",  {{"item", "#a:fires"}}},
                                                                   {"set", {{"item", "none"}}    }
    }));
    Write("a", "hooks/a.richer.json", drops_rule("a:richer", {
                                                                 {"multiply", {{"money", 1.5}}},
                                                                 {"add",      {{"money", 0.4}}},
                                                                 {"priority", -1              }
    }));
    Write("a", "tags/a.fires.json",
          {
              {"schema_version", 2                      },
              {"kind",           "tag"                  },
              {"id",             "a:fires"              },
              {"of",             "item"                 },
              {"values",         {"vanilla:attach_fire"}}
    });
    Write("a", "hooks/a.nothing_dropped.json", drops_rule("a:nothing_dropped", {
                                                                                   {"if",  {{"item", "none"}, {"drop", "none"}}},
                                                                                   {"set", {{"money", 3}}                      }
    }));
    Write("a", "hooks/a.no_keys.json", drops_rule("a:no_keys", {
                                                                   {"if",  {{"drop", "key"}} },
                                                                   {"set", {{"item", "none"}}}
    }));
    // What a rule can't do: an item field takes an ID to set, a number field a number; the ID must suit and be loaded.
    Write("b", "hooks/b.number_item.json", drops_rule("b:number_item", {
                                                                           {"set", {{"item", 148}}}
    }));
    Write("b", "hooks/b.double_item.json", drops_rule("b:double_item", {
                                                                           {"multiply", {{"item", 2}}}
    }));
    Write("b", "hooks/b.unloaded.json", drops_rule("b:unloaded", {
                                                                     {"set", {{"item", "c:sword"}}}
    }));
    Write("b", "hooks/b.no_id.json", drops_rule("b:no_id", {
                                                               {"set", {{"item", "bread"}}}
    }));
    Write("b", "hooks/b.id_money.json", drops_rule("b:id_money", {
                                                                     {"set", {{"money", "vanilla:bread"}}}
    }));
    Write("b", "hooks/b.boss.json", drops_rule("b:boss", {
                                                             {"if",  {{"drop", "boss"}}},
                                                             {"set", {{"money", 1}}    }
    }));
    Load({"a", "b"});
    ASSERT_TRUE(combat::EnemyDropsHook().Active());
    const std::vector<mod_report::Entry> problems = Problems();
    EXPECT_EQ(problems.size(), 6u);
    const auto said = [&problems](const std::string &rule, const std::string &text) {
        return std::ranges::any_of(problems, [&](const mod_report::Entry &entry) { return (entry.source + entry.message).contains(rule) && entry.message.contains(text); });
    };
    EXPECT_TRUE(said("number_item", "item takes an ID to set, not a number"));
    EXPECT_TRUE(said("double_item", "item takes an ID to set, not a number"));
    EXPECT_TRUE(said("unloaded", "nothing loaded is c:sword"));
    EXPECT_TRUE(said("no_id", "bread is not a value item holds"));
    EXPECT_TRUE(said("id_money", "money takes a number, not vanilla:bread"));
    EXPECT_TRUE(said("boss", "is not a value drop holds"));
    const int skeleton = enemies::SpeciesEntry("vanilla:skeleton_soldier");
    ASSERT_GE(skeleton, 0);
    // A skeleton's money: bread beside it, and the money 1.5 times and rounded.
    combat::EnemyDrops drops{.species = skeleton, .drop = combat::DropKind::Money, .money = 41};
    combat::RunEnemyDrops(drops);
    EXPECT_EQ(drops.item, game::ITEM_BREAD);
    EXPECT_EQ(drops.money, 62);
    // Another species' money: only the money.
    drops = {.species = 0, .drop = combat::DropKind::Money, .money = 10};
    combat::RunEnemyDrops(drops);
    EXPECT_EQ(drops.item, -1);
    EXPECT_EQ(drops.money, 15);
    // The fire attachment, by its tag: none.
    drops = {.species = 0, .drop = combat::DropKind::Attachment, .item = game::ITEM_ATTACH_START};
    combat::RunEnemyDrops(drops);
    EXPECT_EQ(drops.item, -1);
    EXPECT_EQ(drops.money, 0);
    // Nothing dropped matches item none: 3, then 1.5 times and 0.4 more.
    drops = {.species = 0, .drop = combat::DropKind::None};
    combat::RunEnemyDrops(drops);
    EXPECT_EQ(drops.item, -1);
    EXPECT_EQ(drops.money, 5);
    // A rule can't take away a key.
    drops = {.species = 0, .drop = combat::DropKind::Key, .item = game::ITEM_HOOK};
    combat::RunEnemyDrops(drops);
    EXPECT_EQ(drops.item, game::ITEM_HOOK);
}

TEST(Hooks, WhatADeathPlacesFollowsTheGameUnlessHandlersChangeIt) {
    using combat::DropKind;
    const auto placed = [](combat::EnemyDrops game, const combat::EnemyDrops &left) {
        const combat::DropsPlaced place = combat::WhatDropsPlace(game, left);
        return std::pair{place.stack, place.money};
    };
    // No handlers (what they leave is the game's): the key and rare item stacked, money placed as rolled, even 0.
    const combat::EnemyDrops key{.drop = DropKind::Key, .item = game::ITEM_HOOK};
    const combat::EnemyDrops rare{.drop = DropKind::Rare, .item = game::ITEM_STAMINA_DRINK};
    const combat::EnemyDrops attachment{.drop = DropKind::Attachment, .item = game::ITEM_ATTACH_START};
    const combat::EnemyDrops coins{.drop = DropKind::Money, .money = 12};
    const combat::EnemyDrops no_coins{.drop = DropKind::Money, .money = 0};
    const combat::EnemyDrops nothing{.drop = DropKind::None};
    EXPECT_EQ(placed(key, key), std::pair(true, false));
    EXPECT_EQ(placed(rare, rare), std::pair(true, false));
    EXPECT_EQ(placed(attachment, attachment), std::pair(false, false));
    EXPECT_EQ(placed(coins, coins), std::pair(false, true));
    EXPECT_EQ(placed(no_coins, no_coins), std::pair(false, true));
    EXPECT_EQ(placed(nothing, nothing), std::pair(false, false));
    // A rare item swapped or taken away isn't the floor's one; a key kept is.
    EXPECT_EQ(placed(rare, {.item = game::ITEM_BREAD}), std::pair(false, false));
    EXPECT_EQ(placed(rare, {.item = -1}), std::pair(false, false));
    EXPECT_EQ(placed(key, {.item = game::ITEM_HOOK, .money = 5}), std::pair(true, true));
    // Money the handlers give is placed; money they take away isn't, though retail's rolled 0 they leave stays.
    EXPECT_EQ(placed(nothing, {.item = game::ITEM_BREAD, .money = 7}), std::pair(false, true));
    EXPECT_EQ(placed(coins, {.money = 0}), std::pair(false, false));
    EXPECT_EQ(placed(no_coins, {.money = 0}), std::pair(false, true));
}

TEST(Hooks, FloorGeneratingKeepsTheSeedInRange) {
    struct Cleared {
        ~Cleared() { dungeon::FloorGeneratingHook().Clear(); }
    } cleared;

    dungeon::FloorGenerating floor{.dungeon = 1, .floor = 3, .seed = 100};
    dungeon::FloorGenerating to;
    // The handler gives a whole context: only the seed comes back, in range.
    dungeon::FloorGeneratingHook().Add([&to](dungeon::FloorGenerating &generating) { generating = to; }, 0, "test");
    to = {.dungeon = 4, .floor = 9, .seed = -5};
    dungeon::RunFloorGenerating(floor);
    EXPECT_EQ(floor.dungeon, 1);
    EXPECT_EQ(floor.floor, 3);
    EXPECT_EQ(floor.seed, 0);
    to = {.seed = 2'000'000'000};
    dungeon::RunFloorGenerating(floor);
    EXPECT_EQ(floor.seed, 2'000'000'000) << "wider than the game's 0 to 21,474";
}

TEST(Hooks, ANoticeTakesOnlyAfterHandlers) {
    struct Cleared {
        ~Cleared() { dungeon::FloorGeneratedHook().Clear(); }
    } cleared;

    auto &hook = dungeon::FloorGeneratedHook();
    EXPECT_TRUE(hook.IsNotice());
    EXPECT_THROW(hook.AddBefore([](dungeon::FloorGenerated &) {}, 0, "before"), std::logic_error);
    EXPECT_THROW(hook.AddCancelled([](const dungeon::FloorGenerated &) {}, 0, "cancelled"), std::logic_error);
    EXPECT_FALSE(hook.Active());
    std::vector<std::string> heard;
    hook.AddAfter([&heard](const dungeon::FloorGenerated &floor) { heard.push_back(std::format("{} {} {}", floor.floor, floor.back, floor.rooms)); }, 0, "after");
    dungeon::FloorWasGenerated({.floor = 2, .rooms = 6});
    dungeon::FloorWasGenerated({.floor = 2, .back = true, .rooms = 5});
    EXPECT_EQ(heard, (std::vector<std::string>{"2 false 6", "2 true 5"}));
    EXPECT_FALSE(combat::MonsterKilledHook().IsNotice()) << "a cancellable event isn't";
}

TEST(Hooks, ACatchIsCheckedAfterTheHandlers) {
    mod_report::Clear();

    struct Cleared {
        ~Cleared() { fishing::CatchHook().Clear(); }
    } cleared;

    auto &hook = fishing::CatchHook();
    ASSERT_FALSE(hook.Active()) << "no handler: the one branch";
    EXPECT_FALSE(hook.IsNotice());
    EXPECT_FALSE(hook.TakesRules());
    const fishing::Species   species{.id = "test:fish", .kind = fishing::kCustomKindFirst};
    const fishing::FishCatch game{.species = &species, .size = 142, .points = 300, .bait = "vanilla:carrot", .rod = "vanilla:fishing_rod"};

    // Sizes and points out of range are kept in it; what isn't an output stays the game's.
    const std::vector<std::tuple<int, int, int, int>> cases{
        {0,       -5,     1,    0   },
        {100'000, 20'000, 9999, 9999},
        {157,     1234,   157,  1234}
    };
    for (const auto &[size, points, kept_size, kept_points] : cases) {
        hook.Clear();
        hook.AddBefore(
            [size, points](fishing::FishCatch &fish) {
                fish.size = size;
                fish.points = points;
                fish.bait = "vanilla:potato_cake";
                fish.kept = true;
                fish.species = nullptr;
            },
            0, "changes");
        fishing::FishCatch fish = game;
        EXPECT_TRUE(fishing::CatchGoesAhead(fish));
        EXPECT_EQ(fish.size, kept_size);
        EXPECT_EQ(fish.points, kept_points);
        EXPECT_EQ(fish.species, &species);
        EXPECT_EQ(fish.bait, "vanilla:carrot");
        EXPECT_FALSE(fish.kept);
    }

    // The game's species (or none named) are kept to the three digits the record board's row draws; a pack's, as above, to four.
    hook.Clear();
    hook.AddBefore([](fishing::FishCatch &fish) { fish.size = 5000; }, 0, "huge");
    const fishing::Species baron{.id = "vanilla:fish_17", .kind = 17};
    for (const fishing::Species *of : {&baron, static_cast<const fishing::Species *>(nullptr)}) {
        fishing::FishCatch big{.species = of, .size = 300};
        EXPECT_TRUE(fishing::CatchGoesAhead(big));
        EXPECT_EQ(big.size, 999);
    }

    // A size or points no handler changed stay the game's, whatever they are.
    hook.Clear();
    hook.AddBefore([](fishing::FishCatch &) {}, 0, "looks");
    fishing::FishCatch odd{.species = &species, .size = 0, .points = -3};
    EXPECT_TRUE(fishing::CatchGoesAhead(odd));
    EXPECT_EQ(odd.size, 0);
    EXPECT_EQ(odd.points, -3);

    // The last word wins; a handler that throws is switched off and reported.
    hook.Clear();
    std::vector<std::string> heard;
    hook.AddBefore([](fishing::FishCatch &fish) { fish.cancelled = true; }, 5, "refuses");
    hook.AddBefore([](fishing::FishCatch &) { throw std::runtime_error("broken"); }, 3, "broken");
    hook.AddCancelled([&heard](const fishing::FishCatch &fish) { heard.push_back(std::format("refused {}", fish.size)); }, 0, "cancelled");
    fishing::FishCatch fish = game;
    EXPECT_FALSE(fishing::CatchGoesAhead(fish));
    EXPECT_TRUE(fish.cancelled);
    EXPECT_EQ(heard, std::vector<std::string>{"refused 142"});
    ASSERT_EQ(Problems().size(), 1u);
    EXPECT_NE(Problems()[0].message.find("broken"), std::string::npos);
    hook.AddBefore([](fishing::FishCatch &fish) { fish.cancelled = false; }, -1, "relents");
    fish = game;
    EXPECT_TRUE(fishing::CatchGoesAhead(fish));
    EXPECT_FALSE(fish.cancelled);
    mod_report::Clear();
}

TEST(Hooks, ACatchsAfterHalfHearsEveryPublishedCatch) {
    struct Cleared {
        ~Cleared() { fishing::CatchHook().Clear(); }
    } cleared;

    std::vector<std::string> heard;
    fishing::CatchHook().AddAfter(
        [&heard](const fishing::FishCatch &fish) {
            heard.push_back(std::format("{} {} {} {} {} {}", fish.species != nullptr, fish.place != nullptr, fish.size, fish.points, fish.rod,
                                        fish.kept));
        },
        0, "after");
    // A quest test's catch, with no place, as one with everything.
    const fishing::Species species{.id = "test:fish", .kind = fishing::kCustomKindFirst};
    fishing::Publish(fishing::Catch{});
    fishing::Publish(fishing::Catch{.species = &species, .size = 157, .points = 12, .rod = "vanilla:fishing_rod", .kept = true});
    EXPECT_EQ(heard, (std::vector<std::string>{"false false 0 0  false", "true false 157 12 vanilla:fishing_rod true"}));
}

TEST(Hooks, AFishLostIsANoticeOfEachCause) {
    struct Cleared {
        ~Cleared() { fishing::LostHook().Clear(); }
    } cleared;

    auto &hook = fishing::LostHook();
    EXPECT_TRUE(hook.IsNotice());
    EXPECT_THROW(hook.AddBefore([](fishing::FishLost &) {}, 0, "before"), std::logic_error);
    EXPECT_THROW(hook.AddCancelled([](const fishing::FishLost &) {}, 0, "cancelled"), std::logic_error);
    EXPECT_FALSE(hook.Active());
    std::vector<std::string> heard;
    hook.AddAfter([&heard](const fishing::FishLost &fish) { heard.push_back(std::format("{} {} {}", static_cast<int>(fish.why), fish.bait, fish.bait_lost)); },
                  0, "after");
    for (const fishing::LossCause why : {fishing::LossCause::PressedEarly, fishing::LossCause::LetGo, fishing::LossCause::Snapped, fishing::LossCause::Refused}) {
        fishing::Publish(fishing::Lost{.bait = "vanilla:carrot", .why = why, .bait_lost = why == fishing::LossCause::Snapped});
    }
    EXPECT_EQ(heard, (std::vector<std::string>{"0 vanilla:carrot false", "1 vanilla:carrot false", "2 vanilla:carrot true", "3 vanilla:carrot false"}));
}

TEST_F(HookRules, ARulePinsAFloorsSeed) {
    auto floor_rule = [](const std::string &id, nlohmann::json body) {
        body["hook"] = "vanilla:dungeon.floor_generating";
        return Rule(id, std::move(body));
    };
    Write("a", "hooks/a.owl_three.json", floor_rule("a:owl_three", {
                                                                       {"if",        {{"dungeon", "vanilla:wise_owl_forest"}}     },
                                                                       {"condition", {{"floor_between", {{"from", 3}, {"to", 3}}}}},
                                                                       {"set",       {{"seed", 4242}}                             }
    }));
    Write("a", "hooks/a.offset.json", floor_rule("a:offset", {
                                                                 {"if",       {{"dungeon", "vanilla:wise_owl_forest"}}},
                                                                 {"add",      {{"seed", 1}}                           },
                                                                 {"priority", -1                                      }
    }));
    Write("a", "hooks/a.below.json", floor_rule("a:below", {
                                                               {"if",  {{"dungeon", "vanilla:shipwreck"}}},
                                                               {"set", {{"seed", -5}}                    }
    }));
    Write("a", "hooks/a.fraction.json", floor_rule("a:fraction", {
                                                                     {"if",  {{"dungeon", "vanilla:moon_sea"}}},
                                                                     {"set", {{"seed", 4242.6}}               }
    }));
    Write("a", "hooks/a.huge.json", floor_rule("a:huge", {
                                                             {"if",  {{"dungeon", "vanilla:gallery_of_time"}}},
                                                             {"set", {{"seed", 3e9}}                         }
    }));
    Write("b", "hooks/b.no_place.json", floor_rule("b:no_place", {
                                                                     {"if",  {{"dungeon", "vanilla:atlantis"}}},
                                                                     {"set", {{"seed", 1}}                    }
    }));
    Load({"a", "b"});
    ASSERT_TRUE(dungeon::FloorGeneratingHook().Active());
    ASSERT_EQ(Problems().size(), 1u);
    EXPECT_TRUE(Problems()[0].message.contains("is not a value dungeon holds"));
    // The forest's third floor: the pinned seed, then the lower priority's 1 more.
    game.dungeon = 1;
    game.floor = 3;
    dungeon::FloorGenerating floor{.dungeon = 1, .floor = 3, .seed = 100};
    dungeon::RunFloorGenerating(floor);
    EXPECT_EQ(floor.seed, 4243);
    floor = {.dungeon = 5, .floor = 3, .seed = 100};
    dungeon::RunFloorGenerating(floor);
    EXPECT_EQ(floor.seed, std::numeric_limits<int>::max());
    // Its fourth: the game's seed, plus 1.
    game.floor = 4;
    floor = {.dungeon = 1, .floor = 4, .seed = 100};
    dungeon::RunFloorGenerating(floor);
    EXPECT_EQ(floor.seed, 101);
    // Another dungeon: the game's.
    game.dungeon = 0;
    floor = {.dungeon = 0, .floor = 3, .seed = 100};
    dungeon::RunFloorGenerating(floor);
    EXPECT_EQ(floor.seed, 100);
    // A rule's seed comes to a whole number, never below 0.
    floor = {.dungeon = 2, .floor = 3, .seed = 100};
    dungeon::RunFloorGenerating(floor);
    EXPECT_EQ(floor.seed, 0);
    floor = {.dungeon = 4, .floor = 3, .seed = 100};
    dungeon::RunFloorGenerating(floor);
    EXPECT_EQ(floor.seed, 4243);
}

TEST_F(HookRules, ARuleSetsAFloorsLimit) {
    auto limit_rule = [](const std::string &id, nlohmann::json body) {
        body["hook"] = "vanilla:dungeon.floor_limit";
        return Rule(id, std::move(body));
    };
    Write("a", "hooks/a.dry_forest.json", limit_rule("a:dry_forest", {
                                                                          {"if",  {{"dungeon", "vanilla:wise_owl_forest"}, {"floor", {2, 3}}, {"source", "rolled"}, {"limit", "none"}}},
                                                                          {"set", {{"limit", "thirst"}}}
    }));
    Write("a", "hooks/a.free_xiao.json", limit_rule("a:free_xiao", {
                                                                        {"if",  {{"source", "fixed"}, {"limit", "xiao"}}},
                                                                        {"set", {{"limit", "none"}}}
    }));
    Write("a", "hooks/a.nobody.json", limit_rule("a:nobody", {
                                                                  {"set", {{"limit", "nobody"}}}
    }));
    Load({"a"});
    ASSERT_TRUE(dungeon::FloorLimitHook().Active());
    ASSERT_EQ(Problems().size(), 1u) << "a limit that isn't one";
    EXPECT_EQ(dungeon::RunFloorLimit({.dungeon = 1, .floor = 2, .limit = -1, .fixed = false}), 11);
    EXPECT_EQ(dungeon::RunFloorLimit({.dungeon = 1, .floor = 2, .limit = 10, .fixed = false}), 10) << "a rolled limit of its own";
    EXPECT_EQ(dungeon::RunFloorLimit({.dungeon = 0, .floor = 2, .limit = -1, .fixed = false}), -1) << "another dungeon";
    EXPECT_EQ(dungeon::RunFloorLimit({.dungeon = 1, .floor = 4, .limit = -1, .fixed = false}), -1) << "another floor";
    EXPECT_EQ(dungeon::RunFloorLimit({.dungeon = 1, .floor = 4, .limit = 1, .fixed = true}), -1);
}

TEST_F(HookRules, ARuleChangesTheThirstDrainAndItsAnswerIsKept) {
    Write("a", "hooks/a.oasis.json", Rule("a:oasis", {
                                                         {"hook",     "vanilla:player.thirst_drain"},
                                                         {"if",       {{"limit", "thirst"}}         },
                                                         {"multiply", {{"drain", 0.2}}              }
    }));
    Write("a", "hooks/a.wet_forest.json", Rule("a:wet_forest", {
                                                                   {"hook", "vanilla:player.thirst_drain"     },
                                                                   {"if",   {{"dungeon", "vanilla:wise_owl_forest"}, {"floor", 3}}},
                                                                   {"set",  {{"drain", 0}}                    }
    }));
    Write("a", "hooks/a.deep_shaft.json", Rule("a:deep_shaft", {
                                                                   {"hook",     "vanilla:player.thirst_drain"},
                                                                   {"if",       {{"dungeon", "vanilla:demon_shaft"}, {"floor", {88, 99, 100}}}},
                                                                   {"multiply", {{"drain", 2}}               }
    }));
    Load({"a"});
    ASSERT_TRUE(dungeon::ThirstDrainHook().Active());
    EXPECT_TRUE(Problems().empty());
    const dungeon::ThirstDrain thirsty{.character = 1, .dungeon = 2, .floor = 4, .limit = 11, .weapon = -1, .drain = 0.025f};
    EXPECT_FLOAT_EQ(dungeon::ThirstDrainAnswer(thirsty), 0.005f);
    EXPECT_FLOAT_EQ(dungeon::ThirstDrainAnswer({.character = 0, .dungeon = 1, .floor = 3, .limit = -1, .drain = 0.0036f}), 0.0f);
    EXPECT_FLOAT_EQ(dungeon::ThirstDrainAnswer({.character = 0, .dungeon = 1, .floor = 2, .limit = -1, .drain = 0.0036f}), 0.0036f) << "another floor";
    EXPECT_FLOAT_EQ(dungeon::ThirstDrainAnswer({.character = 0, .dungeon = 6, .floor = 88, .limit = -1, .drain = 0.0066f}), 0.0132f) << "the Demon Shaft's deep floors";
    // Kept as a value: asked again only once what it's asked with changes.
    int asked = 0;
    dungeon::ThirstDrainHook().Add([&asked](dungeon::ThirstDrain &ask) {
        asked++;
        ask.drain = -5.0f;
    }, -10, "test");
    EXPECT_FLOAT_EQ(dungeon::ThirstDrainAnswer(thirsty), 0.0f) << "never below 0";
    EXPECT_FLOAT_EQ(dungeon::ThirstDrainAnswer(thirsty), 0.0f);
    EXPECT_EQ(asked, 1);
    dungeon::ThirstDrain other = thirsty;
    other.weapon = 300;
    dungeon::ThirstDrainAnswer(other);
    EXPECT_EQ(asked, 2);
}

TEST_F(HookRules, ARuleChangesMoneyGiven) {
    Write("a", "hooks/a.rich_floors.json", Rule("a:rich_floors", {
                                                                     {"hook",     "vanilla:economy.gain"            },
                                                                     {"if",       {{"source", {"pickup", "trap_circle"}}}},
                                                                     {"multiply", {{"amount", 3}}                   }
    }));
    Write("a", "hooks/a.wages.json", Rule("a:wages", {
                                                         {"hook", "vanilla:economy.gain"   },
                                                         {"if",   {{"source", "quest"}}    },
                                                         {"add",  {{"amount", 70000}}      }
    }));
    Write("a", "hooks/a.payday.json", Rule("a:payday", {
                                                           {"hook", "vanilla:economy.gain"},
                                                           {"if",   {{"source", "debug"}} },
                                                           {"set",  {{"amount", 1}}       }
    }));
    Load({"a"});
    ASSERT_TRUE(economy::GainHook().Active());
    ASSERT_EQ(Problems().size(), 1u) << "a source the hook isn't asked for";
    EXPECT_EQ(economy::AskGain(40, economy::MoneySource::Pickup), 120);
    EXPECT_EQ(economy::AskGain(5, economy::MoneySource::TrapCircle), 15);
    EXPECT_EQ(economy::AskGain(40, economy::MoneySource::ShopSale), 40) << "another source";
    EXPECT_EQ(economy::AskGain(100, economy::MoneySource::Quest), 65535) << "the wallet's most";
    EXPECT_EQ(economy::AskGain(0, economy::MoneySource::Pickup), 0) << "nothing given, nothing asked";
    EXPECT_EQ(economy::AskGain(-30, economy::MoneySource::ShopDeal), -30) << "a deal that costs isn't a gain";
    {
        const economy::ScriptCallScope scope;
        EXPECT_EQ(economy::AskGain(100, economy::MoneySource::Quest), 100) << "a script's own economy.add";
    }
}

TEST_F(HookRules, ARuleChangesMoneyTaken) {
    Write("a", "hooks/a.kind_thieves.json", Rule("a:kind_thieves", {
                                                                       {"hook",     "vanilla:economy.spend"   },
                                                                       {"if",       {{"source", "stolen"}}    },
                                                                       {"multiply", {{"amount", 0}}           }
    }));
    Write("a", "hooks/a.dear_fees.json", Rule("a:dear_fees", {
                                                                 {"hook", "vanilla:economy.spend"      },
                                                                 {"if",   {{"source", "escape_fee"}}   },
                                                                 {"add",  {{"amount", 1000}}           }
    }));
    Write("a", "hooks/a.refund.json", Rule("a:refund", {
                                                           {"hook", "vanilla:economy.spend"},
                                                           {"if",   {{"source", "pickup"}}},
                                                           {"set",  {{"amount", 1}}       }
    }));
    Load({"a"});
    ASSERT_TRUE(economy::SpendHook().Active());
    ASSERT_EQ(Problems().size(), 1u) << "a source the hook isn't asked for";
    EXPECT_EQ(economy::AskSpend(40, economy::MoneySource::Stolen, 200), 0);
    EXPECT_EQ(economy::AskSpend(100, economy::MoneySource::EscapeFee, 200), 200) << "never more than held";
    EXPECT_EQ(economy::AskSpend(100, economy::MoneySource::EscapeFee, 5000), 1100);
    EXPECT_EQ(economy::AskSpend(30, economy::MoneySource::ShopBuy, 200), 30) << "another source";
    EXPECT_EQ(economy::AskSpend(0, economy::MoneySource::Stolen, 200), 0) << "nothing taken, nothing asked";
    {
        const economy::ScriptCallScope scope;
        EXPECT_EQ(economy::AskSpend(100, economy::MoneySource::Quest, 5000), 100) << "a script's own economy.spend";
    }
}

TEST_F(HookRules, ARuleAllowsOrRefusesABuildUp) {
    Write("a", "hooks/a.no_baselard.json", Rule("a:no_baselard", {
                                                                     {"hook", "vanilla:weapon.can_build_up"     },
                                                                     {"if",   {{"into", "vanilla:weapon_baselard"}}},
                                                                     {"set",  {{"allowed", 0}}                  }
    }));
    Write("a", "hooks/a.easy_toan.json", Rule("a:easy_toan", {
                                                                 {"hook", "vanilla:weapon.can_build_up"},
                                                                 {"if",   {{"character", "toan"}, {"into", "vanilla:bread"}}},
                                                                 {"set",  {{"allowed", 1}}             }
    }));
    Load({"a"});
    ASSERT_TRUE(item::BuildUpAllowedHook().Active());
    EXPECT_TRUE(Problems().empty());
    EXPECT_FALSE(item::BuildUpAllowedAnswer(game::ITEM_WEAPON_DAGGER, game::ITEM_WEAPON_BASELARD, 0, 3, true));
    EXPECT_TRUE(item::BuildUpAllowedAnswer(game::ITEM_WEAPON_DAGGER, game::ITEM_BREAD, 0, 0, false)) << "allowed whatever the needs";
    EXPECT_FALSE(item::BuildUpAllowedAnswer(game::ITEM_WEAPON_DAGGER, game::ITEM_BREAD, 1, 0, false)) << "another character";
    EXPECT_TRUE(item::BuildUpAllowedAnswer(game::ITEM_WEAPON_DAGGER, game::ITEM_BREAD, 1, 0, true)) << "the game's answer kept";
}

TEST_F(HookRules, ChestFillKeepsARealItemAndTheBoxFollowsIt) {
    Load({});

    struct Cleared {
        ~Cleared() { dungeon::ChestFillHook().Clear(); }
    } cleared;

    dungeon::ChestFill to;
    // The handler gives a whole context: only the item and the trap come back, an item no pack has (or none) leaving the game's.
    dungeon::ChestFillHook().Add([&to](dungeon::ChestFill &chest) { chest = to; }, 0, "test");
    to = {.dungeon = 3, .floor = 9, .back = true, .index = 7, .large = true, .item = 30000, .trap = 9};
    dungeon::ChestFill chest{.dungeon = 1, .floor = 2, .index = 3, .item = game::ITEM_BREAD};
    dungeon::RunChestFill(chest);
    EXPECT_EQ(chest.item, game::ITEM_BREAD);
    EXPECT_EQ(chest.trap, 5);
    EXPECT_EQ(chest.dungeon, 1);
    EXPECT_FALSE(chest.large);
    to = {.item = -1, .trap = -2};
    dungeon::RunChestFill(chest);
    EXPECT_EQ(chest.item, game::ITEM_BREAD);
    EXPECT_EQ(chest.trap, 0);

    // The game's box: a weapon given to a small box makes it large, keeping the trap given; a large box given bread is small,
    // without its trap; an item kept keeps the game's size.
    int item = game::ITEM_BREAD;
    int kind = game::TREASURE_BOX_SMALL;
    int trap = 0;
    to = {.item = game::ITEM_WEAPON_DAGGER, .trap = 3};
    game::FillChest(1, 1, 3, 40.0f, item, kind, trap);
    EXPECT_EQ(item, game::ITEM_WEAPON_DAGGER);
    EXPECT_EQ(kind, game::TREASURE_BOX_LARGE);
    EXPECT_EQ(trap, 3);
    to = {.item = game::ITEM_BREAD, .trap = 3};
    game::FillChest(1, 1, 3, 90.0f, item, kind, trap);
    EXPECT_EQ(kind, game::TREASURE_BOX_SMALL);
    EXPECT_EQ(trap, 0);
    to = {.item = game::ITEM_BREAD, .trap = 4};
    game::FillChest(1, 1, 3, 40.0f, item, kind, trap);
    EXPECT_EQ(kind, game::TREASURE_BOX_SMALL) << "the game's size where the item stays";
    EXPECT_EQ(trap, 0);
    // A weapon for another weapon: the box stays large and keeps the trap given.
    item = game::ITEM_WEAPON_DAGGER;
    kind = game::TREASURE_BOX_LARGE;
    trap = 2;
    to = {.item = game::ITEM_WEAPON_BASELARD, .trap = 3};
    game::FillChest(1, 1, 3, 90.0f, item, kind, trap);
    EXPECT_EQ(item, game::ITEM_WEAPON_BASELARD);
    EXPECT_EQ(kind, game::TREASURE_BOX_LARGE);
    EXPECT_EQ(trap, 3);
    // What the handlers are told of the box: the floor's first two are the Map and the Crystal the game gives (front floor only),
    // the floor counted from 1.
    dungeon::ChestFillHook().Clear();
    std::vector<std::string> told;
    dungeon::ChestFillHook().Add(
        [&told](dungeon::ChestFill &chest) { told.push_back(std::format("{} {} {} {} {}", chest.floor, chest.back, chest.index, chest.given, chest.large)); }, 0,
        "told");
    for (const auto &[place_atla, index] : {
             std::pair{1, 0},
             std::pair{1, 1},
             std::pair{1, 2},
             std::pair{0, 0}
    }) {
        item = game::ITEM_BREAD;
        kind = game::TREASURE_BOX_SMALL;
        trap = 0;
        game::FillChest(4, place_atla, index, 10.0f, item, kind, trap);
    }
    EXPECT_EQ(told, (std::vector<std::string>{"5 false 0 true false", "5 false 1 true false", "5 false 2 false false", "5 true 0 false false"}));
    // Without handlers, nothing changes.
    dungeon::ChestFillHook().Clear();
    item = game::ITEM_WEAPON_DAGGER;
    kind = game::TREASURE_BOX_LARGE;
    trap = 2;
    game::FillChest(1, 1, 3, 90.0f, item, kind, trap);
    EXPECT_EQ(item, game::ITEM_WEAPON_DAGGER);
    EXPECT_EQ(kind, game::TREASURE_BOX_LARGE);
    EXPECT_EQ(trap, 2);
}

TEST_F(HookRules, ARuleFillsTheBoxes) {
    auto chest_rule = [](const std::string &id, nlohmann::json body) {
        body["hook"] = "vanilla:dungeon.chest_fill";
        return Rule(id, std::move(body));
    };
    Write("a", "hooks/a.no_traps.json", chest_rule("a:no_traps", {
                                                                     {"if",  {{"size", "large"}}},
                                                                     {"set", {{"trap", 0}}      }
    }));
    Write("a", "hooks/a.bread_behind.json", chest_rule("a:bread_behind", {
                                                                             {"if",  {{"side", "back"}, {"dungeon", "vanilla:shipwreck"}}},
                                                                             {"set", {{"item", "vanilla:bread"}}                         }
    }));
    Write("a", "hooks/a.cheese.json", chest_rule("a:cheese", {
                                                                 {"if",  {{"size", "small"}, {"source", "drawn"}}},
                                                                 {"set", {{"item", "vanilla:cheese"}}            }
    }));
    Write("b", "hooks/b.empty.json", chest_rule("b:empty", {
                                                               {"set", {{"item", "none"}}}
    }));
    Write("b", "hooks/b.huge.json", chest_rule("b:huge", {
                                                             {"if",  {{"size", "huge"}}},
                                                             {"set", {{"trap", 1}}     }
    }));
    Load({"a", "b"});
    ASSERT_TRUE(dungeon::ChestFillHook().Active());
    const std::vector<mod_report::Entry> problems = Problems();
    EXPECT_EQ(problems.size(), 2u);
    EXPECT_TRUE(std::ranges::any_of(problems, [](const mod_report::Entry &entry) { return entry.message.contains("none is not a value item holds"); }));
    EXPECT_TRUE(std::ranges::any_of(problems, [](const mod_report::Entry &entry) { return entry.message.contains("is not a value size holds"); }));
    // The shipwreck's back floor: bread in the large box makes it small for the rules after, so the small boxes' cheese takes it
    // and the large boxes' trap rule doesn't (its trap goes with the large box, as FillChest drops a small box's).
    dungeon::ChestFill chest{.dungeon = 2, .floor = 4, .back = true, .large = true, .item = game::ITEM_WEAPON_DAGGER, .trap = 4};
    dungeon::RunChestFill(chest);
    EXPECT_EQ(chest.item, game::ITEM_CHEESE);
    EXPECT_EQ(chest.trap, 4);
    chest = {.dungeon = 2, .floor = 4, .back = false, .large = true, .item = game::ITEM_WEAPON_DAGGER, .trap = 4};
    dungeon::RunChestFill(chest);
    EXPECT_EQ(chest.trap, 0);
    EXPECT_EQ(chest.item, game::ITEM_WEAPON_DAGGER);
    // A small box drawn: cheese; the Map the game gives the first: kept.
    chest = {.dungeon = 0, .floor = 1, .item = game::ITEM_BREAD};
    dungeon::RunChestFill(chest);
    EXPECT_EQ(chest.item, game::ITEM_CHEESE);
    chest = {.dungeon = 0, .floor = 1, .given = true, .item = game::ITEM_MAP};
    dungeon::RunChestFill(chest);
    EXPECT_EQ(chest.item, game::ITEM_MAP);
}

TEST_F(HookRules, ASavesPlaceholderIsNeitherDroppedNorBoxed) {
    Load({});
    const int orphan = item::OrphanNumber("gone:herb");
    ASSERT_TRUE(item::IsOrphan(orphan));
    combat::EnemyDropsHook().Add([orphan](combat::EnemyDrops &drops) { drops.item = orphan; }, 0, "orphan");
    dungeon::ChestFillHook().Add([orphan](dungeon::ChestFill &chest) { chest.item = orphan; }, 0, "orphan");
    combat::EnemyDrops drops{.drop = combat::DropKind::Rare, .item = game::ITEM_STAMINA_DRINK};
    combat::RunEnemyDrops(drops);
    EXPECT_EQ(drops.item, game::ITEM_STAMINA_DRINK);
    dungeon::ChestFill chest{.item = game::ITEM_BREAD};
    dungeon::RunChestFill(chest);
    EXPECT_EQ(chest.item, game::ITEM_BREAD);
}

TEST_F(HookRules, ARuleChangesAnItemUsesAmount) {
    auto use_rule = [](const std::string &id, nlohmann::json body) {
        body["hook"] = "vanilla:item.use_amount";
        return Rule(id, std::move(body));
    };
    Write("a", "hooks/a.hearty_bread.json", use_rule("a:hearty_bread", {
                                                                           {"if",       {{"item", "vanilla:bread"}, {"effect", "heal"}}},
                                                                           {"multiply", {{"amount", 2}}                                }
    }));
    Write("a", "hooks/a.slot_drinks.json", use_rule("a:slot_drinks", {
                                                                         {"if",  {{"item", "#vanilla:trait/consumable"}, {"effect", "water"}, {"source", "quick_slot"}}},
                                                                         {"add", {{"amount", 5.4}}                                                                     }
    }));
    Write("a", "hooks/a.ruby_feasts.json", use_rule("a:ruby_feasts", {
                                                                         {"if",  {{"character", "ruby"}, {"effect", nlohmann::json::array({"defense", "max_hp"})}}},
                                                                         {"set", {{"amount", 9}}                                                                  }
    }));
    // What a rule can't do: match a word the field doesn't hold, a thrown item as the character, or set the amount to an ID.
    Write("b", "hooks/b.stamina.json", use_rule("b:stamina", {
                                                                 {"if",  {{"effect", "stamina"}}},
                                                                 {"set", {{"amount", 1}}        }
    }));
    Write("b", "hooks/b.by_item.json", use_rule("b:by_item", {
                                                                 {"if",  {{"character", "item"}}},
                                                                 {"set", {{"amount", 1}}        }
    }));
    Write("b", "hooks/b.to_bread.json", use_rule("b:to_bread", {
                                                                   {"set", {{"amount", "vanilla:bread"}}}
    }));
    Write("b", "hooks/b.the_item.json", use_rule("b:the_item", {
                                                                   {"set", {{"now", 1}}}
    }));
    Load({"a", "b"});
    ASSERT_TRUE(item::ItemUseAmountHook().Active());
    const std::vector<mod_report::Entry> problems = Problems();
    EXPECT_EQ(problems.size(), 4u);
    const auto said = [&problems](const std::string &rule, const std::string &text) {
        return std::ranges::any_of(problems, [&](const mod_report::Entry &entry) { return (entry.source + entry.message).contains(rule) && entry.message.contains(text); });
    };
    EXPECT_TRUE(said("stamina", "is not a value effect holds"));
    EXPECT_TRUE(said("by_item", "is not a value character holds"));
    EXPECT_TRUE(said("to_bread", "amount takes a number, not vanilla:bread"));
    EXPECT_TRUE(said("the_item", "now is not something vanilla:item.use_amount lets a rule change"));

    using item::UseEffect;
    using item::UseSource;
    const auto amount = [](int item, UseSource source, UseEffect effect, int character, int game_amount) {
        return item::RunItemUseAmount({.item = item, .source = source, .effect = effect, .character = character, .now = 50, .most = 100, .amount = game_amount});
    };
    EXPECT_EQ(amount(game::ITEM_BREAD, UseSource::Menu, UseEffect::Heal, 0, 30), 60);
    EXPECT_EQ(amount(game::ITEM_BREAD, UseSource::QuickSlot, UseEffect::Heal, 0, 30), 60);
    EXPECT_EQ(amount(game::ITEM_CHEESE, UseSource::Menu, UseEffect::Heal, 0, 30), 30) << "not bread";
    EXPECT_EQ(amount(game::ITEM_REGULAR_WATER, UseSource::QuickSlot, UseEffect::Water, 0, 30), 35) << "rounded";
    EXPECT_EQ(amount(game::ITEM_REGULAR_WATER, UseSource::Menu, UseEffect::Water, 0, 30), 30) << "a rule on quick slots leaves the menu";
    EXPECT_EQ(amount(game::ITEM_MELLOW_BANANA, UseSource::QuickSlot, UseEffect::Water, 0, -20), -15) << "the Banana's cost, 5 less";
    EXPECT_EQ(amount(game::ITEM_FLUFFY_DOUGHNUT + 3, UseSource::Menu, UseEffect::Defense, 3, 6), 9);
    EXPECT_EQ(amount(game::ITEM_FLUFFY_DOUGHNUT + 3, UseSource::Menu, UseEffect::Defense, 0, 6), 6) << "not Ruby";
    EXPECT_EQ(amount(game::ITEM_FRUIT_OF_EDEN, UseSource::Menu, UseEffect::MaxHp, 3, 10), 9);
}

TEST_F(HookRules, ARuleChangesTheHitsOnThePlayer) {
    auto player_rule = [](const std::string &id, nlohmann::json body) {
        body["hook"] = "vanilla:combat.player_damage";
        return Rule(id, std::move(body));
    };
    Write("a", "tags/a.bats.json",
          {
              {"schema_version", 2                   },
              {"kind",           "tag"               },
              {"id",             "a:bats"            },
              {"of",             "monster"           },
              {"values",         {"vanilla:cave_bat"}}
    });
    Write("a", "hooks/a.bat_bites.json", player_rule("a:bat_bites", {
                                                                        {"if",       {{"species", "#a:bats"}, {"hit_kind", "flinch"}, {"guard", "open"}}},
                                                                        {"multiply", {{"damage", 1.5}}                                                  }
    }));
    Write("a", "hooks/a.chip.json", player_rule("a:chip", {
                                                              {"if",  {{"guard", "guarded"}, {"source", {"blow", "shot"}}}},
                                                              {"add", {{"damage", 2}}                                     }
    }));
    Write("a", "hooks/a.ruby_halves.json", player_rule("a:ruby_halves", {
                                                                            {"if",  {{"character", "ruby"}, {"formula", "half"}}},
                                                                            {"set", {{"damage", 1}}                             }
    }));
    // What a rule can't do: match a kind or a guard the field doesn't hold, a thrown item as the character, or change the HP.
    Write("b", "hooks/b.medium.json", player_rule("b:medium", {
                                                                  {"if",  {{"hit_kind", "medium"}}},
                                                                  {"set", {{"damage", 1}}         }
    }));
    Write("b", "hooks/b.guard_true.json", player_rule("b:guard_true", {
                                                                          {"if",  {{"guard", true}}},
                                                                          {"set", {{"damage", 1}}  }
    }));
    Write("b", "hooks/b.by_item.json", player_rule("b:by_item", {
                                                                    {"if",  {{"character", "item"}}},
                                                                    {"set", {{"damage", 1}}        }
    }));
    Write("b", "hooks/b.the_hp.json", player_rule("b:the_hp", {
                                                                  {"set", {{"hp", 1}}}
    }));
    Load({"a", "b"});
    ASSERT_TRUE(combat::PlayerDamageHook().Active());
    const std::vector<mod_report::Entry> problems = Problems();
    EXPECT_EQ(problems.size(), 4u);
    const auto said = [&problems](const std::string &rule, const std::string &text) {
        return std::ranges::any_of(problems, [&](const mod_report::Entry &entry) { return (entry.source + entry.message).contains(rule) && entry.message.contains(text); });
    };
    EXPECT_TRUE(said("medium", "is not a value hit_kind holds"));
    EXPECT_TRUE(said("guard_true", "holds true, which isn't a word"));
    EXPECT_TRUE(said("by_item", "is not a value character holds"));
    EXPECT_TRUE(said("the_hp", "hp is not something vanilla:combat.player_damage lets a rule change"));

    const int  bat = enemies::SpeciesEntry("vanilla:cave_bat");
    const auto hit = [](int character, int species, combat::PlayerHitSource source, int kind, bool guarded, bool halves, int incoming) {
        return combat::RunPlayerDamage({.character = character,
                                        .hp = 100,
                                        .max_hp = 100,
                                        .slot = species >= 0 ? 0 : -1,
                                        .species = species,
                                        .source = source,
                                        .kind = kind,
                                        .guarded = guarded,
                                        .halves = halves,
                                        .incoming = incoming,
                                        .damage = guarded ? 0 : incoming});
    };
    using combat::PlayerHitSource;
    EXPECT_EQ(hit(0, bat, PlayerHitSource::Blow, 3, false, false, 5), 8) << "a bat's flinching blow, half again and rounded";
    EXPECT_EQ(hit(0, bat, PlayerHitSource::Blow, 2, false, false, 5), 5) << "a knock-down isn't a flinch";
    EXPECT_EQ(hit(0, bat, PlayerHitSource::Blow, 3, true, false, 5), 2) << "guarded: only the chip, from 0";
    EXPECT_EQ(hit(0, 0, PlayerHitSource::Shot, 4, true, false, 5), 2) << "a shot's chip";
    EXPECT_EQ(hit(0, -1, PlayerHitSource::Other, 2, true, false, 5), 0) << "a bomb's guarded hit stays 0";
    EXPECT_EQ(hit(3, -1, PlayerHitSource::Other, 2, false, true, 50), 1) << "Ruby, half her HP";
    EXPECT_EQ(hit(0, -1, PlayerHitSource::Other, 2, false, true, 50), 50) << "not Ruby";
}

namespace {

// A floor's loaded kinds for the spawn tests: two ordinary monsters, a King Mimic and a boss.
constexpr int kSkeleton = 10;
constexpr int kBat = 11;
constexpr int kKingMimic = 163;
constexpr int kBoss = 76;

const std::vector<enemies::SpawnKind> &SpawnKinds() {
    static const std::vector<enemies::SpawnKind> kinds = {
        {.species = kSkeleton, .repeats = true, .max_hp = 100, .defense = 5, .reward_exp = 10, .reward_money = 20},
        {.species = kBat, .repeats = true, .max_hp = 200, .defense = 8, .reward_exp = 15, .reward_money = 30},
        {.species = kKingMimic, .max_hp = 900, .defense = 20, .reward_exp = 50, .reward_money = 300},
        {.species = kBoss, .boss = true, .max_hp = 5000, .defense = 40, .reward_exp = 0, .reward_money = 0},
    };
    return kinds;
}

// Ground from 0 to 1,000 in x and z, 0 to 10 high.
bool OnTestGround(float x, float y, float z) {
    return x >= 0.0f && x < 1000.0f && z >= 0.0f && z < 1000.0f && y >= 0.0f && y <= 10.0f;
}

enemies::SpawnFloor SpawnFloorOf(int placed, int needed) {
    return {.kinds = SpawnKinds(), .placed = placed, .needed = needed, .stands = OnTestGround};
}

// A random floor's spawn of the kind at index, as the game builds it.
enemies::EnemySpawn GameSpawn(int kind, enemies::SpawnSource source = enemies::SpawnSource::Floor) {
    const enemies::SpawnKind &of = SpawnKinds()[static_cast<std::size_t>(kind)];
    return {.dungeon = game::DUNGEON_DIVINE_BEAST_CAVE,
            .floor = 3,
            .source = source,
            .slot = 2,
            .kind = kind,
            .species = of.species,
            .drawn_species = of.species,
            .x = 100.0f,
            .y = 4.0f,
            .z = 200.0f,
            .max_hp = of.max_hp,
            .defense = of.defense,
            .reward_exp = of.reward_exp,
            .reward_money = of.reward_money,
            .remaining = 10};
}

struct SpawnHookCleared {
    SpawnHookCleared() = default;
    SpawnHookCleared(const SpawnHookCleared &) = delete;
    SpawnHookCleared &operator=(const SpawnHookCleared &) = delete;

    ~SpawnHookCleared() {
        enemies::EnemySpawnHook().Clear();
        mod_report::Clear();
    }
};

} // namespace

TEST(Hooks, EnemySpawnGoesAheadUnlessTheLastWordCancels) {
    mod_report::Clear();
    hooks::Event<enemies::EnemySpawn> &hook = enemies::EnemySpawnHook();
    ASSERT_FALSE(hook.Active()) << "no handler: the one branch";
    const SpawnHookCleared cleared;

    std::vector<std::string> heard;
    hook.AddBefore(
        [&heard](enemies::EnemySpawn &spawn) {
            heard.push_back(std::format("first {} {} {}", spawn.can_cancel, spawn.can_change, spawn.can_move));
            spawn.cancelled = true;
            spawn.max_hp = 150;
            // Not outputs: the game keeps its own.
            spawn.slot = 9;
            spawn.event_flag = 4;
            spawn.remaining = 0;
        },
        5, "first");
    hook.AddBefore([](enemies::EnemySpawn &) { throw std::runtime_error("broken"); }, 3, "broken");
    hook.AddAfter([&heard](const enemies::EnemySpawn &spawn) { heard.push_back(std::format("after {} slot {}", spawn.max_hp, spawn.slot)); }, 0, "after");
    hook.AddCancelled([&heard](const enemies::EnemySpawn &spawn) { heard.push_back(std::format("cancelled {} slot {}", spawn.max_hp, spawn.slot)); }, 0, "cancelled");
    ASSERT_TRUE(hook.Active());

    // Cancelled: the cancelled handlers hear it as the game has it, with the checked stats; the after ones don't.
    enemies::EnemySpawn spawn = GameSpawn(0);
    EXPECT_FALSE(enemies::SpawnGoesAhead(spawn, SpawnFloorOf(4, 2)));
    EXPECT_TRUE(spawn.cancelled);
    EXPECT_EQ(heard, (std::vector<std::string>{"first true true true", "cancelled 150 slot 2"}));
    EXPECT_EQ(spawn.event_flag, -1);
    EXPECT_EQ(spawn.remaining, 10);
    ASSERT_EQ(Problems().size(), 1u) << "the broken handler is switched off and reported";
    EXPECT_NE(Problems()[0].message.find("broken"), std::string::npos);

    // A later handler may undo the cancel: it goes ahead, and the after handlers hear it once it stands on the floor.
    heard.clear();
    hook.AddBefore([](enemies::EnemySpawn &spawn) { spawn.cancelled = false; }, -1, "undo");
    spawn = GameSpawn(0);
    EXPECT_TRUE(enemies::SpawnGoesAhead(spawn, SpawnFloorOf(4, 2)));
    EXPECT_FALSE(spawn.cancelled);
    EXPECT_EQ(spawn.max_hp, 150);
    enemies::MonsterWasSpawned(spawn);
    EXPECT_EQ(heard, (std::vector<std::string>{"first true true true", "after 150 slot 2"}));
    hook.Clear();
    EXPECT_FALSE(hook.Active());
}

TEST(Hooks, ASpawnsSpeciesStaysAmongTheFloorsKinds) {
    const enemies::SpawnFloor floor = SpawnFloorOf(0, 0);
    const auto                to = [&floor](const enemies::EnemySpawn &game, int species) {
        enemies::EnemySpawn told = game;
        told.species = species;
        return enemies::Checked(game, told, floor);
    };
    enemies::EnemySpawn game = GameSpawn(0);
    game.can_change = true;

    // Another ordinary kind of the floor: its kind and its stats follow.
    const enemies::EnemySpawn bat = to(game, kBat);
    EXPECT_EQ(bat.species, kBat);
    EXPECT_EQ(bat.kind, 1);
    EXPECT_EQ(bat.max_hp, 200);
    EXPECT_EQ(bat.defense, 8);
    EXPECT_EQ(bat.reward_exp, 15);
    EXPECT_EQ(bat.reward_money, 30);
    EXPECT_EQ(bat.drawn_species, kSkeleton);

    // A species the floor didn't load, a boss, a King Mimic: the game's stays.
    EXPECT_EQ(to(game, 12).species, kSkeleton);
    EXPECT_EQ(to(game, -1).species, kSkeleton);
    EXPECT_EQ(to(game, kBoss).species, kSkeleton);
    EXPECT_EQ(to(game, kKingMimic).species, kSkeleton);
    EXPECT_EQ(to(game, kKingMimic).max_hp, 100);
    // Nor does a boss become another.
    EXPECT_EQ(to(GameSpawn(3), kSkeleton).species, kBoss);
    // A King Mimic may become an ordinary monster.
    EXPECT_EQ(to(GameSpawn(2), kBat).species, kBat);
    EXPECT_FALSE(enemies::SpeciesChangeAllowed(SpawnKinds()[0], SpawnKinds()[1], enemies::SpawnSource::Script));
    EXPECT_TRUE(enemies::SpeciesChangeAllowed(SpawnKinds()[0], SpawnKinds()[1], enemies::SpawnSource::Debug));
    EXPECT_EQ(enemies::KindOf(SpawnKinds(), kKingMimic), 2);
    EXPECT_EQ(enemies::KindOf(SpawnKinds(), 12), -1);

    // A stat a handler changed stands over the new kind's; the rest are the new kind's.
    enemies::EnemySpawn told = game;
    told.species = kBat;
    told.reward_money = 999;
    const enemies::EnemySpawn rich_bat = enemies::Checked(game, told, floor);
    EXPECT_EQ(rich_bat.reward_money, 999);
    EXPECT_EQ(rich_bat.max_hp, 200);
}

TEST(Hooks, ASpawnsStatsAndPlaceAreKeptInRange) {
    const enemies::SpawnFloor floor = SpawnFloorOf(0, 0);
    enemies::EnemySpawn       game = GameSpawn(0);

    enemies::EnemySpawn told = game;
    told.max_hp = 0;
    told.defense = 40000;
    told.reward_exp = -3;
    told.reward_money = 70000;
    enemies::EnemySpawn checked = enemies::Checked(game, told, floor);
    EXPECT_EQ(checked.max_hp, 1);
    EXPECT_EQ(checked.defense, 32767);
    EXPECT_EQ(checked.reward_exp, 0);
    EXPECT_EQ(checked.reward_money, 65535) << "the wallet's most";
    told.max_hp = 2'000'000;
    EXPECT_EQ(enemies::Checked(game, told, floor).max_hp, 1'000'000);

    // A position on the floor's ground moves it; one off it, or not a number, leaves the game's.
    told = game;
    told.x = 500.0f;
    told.y = 9.0f;
    told.z = 600.0f;
    checked = enemies::Checked(game, told, floor);
    EXPECT_EQ(checked.x, 500.0f);
    EXPECT_EQ(checked.y, 9.0f);
    EXPECT_EQ(checked.z, 600.0f);
    told.x = 1500.0f;
    EXPECT_EQ(enemies::Checked(game, told, floor).x, 100.0f);
    told.x = 500.0f;
    told.y = 50.0f;
    EXPECT_EQ(enemies::Checked(game, told, floor).x, 100.0f) << "off the ground";
    told.y = 9.0f;
    told.x = std::numeric_limits<float>::quiet_NaN();
    EXPECT_EQ(enemies::Checked(game, told, floor).x, 100.0f);
    told.x = 500.0f;
    told.y = std::numeric_limits<float>::infinity();
    EXPECT_EQ(enemies::Checked(game, told, floor).y, 4.0f);

    // A spawn that can't move (one given no position, a program's, a boss) keeps its place.
    told = game;
    told.x = 500.0f;
    game.has_position = false;
    EXPECT_EQ(enemies::Checked(game, told, floor).x, 100.0f);
    enemies::EnemySpawn unplaced = GameSpawn(0, enemies::SpawnSource::Script);
    unplaced.has_position = false;
    EXPECT_FALSE(enemies::MoveAllowed(unplaced, SpawnKinds()[0]));
    EXPECT_FALSE(enemies::MoveAllowed(GameSpawn(3), SpawnKinds()[3]));
    EXPECT_TRUE(enemies::MoveAllowed(GameSpawn(0, enemies::SpawnSource::BackFloor), SpawnKinds()[0]));
}

TEST(Hooks, ACancelKeepsTheFloorsCarriers) {
    using game::DUNGEON_DIVINE_BEAST_CAVE;
    using game::DUNGEON_SHIPWRECK;
    using game::DUNGEON_WISE_OWL_FOREST;
    EXPECT_EQ(enemies::CarriersNeeded(DUNGEON_DIVINE_BEAST_CAVE, 2, false), 2);
    EXPECT_EQ(enemies::CarriersNeeded(DUNGEON_WISE_OWL_FOREST, 2, false), 3) << "a key each for three";
    EXPECT_EQ(enemies::CarriersNeeded(DUNGEON_WISE_OWL_FOREST, 2, true), 0) << "a back floor gets no key";
    EXPECT_EQ(enemies::CarriersNeeded(DUNGEON_SHIPWRECK, 16, false), 0) << "nor the Shipwreck's 17th floor";
    EXPECT_EQ(enemies::CarriersNeeded(DUNGEON_SHIPWRECK, 15, false), 2);
    EXPECT_EQ(enemies::FloorKeys(DUNGEON_WISE_OWL_FOREST, 2, false), 3);
    EXPECT_EQ(enemies::FloorKeys(DUNGEON_DIVINE_BEAST_CAVE, 2, false), 1);
    EXPECT_EQ(enemies::FloorKeys(DUNGEON_SHIPWRECK, 16, false), 0);

    using enemies::CancelRefusal;
    // Placed so far and still to come, without this one, must keep the carriers.
    enemies::EnemySpawn spawn = GameSpawn(0);
    spawn.remaining = 1;
    EXPECT_EQ(enemies::WhyNoCancel(spawn, SpawnFloorOf(1, 2)), CancelRefusal::None);
    EXPECT_EQ(enemies::WhyNoCancel(spawn, SpawnFloorOf(0, 2)), CancelRefusal::Carriers);
    EXPECT_EQ(enemies::WhyNoCancel(spawn, SpawnFloorOf(1, 3)), CancelRefusal::Carriers) << "the forest's three";
    EXPECT_EQ(enemies::WhyNoCancel(spawn, SpawnFloorOf(2, 3)), CancelRefusal::None);
    spawn.remaining = 0;
    EXPECT_EQ(enemies::WhyNoCancel(spawn, SpawnFloorOf(0, 0)), CancelRefusal::None) << "a back floor's last";

    // Refused, the cancel is ignored: the monster is placed, and the refusal said once.
    const SpawnHookCleared cleared;
    mod_report::Clear();
    enemies::EnemySpawnHook().AddBefore([](enemies::EnemySpawn &spawn) { spawn.cancelled = true; }, 0, "cancel");
    int heard = 0;
    enemies::EnemySpawnHook().AddCancelled([&heard](const enemies::EnemySpawn &) { heard++; }, 0, "cancelled");
    for (int i = 0; i < 2; i++) {
        spawn = GameSpawn(0);
        spawn.remaining = 0;
        EXPECT_TRUE(enemies::SpawnGoesAhead(spawn, SpawnFloorOf(1, 2)));
        EXPECT_FALSE(spawn.can_cancel);
        EXPECT_FALSE(spawn.cancelled);
    }
    EXPECT_EQ(heard, 0);
    ASSERT_EQ(Problems().size(), 1u);
    EXPECT_TRUE(Problems()[0].message.contains("the floor keeps at least 2 monsters, for its key")) << Problems()[0].message;
    // With one more to come, it stands.
    spawn = GameSpawn(0);
    spawn.remaining = 1;
    EXPECT_FALSE(enemies::SpawnGoesAhead(spawn, SpawnFloorOf(1, 2)));
    EXPECT_EQ(heard, 1);
}

TEST(Hooks, AStorySpawnCantBeCancelledOrChanged) {
    const SpawnHookCleared cleared;
    mod_report::Clear();
    enemies::EnemySpawnHook().AddBefore(
        [](enemies::EnemySpawn &spawn) {
            spawn.cancelled = true;
            spawn.species = kBat;
            spawn.x = 500.0f;
            spawn.defense = 99;
        },
        0, "everything");

    // A program's spawn: only its stats change.
    enemies::EnemySpawn spawn = GameSpawn(0, enemies::SpawnSource::Script);
    spawn.remaining = 0;
    EXPECT_TRUE(enemies::SpawnGoesAhead(spawn, SpawnFloorOf(5, 2)));
    EXPECT_FALSE(spawn.can_cancel);
    EXPECT_FALSE(spawn.can_change);
    EXPECT_FALSE(spawn.can_move);
    EXPECT_EQ(spawn.species, kSkeleton);
    EXPECT_EQ(spawn.x, 100.0f);
    EXPECT_EQ(spawn.defense, 99);

    // A monster whose death runs a program, from anywhere.
    spawn = GameSpawn(0, enemies::SpawnSource::Debug);
    spawn.event_flag = 197;
    EXPECT_EQ(enemies::WhyNoCancel(spawn, SpawnFloorOf(5, 2)), enemies::CancelRefusal::Story);

    // A boss on a random floor's list: neither cancelled, changed nor moved; its stats change.
    spawn = GameSpawn(3);
    EXPECT_TRUE(enemies::SpawnGoesAhead(spawn, SpawnFloorOf(5, 2)));
    EXPECT_EQ(spawn.species, kBoss);
    EXPECT_EQ(spawn.x, 100.0f);
    EXPECT_EQ(spawn.defense, 99);

    ASSERT_EQ(Problems().size(), 2u) << "each refusal's reason said once";
    EXPECT_TRUE(Problems()[0].message.contains("a dungeon's program places"));
    EXPECT_TRUE(Problems()[1].message.contains("a boss"));
}

TEST(Hooks, AMovedSpawnStandsOnlyInThePlacementBoxes) {
    const int saved_map = game::selectMapNo;

    struct Restored {
        int map;

        ~Restored() { game::selectMapNo = map; }
    } restored{saved_map};

    // One cell with a part the Divine Beast Cave puts things on.
    game::selectMapNo = game::DUNGEON_DIVINE_BEAST_CAVE;
    std::array<game::MAPPARTS, 400> cells{};
    for (game::MAPPARTS &cell : cells) {
        cell.parts_no = -1;
    }
    cells[(5 * 20) + 5].parts_no = game::ItemFreeAreaAll[game::DUNGEON_DIVINE_BEAST_CAVE][0].parts_no;

    // Every place the game draws there passes; its height off, or a place away from the cell, doesn't.
    std::srand(11);
    for (int i = 0; i < 50; i++) {
        sceVu0FVECTOR position{};
        ASSERT_GT(game::SearchiDoPutArea(cells.data(), 0, 0, 20, 20, position), 0);
        EXPECT_TRUE(game::OnPutArea(cells.data(), 0, 0, 20, 20, position, 0.0f));
        position[1] += 5.0f;
        EXPECT_FALSE(game::OnPutArea(cells.data(), 0, 0, 20, 20, position, 1.0f));
        position[1] -= 5.0f;
        position[0] += 1000.0f;
        EXPECT_FALSE(game::OnPutArea(cells.data(), 0, 0, 20, 20, position, 1.0f));
    }

    // It draws no random numbers.
    const float at[4] = {800.0f, 0.0f, 800.0f, 1.0f};
    std::srand(5);
    (void) game::OnPutArea(cells.data(), 0, 0, 20, 20, at, 1.0f);
    const int after = std::rand();
    std::srand(5);
    EXPECT_EQ(after, std::rand());
}

TEST(Hooks, ASpawnsStatsAreWrittenOnlyWhereTheyDifferFromItsKinds) {
    game::MONSTOR_MODEL kind{};
    kind.max_hp = 100;
    kind.defense = 5;
    kind.exp = 10;
    kind.money = 20;
    // As its program 1 might have left it.
    game::MONSTOR placed{};
    placed.max_hp = 120;
    placed.hp = 90;
    placed.defense = 6;
    placed.exp = 11;
    placed.money = 21;

    enemies::EnemySpawn spawn{.max_hp = 100, .defense = 5, .reward_exp = 10, .reward_money = 20};
    game::ApplySpawnStats(placed, kind, spawn);
    EXPECT_EQ(placed.max_hp, 120) << "the kind's: left as it was";
    EXPECT_EQ(placed.hp, 90);
    EXPECT_EQ(placed.defense, 6);
    EXPECT_EQ(placed.exp, 11);
    EXPECT_EQ(placed.money, 21);

    spawn.max_hp = 300;
    spawn.reward_money = 70;
    game::ApplySpawnStats(placed, kind, spawn);
    EXPECT_EQ(placed.max_hp, 300);
    EXPECT_EQ(placed.hp, 300);
    EXPECT_EQ(placed.defense, 6);
    EXPECT_EQ(placed.money, 70);
}

TEST(Hooks, AnOwnersHandlersGoTogetherAndFromInsideARunOnceItEnds) {
    hooks::Event<combat::MonsterKilled> &hook = combat::MonsterKilledHook();
    ASSERT_FALSE(hook.Active());
    std::vector<std::string> heard;
    hook.AddAfter([&heard](const combat::MonsterKilled &) { heard.emplace_back("mine 1"); }, 0, "mine");
    hook.AddAfter([&heard](const combat::MonsterKilled &) { heard.emplace_back("mine 2"); }, 0, "mine");
    hook.AddAfter(
        [&heard, &hook](const combat::MonsterKilled &) {
            heard.emplace_back("theirs");
            hook.RemoveOwner("mine"); // from inside a run: the run in progress still reaches them
        },
        1, "theirs");
    hook.RunAfter({});
    EXPECT_EQ(heard, (std::vector<std::string>{"theirs", "mine 1", "mine 2"}));
    heard.clear();
    hook.RunAfter({});
    EXPECT_EQ(heard, (std::vector<std::string>{"theirs"})) << "gone once the run ended";
    hook.RemoveOwner("theirs");
    EXPECT_FALSE(hook.Active());

    // Taken away and added again in one run: the new one stays, as the script host's bridge does when a script unsubscribes and
    // subscribes again.
    hook.AddAfter([&heard](const combat::MonsterKilled &) { heard.emplace_back("old"); }, 0, "bridge");
    hook.AddAfter(
        [&heard, &hook](const combat::MonsterKilled &) {
            hook.RemoveOwner("bridge");
            hook.AddAfter([&heard](const combat::MonsterKilled &) { heard.emplace_back("new"); }, 0, "bridge");
        },
        1, "flips");
    heard.clear();
    hook.RunAfter({});
    hook.RemoveOwner("flips");
    heard.clear();
    hook.RunAfter({});
    EXPECT_EQ(heard, (std::vector<std::string>{"new"}));
    hook.Clear();
}

} // namespace dc::test
