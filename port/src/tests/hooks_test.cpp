// nlohmann/json before the game headers, whose one-letter macros it cannot stand.
#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <format>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

#include "combat/hooks.hpp"
#include "hooks/hooks.hpp"
#include "item/framework.hpp"
#include "item/host.hpp"
#include "itemdata.hpp"
#include "platform/datapacks.hpp"
#include "platform/mod_report.hpp"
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
                                                         {"if",  {{"species", "other:ghost"}}},
                                                         {"set", {{"damage", 1}}             }
    }));
    // One value nothing loaded has is said and left out; the rest still match.
    Write("a", "hooks/a.some.json", Rule("a:some", {
                                                       {"if",  {{"weapon", {"other:blade", "vanilla:weapon_dagger"}}}},
                                                       {"add", {{"damage", 1}}                                       }
    }));
    Load({"a"});
    EXPECT_EQ(Hit(0, game::ITEM_WEAPON_DAGGER, -1, 10.0f), 11.0f);
    EXPECT_EQ(Hit(0, game::ITEM_WEAPON_DAGGER, 0, 10.0f), 11.0f);
    // Capital, cold, bread and the ghost (packs add no species) refused; other:blade said.
    EXPECT_EQ(Problems().size(), 5u);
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

} // namespace dc::test
