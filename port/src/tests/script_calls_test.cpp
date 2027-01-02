#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <filesystem>
#include <format>
#include <fstream>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "app/version.hpp"
#include "btactstatus.hpp"
#include "combat/control.hpp"
#include "enemies/species.hpp"
#include "dialog/framework.hpp"
#include "dngstatusdata.hpp"
#include "dun/gameloop.hpp"
#include "dungeon/hooks.hpp"
#include "dungeon/layout.hpp"
#include "dungeon/party.hpp"
#include "enemies/floors.hpp"
#include "hooks/hooks.hpp"
#include "item/framework.hpp"
#include "item/host.hpp"
#include "itemdata.hpp"
#include "data_fixture.hpp"
#include "localize/localize.hpp"
#include "main.hpp"
#include "noktus/pack_manifest.hpp"
#include "mainselect.hpp"
#include "platform/mod_report.hpp"
#include "quest/framework.hpp"
#include "quest/host.hpp"
#include "savedata.hpp"
#include "script/api.hpp"
#include "script/attach.hpp"
#include "script/host.hpp"
#include "shop/stock.hpp"
#include "snd.hpp"
#include "tests/platform_fixture.hpp"
#include "tests/stub_game.hpp"
#include "dialog/script_choice.hpp"
#include "input/pack_actions.hpp"
#include "text/caption_text.hpp"
#include "text/captionfont.hpp"
#include "ui/boss_caption.hpp"
#include "ui/notices.hpp"
#include "ui/script_hud.hpp"
#include "userstatus.hpp"

// The calls scripts make into the game (script/api.hpp, script/calls.cpp; docs/SCRIPTING.md, "Calls"), against a test's game.
namespace dc::test {

namespace {

namespace fs = std::filesystem;

class ScriptCalls : public ::testing::Test {
protected:
    StubGame                 game;
    std::vector<std::string> printed;
    script::Host             host{RoomyLimits(), [this](std::string_view, std::string_view text) { printed.emplace_back(text); }};

    static script::Limits RoomyLimits() {
        script::Limits limits;
        limits.pack_ms = 60000.0;
        limits.total_ms = 60000.0;
        limits.start_ms = 60000.0;
        return limits;
    }

    static void SetUpTestSuite() { item::Load(); }

    void SetUp() override {
        platform::mod_report::Clear();
        game.party = 3;
        game.lives[0] = {.hp = 50, .max_hp = 80, .water = 20.0, .max_water = 30.0};
        game.lives[1] = {.hp = 0, .max_hp = 60, .water = 10.0, .max_water = 30.0};
        game.lives[2] = {.hp = 40, .max_hp = 90, .water = 5.0, .max_water = 30.0};
        quest::SetGame(&game);
    }

    void TearDown() override {
        quest::SetGame(nullptr);
        platform::mod_report::Clear();
    }

    // Runs source as a pack's main script, the pack named name or one of its own; the lines it prints are kept.
    void Run(std::string_view source, std::string name = {}) {
        printed.clear();
        static int        packs = 0;
        const std::string pack = name.empty() ? std::format("p{}", packs++) : std::move(name);
        ASSERT_TRUE(host.AddPack(pack, std::format("{}/scripts/main.luau", pack), source, pack)) << platform::mod_report::Entries().back().message;
    }
};

} // namespace

TEST_F(ScriptCalls, CallsNeedingASaveFailWithoutOne) {
    game.in_play = false;
    Run(R"(
        print(game.session.get().kind)
        print(game.economy.get())
        print(game.items.give({id = "vanilla:bread"}))
    )");
    ASSERT_EQ(printed.size(), 3u);
    EXPECT_EQ(printed[0], "title");
    EXPECT_EQ(printed[1], "nil\tgame.economy.get needs a save being played: not on the title, nor as the game starts\tphase_violation");
    EXPECT_TRUE(printed[2].ends_with("phase_violation"));
    EXPECT_TRUE(game.items.empty());
}

TEST_F(ScriptCalls, MoneyIsAddedUpToTheWalletsMostAndSpentOnlyIfItsThere) {
    game.money = 65000;
    Run(R"(
        local e = game.economy.get() print(e.currency, e.amount, e.max_amount)
        local a = game.economy.add({amount = 1000}) print(a.previous, a.amount, a.added)
        local s = game.economy.spend({amount = 500}) print(s.previous, s.amount, s.spent)
        print(game.economy.spend({amount = 70000}))
        print(game.economy.spend({amount = 32000}).amount, game.economy.spend({amount = 32000}).amount)
        print(game.economy.spend({amount = 32000}))
        print(game.economy.add({amount = 0}))
    )");
    ASSERT_EQ(printed.size(), 7u);
    EXPECT_EQ(printed[0], "gilda\t65000\t65535");
    EXPECT_EQ(printed[1], "65000\t65535\t535") << "the wallet's most";
    EXPECT_EQ(printed[2], "65535\t65035\t500");
    EXPECT_EQ(printed[3], "nil\tgame.economy.spend: amount is a whole number from 1 to 32767\tinvalid_argument");
    EXPECT_EQ(printed[4], "33035\t1035");
    EXPECT_EQ(printed[5], "nil\tgame.economy.spend: the party has 1035 Gilda, less than 32000\tfailed") << "nothing taken";
    EXPECT_TRUE(printed[6].ends_with("invalid_argument"));
    EXPECT_EQ(game.money, 1035);
}

TEST_F(ScriptCalls, ItemsAreGivenWhileTheresRoomAndTakenWhileThereAreAny) {
    game.bag_room = 2;
    Run(R"(
        local g = game.items.give({id = "vanilla:bread", count = 3}) print(g.id, g.requested, g.added)
        print(game.items.count({id = "vanilla:bread"}).count)
        local r = game.items.remove({id = "vanilla:bread", count = 5}) print(r.requested, r.removed, r.remaining)
        local one = game.items.give({id = "vanilla:bread"}) print(one.added)
        print(game.items.give({id = "vanilla:no_such_thing"}))
        print(game.items.give({id = "vanilla:bread", count = 1000}))
        print(game.items.count(148))
    )");
    ASSERT_EQ(printed.size(), 7u);
    EXPECT_EQ(printed[0], "vanilla:bread\t3\t2") << "two went in";
    EXPECT_EQ(printed[1], "2");
    EXPECT_EQ(printed[2], "5\t2\t0");
    EXPECT_EQ(printed[3], "1") << "count defaults to 1";
    EXPECT_EQ(printed[4], "nil\tgame.items.give: id is an item's ID, as vanilla:bread\tinvalid_argument");
    EXPECT_EQ(printed[5], "nil\tgame.items.give: count is a whole number from 1 to 999\tinvalid_argument");
    EXPECT_EQ(printed[6], "nil\tgame.items.count takes one table: {id}\tinvalid_argument") << "an item by its number isn't taken: one ID scheme";
    EXPECT_EQ(game.items[game::ITEM_BREAD], 1);
}

TEST_F(ScriptCalls, TheSaveChangesOnlyWhileThePlayerWalksFreely) {
    game.free_play = false; // a menu, a talk, an event, fishing or a game over the game's own code is in the middle of
    game.money = 100;
    game.bag_room = 5;
    Run(R"(
        print(game.economy.get().amount)
        print(game.economy.add({amount = 5}))
        print(game.items.give({id = "vanilla:bread"}))
    )");
    ASSERT_EQ(printed.size(), 3u);
    EXPECT_EQ(printed[0], "100") << "reading is fine";
    EXPECT_EQ(printed[1], "nil\tgame.economy.add changes the save only while the player walks freely: not in a menu, a talk, an event, fishing or a "
                          "game over\tphase_violation");
    EXPECT_TRUE(printed[2].ends_with("phase_violation"));
    EXPECT_EQ(game.money, 100);
    EXPECT_TRUE(game.items.empty());
}

TEST_F(ScriptCalls, ACallTakesOnlyWhatItsListed) {
    game.bag_room = 5;
    Run(R"(
        print(game.player.heal({amount = 5, charcter = "goro"}))
        print(game.items.give({id = "vanilla:bread", cnt = 5}))
        print(game.economy.get(1))
        print(game.party.list({}))
        print(game.items.give({id = "vanilla:bread"}, 2))
        print(game.items.give({[1] = "vanilla:bread"}))
        print(game.items.give({id = "vanilla:weapon_dagger"}))
    )");
    ASSERT_EQ(printed.size(), 7u);
    EXPECT_EQ(printed[0], "nil\tgame.player.heal doesn't take charcter: it takes {amount character}\tinvalid_argument") << "a misspelt field";
    EXPECT_EQ(printed[1], "nil\tgame.items.give doesn't take cnt: it takes {id count}\tinvalid_argument");
    EXPECT_EQ(printed[2], "nil\tgame.economy.get takes nothing\tinvalid_argument");
    EXPECT_EQ(printed[3], "nil\tgame.party.list takes nothing\tinvalid_argument");
    EXPECT_EQ(printed[4], "nil\tgame.items.give takes one table: {id count}\tinvalid_argument");
    EXPECT_EQ(printed[5], "nil\tgame.items.give doesn't take a key that isn't a name: it takes {id count}\tinvalid_argument");
    EXPECT_EQ(printed[6], "nil\tgame.items.give: vanilla:weapon_dagger is a weapon or an attachment; this call takes the bag's items\tinvalid_argument");
    EXPECT_TRUE(game.items.empty());
}

TEST_F(ScriptCalls, ThePartyAndItsLivesAreReadAndSetWithinTheGauges) {
    game.active = 2;
    Run(R"(
        for _, member in ipairs(game.party.list()) do print(member.id, member.character_id, member.active) end
        print(game.party.active().id)
        local p = game.player.get() print(p.character, p.hp, p.max_hp, p.water, p.max_water)
        print(game.player.get({character = "toan"}).hp)
        print(game.player.get({character = "ruby"}))
        local h = game.player.heal({amount = 100, character = "toan"}) print(h.hp, h.healed)
        print(game.player.heal({amount = 10, character = "xiao"}))
        local s = game.player.set({water = 30}) print(s.water, s.previous_water)
        print(game.player.set({hp = 0}))
        print(game.player.set({hp = 10, water = 3}))
        local seven = game.player.set({hp = 7}) print(seven.hp, seven.changed, game.player.set({hp = 7}).changed)
    )");
    ASSERT_EQ(printed.size(), 13u);
    EXPECT_EQ(printed[0], "toan\t0\tfalse");
    EXPECT_EQ(printed[1], "xiao\t1\tfalse");
    EXPECT_EQ(printed[2], "goro\t2\ttrue");
    EXPECT_EQ(printed[3], "goro");
    EXPECT_EQ(printed[4], "goro\t40\t90\t5\t30");
    EXPECT_EQ(printed[5], "50");
    EXPECT_EQ(printed[6], "nil\tgame.player.get: character is one in the party, toan to osmond, or \"active\"\tinvalid_argument") << "Ruby hasn't joined";
    EXPECT_EQ(printed[7], "80\t30") << "healed to the most";
    EXPECT_EQ(printed[8], "nil\tgame.player.heal: xiao is knocked out; reviving is the game's own\tfailed");
    EXPECT_EQ(printed[9], "30\t5");
    EXPECT_EQ(printed[10], "nil\tgame.player.set: hp is a whole number from 1 to 90\tinvalid_argument");
    EXPECT_EQ(printed[11], "nil\tgame.player.set sets exactly one of hp or water\tinvalid_argument");
    EXPECT_EQ(printed[12], "7\ttrue\tfalse");
    EXPECT_EQ(game.lives[2].hp, 7);
    EXPECT_EQ(game.lives[0].hp, 80);
}

TEST_F(ScriptCalls, WhereThePlayerIs) {
    Run("local w = game.world.get() print(w.context, w.dungeon, w.floor)");
    EXPECT_EQ(printed, (std::vector<std::string>{"town\tnil\tnil"}));
    game.dungeon = 0;
    game.floor = 3;
    Run("local w = game.world.get() print(w.context, w.dungeon, w.floor)");
    EXPECT_EQ(printed, (std::vector<std::string>{"dungeon\tvanilla:divine_beast_cave\t3"}));
}

TEST_F(ScriptCalls, FlagsAndNumbersAreReadAndSetWithinTheSave) {
    Run(R"(
        local s = game.world.story_flag_set({id = 400, value = true}) print(s.previous, s.value, s.changed)
        print(game.world.story_flag_get({id = 400}).value, game.world.story_flag_set({id = 400, value = true}).changed)
        print(game.world.story_flag_get({id = 8192}))
        local m = game.world.map_flag_set({map_id = 3, flag_id = 7, value = true}) print(m.changed, game.world.map_flag_get({map_id = 3, flag_id = 7}).value)
        print(game.world.map_flag_get({map_id = 3, flag_id = 0}))
        print(game.world.map_flag_set({map_id = 80, flag_id = 1, value = true}))
        local n = game.world.number_set({slot = 5, value = -12}) print(n.previous, n.value, game.world.number_get({slot = 5}).value)
        print(game.world.number_get({slot = 32}))
        print(game.world.story_flag_set({id = 1, value = 1}))
    )");
    ASSERT_EQ(printed.size(), 9u);
    EXPECT_EQ(printed[0], "false\ttrue\ttrue");
    EXPECT_EQ(printed[1], "true\tfalse");
    EXPECT_EQ(printed[2], "nil\tgame.world.story_flag_get: id is a whole number from 0 to 8191\tinvalid_argument");
    EXPECT_EQ(printed[3], "true\ttrue");
    EXPECT_EQ(printed[4], "nil\tgame.world.map_flag_get: flag_id is a whole number from 1 to 511\tinvalid_argument");
    EXPECT_EQ(printed[5], "nil\tgame.world.map_flag_set: map_id is a whole number from 0 to 79\tinvalid_argument");
    EXPECT_EQ(printed[6], "0\t-12\t-12");
    EXPECT_TRUE(printed[7].ends_with("invalid_argument"));
    EXPECT_EQ(printed[8], "nil\tgame.world.story_flag_set: value is true or false\tinvalid_argument");
    EXPECT_TRUE(game.GameFlag(400));
    EXPECT_TRUE(game.MapFlag(3, 7));
    EXPECT_EQ(game.GameNumber(5), -12);
}

TEST_F(ScriptCalls, AWeaponGoesToItsOwnerWhileTheyHoldFewerThanTen) {
    Run(R"(
        local g = game.weapons.give({id = "vanilla:weapon_baselard"}) print(g.id, g.character, g.slot, g.added)
        print(game.weapons.give({id = "vanilla:weapon_baselard", character = "xiao"}))
        print(game.weapons.give({id = "vanilla:weapon_dagger_broken"}))
        print(game.weapons.give({id = "vanilla:weapon_gold_ring"}))
        print(game.weapons.give({id = "vanilla:weapon_gold_ring", character = "ruby"}))
        print(game.weapons.give({id = "vanilla:bread"}))
        for _ = 2, 10 do game.weapons.give({id = "vanilla:weapon_dagger", character = "toan"}) end
        print(game.weapons.give({id = "vanilla:weapon_dagger"}))
    )");
    ASSERT_EQ(printed.size(), 7u);
    EXPECT_EQ(printed[0], "vanilla:weapon_baselard\ttoan\t0\ttrue");
    EXPECT_EQ(printed[1], "nil\tgame.weapons.give: vanilla:weapon_baselard is toan's; only they can hold it\tinvalid_argument");
    EXPECT_EQ(printed[2], "nil\tgame.weapons.give: vanilla:weapon_dagger_broken is a broken weapon, which only a break leaves\tinvalid_argument");
    EXPECT_EQ(printed[3], "nil\tgame.weapons.give: ruby hasn't joined the party\tfailed");
    EXPECT_EQ(printed[4], printed[3]) << "named or not, one not yet joined";
    EXPECT_EQ(printed[5], "nil\tgame.weapons.give: id is a weapon's ID, as vanilla:weapon_dagger\tinvalid_argument");
    EXPECT_EQ(printed[6], "nil\tgame.weapons.give: toan holds ten weapons\tfailed");
    EXPECT_EQ(game.weapons.size(), 10u);
}

TEST_F(ScriptCalls, AWeaponsStartingStatsAndEveryCopyHeldAreRead) {
    game.GiveWeapon(game::ITEM_WEAPON_BASELARD);
    game.GiveWeapon(game::ITEM_WEAPON_DAGGER);
    game.GiveWeapon(game::ITEM_WEAPON_BASELARD);
    game.weapons[2].equipped = true;
    game.weapons[2].elements[1] = 7;
    game.weapons[2].families[8] = 3;
    const game::WEAPON_DATA *data = game::GetWeaponData(game::ITEM_WEAPON_BASELARD);
    ASSERT_NE(data, nullptr);
    Run(R"(
        local w = game.weapons.get({id = "vanilla:weapon_baselard"})
        print(w.id, w.owner, w.attack, w.endurance, w.speed, w.magic, w.durability, w.attack_max, w.magic_max, w.sockets, w.broken,
              w.poise_scale, w.stamina_scale, w.guard_cost_scale)
        print(w.elements.fire, w.families.mage, w.owned_count, #w.instances)
        local c = w.instances[2]
        print(c.character, c.slot, c.equipped, c.durability, c.max_durability, c.abs, c.abs_max, c.elements.ice, c.families.mimic)
        print(game.weapons.get({id = "vanilla:weapon_dagger_broken"}).broken)
    )");
    ASSERT_EQ(printed.size(), 4u);
    EXPECT_EQ(printed[0], std::format("vanilla:weapon_baselard\ttoan\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\tfalse\t1\t1\t1", data->attack, data->endurance,
                                      data->speed, data->magic, data->durability, data->attack_max, data->magic_max, data->hole_num));
    EXPECT_EQ(printed[1], std::format("{}\t{}\t2\t2", data->elem[0], data->vs_monster[9]));
    EXPECT_EQ(printed[2], "toan\t2\ttrue\t10\t10\t0\t50\t7\t3");
    EXPECT_EQ(printed[3], "true");

    game.in_play = false; // the title: the weapon, with no copies
    Run(R"(print(game.weapons.get({id = "vanilla:weapon_baselard"}).owned_count))");
    EXPECT_EQ(printed, std::vector<std::string>{"0"});
}

TEST_F(ScriptCalls, AHeldWeaponsDurabilityAndAbsAreSetWithinItsMost) {
    game.GiveWeapon(game::ITEM_WEAPON_BASELARD);
    Run(R"(
        local d = game.weapons.durability_set({id = "vanilla:weapon_baselard", durability = 4.5})
        print(d.character, d.slot, d.previous, d.durability, d.max_durability)
        print(game.weapons.durability_set({id = "vanilla:weapon_baselard", durability = 0}))
        print(game.weapons.durability_set({id = "vanilla:weapon_baselard", durability = 11}))
        print(game.weapons.durability_set({id = "vanilla:weapon_baselard", durability = 3, slot = 0}))
        print(game.weapons.durability_set({id = "vanilla:weapon_baselard", durability = 3, character = "xiao"}))
        print(game.weapons.durability_set({id = "vanilla:weapon_baselard", durability = 3, character = "toan", slot = 1}))
        print(game.weapons.durability_set({id = "vanilla:weapon_dagger", durability = 3}))
        local a = game.weapons.abs_add({id = "vanilla:weapon_baselard", amount = 30}) print(a.previous_abs, a.abs, a.abs_max, a.added, a.ready)
        a = game.weapons.abs_add({id = "vanilla:weapon_baselard", amount = 100}) print(a.abs, a.added, a.ready)
        a = game.weapons.abs_add({id = "vanilla:weapon_baselard", amount = -80}) print(a.abs, a.added, a.ready)
        print(game.weapons.abs_add({id = "vanilla:weapon_baselard", amount = 0}))
    )");
    ASSERT_EQ(printed.size(), 11u);
    EXPECT_EQ(printed[0], "toan\t0\t10\t4.5\t10");
    EXPECT_EQ(printed[1], "nil\tgame.weapons.durability_set: durability is a number from 1 to this copy's most, 10\tinvalid_argument");
    EXPECT_TRUE(printed[2].ends_with("invalid_argument"));
    EXPECT_EQ(printed[3], "nil\tgame.weapons.durability_set: slot needs character\tinvalid_argument");
    EXPECT_EQ(printed[4], "nil\tgame.weapons.durability_set: xiao holds no vanilla:weapon_baselard\tfailed");
    EXPECT_EQ(printed[5], "nil\tgame.weapons.durability_set: toan's slot 1 doesn't hold vanilla:weapon_baselard\tfailed");
    EXPECT_EQ(printed[6], "nil\tgame.weapons.durability_set: no one holds vanilla:weapon_dagger\tfailed");
    EXPECT_EQ(printed[7], "0\t30\t50\t30\tfalse");
    EXPECT_EQ(printed[8], "50\t20\ttrue") << "no further than the next level takes";
    EXPECT_EQ(printed[9], "0\t-50\tfalse");
    EXPECT_EQ(printed[10], "nil\tgame.weapons.abs_add: amount isn't 0\tinvalid_argument");
    EXPECT_DOUBLE_EQ(game.weapons[0].durability, 4.5);
}

TEST_F(ScriptCalls, AHeldWeaponsStatsAreSetWithinRetailsCaps) {
    game.GiveWeapon(game::ITEM_WEAPON_BASELARD);
    const game::WEAPON_DATA *data = game::GetWeaponData(game::ITEM_WEAPON_BASELARD);
    ASSERT_NE(data, nullptr);
    Run(std::format(R"(
        local s = game.weapons.stats_set({{id = "vanilla:weapon_baselard", attack = {}, speed = 99, durability = 5,
                                           elements = {{fire = 10, holy = 99}}, families = {{undead = 4}}}})
        print(s.id, s.previous.attack, s.previous.max_durability, s.weapon.attack, s.weapon.speed, s.weapon.max_durability, s.weapon.durability)
        print(s.weapon.elements.fire, s.weapon.elements.holy, s.weapon.elements.ice, s.weapon.families.undead)
        print(game.weapons.stats_set({{id = "vanilla:weapon_baselard", attack = {}}}))
        print(game.weapons.stats_set({{id = "vanilla:weapon_baselard", endurance = 100}}))
        print(game.weapons.stats_set({{id = "vanilla:weapon_baselard", durability = 0}}))
        print(game.weapons.stats_set({{id = "vanilla:weapon_baselard", elements = {{heat = 1}}}}))
        print(game.weapons.stats_set({{id = "vanilla:weapon_baselard", families = {{undead = 100}}}}))
        print(game.weapons.stats_set({{id = "vanilla:weapon_baselard"}}))
    )",
                    data->attack_max, data->attack_max + 1));
    ASSERT_EQ(printed.size(), 8u);
    EXPECT_EQ(printed[0], std::format("vanilla:weapon_baselard\t0\t10\t{}\t99\t5\t5", data->attack_max)) << "the durability left cut to the most";
    EXPECT_EQ(printed[1], "10\t99\t0\t4");
    EXPECT_EQ(printed[2], std::format("nil\tgame.weapons.stats_set: attack is a whole number from 1 to {}\tinvalid_argument", data->attack_max));
    EXPECT_EQ(printed[3], "nil\tgame.weapons.stats_set: endurance is a whole number from 0 to 99\tinvalid_argument");
    EXPECT_EQ(printed[4], "nil\tgame.weapons.stats_set: durability is a whole number from 1 to 99\tinvalid_argument");
    EXPECT_EQ(printed[5], "nil\tgame.weapons.stats_set: elements takes fire, ice, thunder, wind, holy (whole numbers 0 to 99)\tinvalid_argument");
    EXPECT_TRUE(printed[6].starts_with("nil\tgame.weapons.stats_set: families takes dragon, undead,"));
    EXPECT_EQ(printed[7], "nil\tgame.weapons.stats_set: give one of attack, endurance, speed, magic, durability, elements, families\tinvalid_argument");
    EXPECT_EQ(game.weapons[0].families[1], 4);
}

TEST_F(ScriptCalls, WeaponsChangeOnlyWhileThePlayerWalksFreely) {
    game.GiveWeapon(game::ITEM_WEAPON_BASELARD);
    game.free_play = false;
    Run(R"(
        print(game.weapons.give({id = "vanilla:weapon_dagger"}))
        print(game.weapons.durability_set({id = "vanilla:weapon_baselard", durability = 2}))
        print(game.weapons.get({id = "vanilla:weapon_baselard"}).owned_count)
    )");
    ASSERT_EQ(printed.size(), 3u);
    EXPECT_TRUE(printed[0].ends_with("phase_violation"));
    EXPECT_TRUE(printed[1].ends_with("phase_violation"));
    EXPECT_EQ(printed[2], "1");
    EXPECT_EQ(game.weapons.size(), 1u);
}

TEST_F(ScriptCalls, AilmentsAreReadAndCuredAsACureItemDoes) {
    game.ailments[0] = (1 << static_cast<int>(quest::Ailment::Poison)) | (1 << static_cast<int>(quest::Ailment::Curse));
    Run(R"(
        local p = game.player.get() print(#p.ailments, p.ailments[1], p.ailments[2])
        local r = game.player.status_remove({status = "poison"}) print(r.status, r.character, r.character_id, r.removed, r.active, #r.ailments, r.ailments[1])
        print(game.player.status_remove({status = "poison"}).removed)
        print(game.player.status_remove({status = "stone"}))
        print(game.player.status_remove({status = "goo", character = "xiao"}))
        print(game.player.status_remove({status = "goo", character = "ruby"}))
        print(#game.player.get({character = "goro"}).ailments)
    )");
    ASSERT_EQ(printed.size(), 7u);
    EXPECT_EQ(printed[0], "2\tpoison\tcurse");
    EXPECT_EQ(printed[1], "poison\ttoan\t0\ttrue\tfalse\t1\tcurse");
    EXPECT_EQ(printed[2], "false") << "one not there is no failure";
    EXPECT_EQ(printed[3], "nil\tgame.player.status_remove: status is one of freeze, stamina, poison, curse or goo\tinvalid_argument");
    EXPECT_EQ(printed[4], "nil\tgame.player.status_remove: xiao is knocked out; reviving is the game's own\tfailed");
    EXPECT_EQ(printed[5], "nil\tgame.player.status_remove: character is one in the party, toan to osmond, or \"active\"\tinvalid_argument");
    EXPECT_EQ(printed[6], "0");
    EXPECT_EQ(game.ailments[0], 1 << static_cast<int>(quest::Ailment::Curse));
}

TEST_F(ScriptCalls, WaterIsSetOrRestoredWithinTheGauge) {
    Run(R"(
        local a = game.player.thirst_set({restore = 25}) print(a.character, a.previous_water, a.water, a.max_water, a.changed, a.drained_out)
        local b = game.player.thirst_set({water = -5}) print(b.water, b.drained_out, b.dried_out)
        local c = game.player.thirst_set({restore = 2.5, character = "goro"}) print(c.character, c.water, c.dried_out)
        print(game.player.thirst_set({water = 0}).changed)
        print(game.player.thirst_set({water = 1, restore = 1}))
        print(game.player.thirst_set({}))
        print(game.player.thirst_set({restore = 40000}))
        print(game.player.thirst_set({water = 0 / 0}))
        print(game.player.thirst_set({water = 5, character = "xiao"}))
    )");
    ASSERT_EQ(printed.size(), 9u);
    EXPECT_EQ(printed[0], "toan\t20\t30\t30\ttrue\tfalse") << "restored to the most";
    EXPECT_EQ(printed[1], "0\ttrue\ttrue") << "a level below 0 is 0";
    EXPECT_EQ(printed[2], "goro\t7.5\tfalse") << "fractions and all";
    EXPECT_EQ(printed[3], "false");
    EXPECT_EQ(printed[4], "nil\tgame.player.thirst_set takes exactly one of water or restore\tinvalid_argument");
    EXPECT_EQ(printed[5], "nil\tgame.player.thirst_set takes exactly one of water or restore\tinvalid_argument");
    EXPECT_EQ(printed[6], "nil\tgame.player.thirst_set: restore is a number from -32,767 to 32,767\tinvalid_argument");
    EXPECT_EQ(printed[7], "nil\tgame.player.thirst_set: water is a number from -32,767 to 32,767\tinvalid_argument");
    EXPECT_EQ(printed[8], "nil\tgame.player.thirst_set: xiao is knocked out; reviving is the game's own\tfailed");
    EXPECT_DOUBLE_EQ(game.lives[2].water, 7.5);
}

TEST_F(ScriptCalls, APlayableCharacterIsReadByID) {
    game.active = 2;
    game.ailments[2] = 1 << static_cast<int>(quest::Ailment::Goo);
    Run(R"(
        local g = game.characters.get({id = "goro"}) print(g.id, g.kind, g.character_id, g.in_party, g.active, g.hp, g.max_hp, g.water, g.max_water, g.ailments[1])
        local r = game.characters.get({id = "ruby"}) print(r.in_party, r.active)
        print(game.characters.get({id = "max"}))
        print(game.characters.get({}))
    )");
    ASSERT_EQ(printed.size(), 4u);
    EXPECT_EQ(printed[0], "goro\tplayable\t2\ttrue\ttrue\t40\t90\t5\t30\tgoo");
    EXPECT_EQ(printed[1], "false\tfalse");
    EXPECT_EQ(printed[2], "nil\tgame.characters.get: id is a playable character's, toan to osmond\tinvalid_argument");
    EXPECT_EQ(printed[3], "nil\tgame.characters.get: id is a playable character's, toan to osmond\tinvalid_argument");

    game.in_play = false;
    Run(R"(local t = game.characters.get({id = "toan"}) print(t.id, t.kind, t.character_id, t.in_party, t.hp, t.ailments))");
    ASSERT_EQ(printed.size(), 1u);
    EXPECT_EQ(printed[0], "toan\tplayable\t0\tnil\tnil\tnil") << "on the title, who they are only";
}

TEST_F(ScriptCalls, ThePlayedCharacterIsChangedWhereTheGameWouldLetThePlayer) {
    Run(R"(
        local s = game.party.set_active({id = "goro"}) print(s.previous, s.active, s.changed)
        local same = game.party.set_active({id = "toan"}) print(same.previous, same.active, same.changed)
        print(game.party.set_active({id = "xiao"}))
        print(game.party.set_active({id = "ruby"}))
        print(game.party.set_active({id = "max"}))
        print(game.party.active().id)
    )");
    ASSERT_EQ(printed.size(), 6u);
    EXPECT_EQ(printed[0], "toan\tgoro\ttrue");
    EXPECT_EQ(printed[1], "toan\ttoan\tfalse");
    EXPECT_EQ(printed[2], "nil\tgame.party.set_active: xiao is knocked out\tfailed");
    EXPECT_EQ(printed[3], "nil\tgame.party.set_active: ruby hasn't joined the party\tfailed");
    EXPECT_EQ(printed[4], "nil\tgame.party.set_active: id is a character's, toan to osmond\tinvalid_argument");
    EXPECT_EQ(printed[5], "toan") << "the change is the game's to make, at its next frame of play";
    ASSERT_EQ(game.asked.size(), 2u);
    EXPECT_EQ(game.asked[0].first, 2);
    EXPECT_EQ(game.asked[1].first, 0) << "asking for the character being played calls a change off";
    EXPECT_FALSE(game.asked[0].second.empty()) << "the pack whose call asked";
    EXPECT_EQ(game.asked[0].second, game.asked[1].second);

    const std::pair<quest::Switch, std::string_view> refusals[] = {
        {quest::Switch::NotInDungeon,   "characters are changed in a dungeon only"                },
        {quest::Switch::Busy,           "the character being played is in the middle of an action"},
        {quest::Switch::RestrictedZone, "the party can't be changed in this part of the floor"    },
        {quest::Switch::OsmondGround,   "osmond can't be changed where he stands"                 },
    };
    for (const auto &[refusal, message] : refusals) {
        game.refusal = refusal;
        Run(R"(print(game.party.set_active({id = "goro"})))");
        ASSERT_EQ(printed.size(), 1u);
        EXPECT_EQ(printed[0], std::format("nil\tgame.party.set_active: {}\tfailed", message));
    }
    EXPECT_EQ(game.asked.size(), 2u) << "nothing asked where the game refuses";
    game.refusal = quest::Switch::NotInDungeon;
    Run(R"(print(game.party.set_active({id = "toan"})))");
    ASSERT_EQ(printed.size(), 1u);
    EXPECT_EQ(printed[0], "nil\tgame.party.set_active: characters are changed in a dungeon only\tfailed") << "even the one being played";

    game.refusal = quest::Switch::Allowed;
    game.free_play = false;
    Run(R"(
        print(game.party.set_active({id = "goro"}))
        print(game.player.status_remove({status = "curse"}))
        print(game.player.thirst_set({water = 3}))
        print(game.characters.get({id = "toan"}).hp)
    )");
    ASSERT_EQ(printed.size(), 4u);
    EXPECT_TRUE(printed[0].ends_with("phase_violation"));
    EXPECT_TRUE(printed[1].ends_with("phase_violation"));
    EXPECT_TRUE(printed[2].ends_with("phase_violation"));
    EXPECT_EQ(printed[3], "50");
}

// entities.* and physics.query on the combat framework's handles (docs/SCRIPTING.md): live monsters read, their stats set within range,
// shoved, and found within a sphere; a stale handle an answer to get and a failure to the rest.
TEST_F(ScriptCalls, LiveMonstersAreReadSetShovedAndFoundByHandle) {
    const struct Reset {
        ~Reset() { combat::ReleaseAll(); }
    } reset;
    const int skeleton = enemies::SpeciesEntry("vanilla:skeleton_soldier");
    combat::MonsterStarted(2, skeleton, "e03a");
    combat::MonsterStarted(5, skeleton, "e03a");
    const int first = combat::EnemyAt(2)->handle;
    const int second = combat::EnemyAt(5)->handle;
    game.monsters[2] = {.hp = 30, .max_hp = 40, .defense = 3, .reward_exp = 4, .reward_money = 6, .drop_item = -1, .x = 10.0f, .y = 0.0f, .z = 20.0f};
    game.monsters[5] = {.hp = 40, .max_hp = 40, .defense = 3, .reward_exp = 4, .reward_money = 6, .drop_item = -1, .x = 300.0f, .y = 0.0f, .z = 0.0f};
    Run(std::format(R"(
        local q = game.entities.query()
        print(q.type, q.count, q.entities[1].id, q.entities[1].slot, q.entities[1].species, q.entities[1].health.current, q.entities[1].position.z)
        local e = game.entities.get({0})
        print(e.status, e.health.maximum, e.combat.defense, e.drop_item, e.state)
        print(game.entities.get({{id = {1}}}).slot)
        local s = assert(game.entities.set_stats({{entity = {0}, max_hp = 80, defense = 9, drop_item = "vanilla:bread"}}))
        print(s.changed, s.previous.max_hp, s.stats.max_hp, s.stats.hp, s.stats.defense, s.stats.drop_item)
        print(game.entities.set_stats({{entity = {0}, hp = 81}}))
        print(game.entities.set_stats({{entity = {0}}}))
        local k = assert(game.entities.knockback({{entity = {0}, direction = {{x = 0, z = 2}}, speed = 99}}))
        print(k.speed)
        print(game.entities.knockback({{entity = {0}, direction = {{x = 0, z = 0}}, speed = 5}}))
        local p = game.physics.query({{shape = "sphere", center = {{x = 0, y = 0, z = 0}}, radius = 50}})
        print(p.count, p.matches[1].entity, math.floor(p.matches[1].distance))
        print(game.entities.query({{type = "npc"}}))
    )", first, second));
    ASSERT_EQ(printed.size(), 10u);
    EXPECT_EQ(printed[0], std::format("monster\t2\t{}\t2\tvanilla:skeleton_soldier\t30\t20", first));
    EXPECT_EQ(printed[1], "alive\t40\t3\tnone\tstanding");
    EXPECT_EQ(printed[2], "5");
    EXPECT_EQ(printed[3], "true\t40\t80\t60\t9\tvanilla:bread") << "a most alone keeps the monster's share of life";
    EXPECT_EQ(printed[4], "nil\tgame.entities.set_stats: hp 81 is more than the monster's most, 80\tinvalid_argument");
    EXPECT_TRUE(printed[5].starts_with("nil\tgame.entities.set_stats: give at least one")) << printed[5];
    EXPECT_EQ(printed[6], "40") << "clamped to 40";
    ASSERT_EQ(game.knocked.size(), 1u);
    EXPECT_FLOAT_EQ(std::get<3>(game.knocked[0]), 40.0f);
    EXPECT_TRUE(printed[7].contains("invalid_argument")) << printed[7];
    EXPECT_EQ(printed[8], std::format("1\t{}\t22", first)) << "only the one within 50";
    EXPECT_TRUE(printed[9].contains("invalid_argument")) << printed[9];

    // A table naming itself as its id is no handle (nothing followed further); a held monster isn't shoved, its reaction keeping it still.
    combat::Ask(5, {.kind = combat::Request::Kind::Hold});
    Run(std::format(R"(
        local t = {{}}
        t.id = t
        print(game.entities.get(t))
        print(game.entities.knockback({{entity = {0}, direction = {{x = 1e39, z = 0}}, speed = 5}}))
    )", second));
    ASSERT_EQ(printed.size(), 2u);
    EXPECT_TRUE(printed[0].ends_with("invalid_argument")) << printed[0];
    EXPECT_TRUE(printed[1].ends_with("failed")) << printed[1];
    combat::Ask(5, {.kind = combat::Request::Kind::Release});
    (void)combat::TakeRequest(5);
    Run(std::format(R"(
        print(game.entities.knockback({{entity = {0}, direction = {{x = 1e39, z = 1e38}}, speed = 5}}).speed)
    )", second));
    ASSERT_EQ(game.knocked.size(), 2u);
    EXPECT_NEAR(std::get<1>(game.knocked[1]), 0.995f, 0.001f) << "a huge direction made of length 1, not infinities";
    EXPECT_NEAR(std::get<2>(game.knocked[1]), 0.0995f, 0.001f);

    // A script's damage waits for the monster's tick, added up; a status lengthens its timer, a slow refused under a stop.
    Run(std::format(R"(
        local d = assert(game.combat.damage({{entity = {0}, amount = 12}}))
        print(d.amount, d.waiting, d.hp, d.queued)
        print(game.combat.damage({{entity = {0}, amount = 5}}).waiting)
        print(game.combat.damage({{entity = {0}, amount = 0}}))
        local st = assert(game.combat.status_add({{entity = {0}, status = "stop", duration_frames = 60}}))
        print(st.status, st.duration_frames, st.previous_frames, st.changed)
        print(game.combat.status_add({{entity = {0}, status = "stop", duration_frames = 30}}).duration_frames)
        print(game.combat.status_add({{entity = {0}, status = "slow", duration_frames = 30}}))
        print(game.combat.status_add({{entity = {0}, status = "haste", duration_frames = 30}}))
    )", second));
    ASSERT_EQ(printed.size(), 7u);
    EXPECT_EQ(printed[0], "12\t12\t40\ttrue");
    EXPECT_EQ(printed[1], "17") << "added to what waits";
    EXPECT_TRUE(printed[2].ends_with("invalid_argument")) << printed[2];
    EXPECT_EQ(printed[3], "stop\t60\t0\ttrue");
    EXPECT_EQ(printed[4], "60") << "never shortened";
    EXPECT_TRUE(printed[5].ends_with("failed")) << printed[5];
    EXPECT_TRUE(printed[6].ends_with("invalid_argument")) << printed[6];
    EXPECT_EQ(combat::TakeDamage(5), 17) << "what the monster's tick takes";
    EXPECT_EQ(combat::TakeDamage(5), 0);

    // Its monster gone: get says expired, the others fail.
    combat::MonsterGone(2);
    game.monsters.erase(2);
    Run(std::format(R"(
        print(game.entities.get({0}).status)
        print(game.entities.set_stats({{entity = {0}, defense = 1}}))
    )", first));
    ASSERT_EQ(printed.size(), 2u);
    EXPECT_EQ(printed[0], "expired");
    EXPECT_TRUE(printed[1].ends_with("not_found")) << printed[1];
}

// The save's own game: an ailment cured as a cure item cures it, the freeze and stamina timer stopped where neither is left; and a
// change of character refused as the quick change refuses it.
TEST(ScriptCallsSave, TheSavesAilmentsAreCuredAndAChangeRefusedAsTheGameDoes) {
    quest::QuestHostSetup();
    alignas(64) static game::CSaveData save;
    save = {};
    game::SaveData = &save;
    const int saved_mode = game::mode;
    const int saved_task = game::gameTask;

    const struct Reset {
        int mode;
        int task;

        ~Reset() {
            game::SaveData = nullptr;
            game::UserStatus = nullptr;
            game::mode = mode;
            game::gameTask = task;
            game::BtActStatus = {};
        }
    } reset{saved_mode, saved_task};

    game::CDngStatusData &status = *save.GetDngStatus();
    quest::IGame         &real = *quest::Game();
    status.party_size = 3;
    for (int chara = 0; chara < 6; chara++) {
        status.hp[chara] = 50;
        status.max_hp[chara] = 50;
    }

    status.ailments[0] = game::AILMENT_FREEZE | game::AILMENT_CURSE;
    status.ailment_frames[0] = 200;
    EXPECT_EQ(real.Ailments(0), (1 << static_cast<int>(quest::Ailment::Freeze)) | (1 << static_cast<int>(quest::Ailment::Curse)));
    EXPECT_FALSE(real.CureAilment(0, quest::Ailment::Poison));
    EXPECT_EQ(status.ailment_frames[0], 200);
    EXPECT_TRUE(real.CureAilment(0, quest::Ailment::Freeze));
    EXPECT_EQ(status.ailments[0], game::AILMENT_CURSE);
    EXPECT_EQ(status.ailment_frames[0], 0) << "no timed ailment left";
    status.ailments[1] = game::AILMENT_STAMINA | game::AILMENT_POISON;
    status.ailment_frames[1] = 900;
    EXPECT_TRUE(real.CureAilment(1, quest::Ailment::Poison));
    EXPECT_EQ(status.ailment_frames[1], 900) << "the Stamina Drink's time runs on";

    EXPECT_EQ(real.SwitchRefusal(1), quest::Switch::NotInDungeon);
    game::mode = game::GAME_MODE_DUNGEON;
    game::UserStatus = &status;
    game::gameTask = game::GAME_TASK_PLAY;
    status.cur_chara = 0;
    status.res_limit_zone_current = game::RES_LIMIT_ZONE_NONE;
    EXPECT_EQ(real.SwitchRefusal(1), quest::Switch::Allowed);
    EXPECT_EQ(real.SwitchRefusal(3), quest::Switch::NotInParty);
    status.hp[2] = 0;
    EXPECT_EQ(real.SwitchRefusal(2), quest::Switch::KnockedOut);
    status.hp[2] = 50;
    status.ailments[2] = game::AILMENT_KNOCKED_OUT;
    EXPECT_EQ(real.SwitchRefusal(2), quest::Switch::KnockedOut);
    game::BtActStatus.action_on = 1;
    EXPECT_EQ(real.SwitchRefusal(1), quest::Switch::Busy);
    game::BtActStatus.action_on = 0;
    game::gameTask = game::GAME_TASK_CHARA_CHANGED;
    EXPECT_EQ(real.SwitchRefusal(1), quest::Switch::Busy);
    game::gameTask = game::GAME_TASK_PLAY;
    status.res_limit_zone_current = 2;
    EXPECT_EQ(real.SwitchRefusal(1), quest::Switch::RestrictedZone);

    // Refused when the frame comes, a change asked is dropped, not kept for later.
    real.AskSwitch(1, "test");
    EXPECT_FALSE(dungeon::MakeAskedSwitch());
    status.res_limit_zone_current = game::RES_LIMIT_ZONE_NONE;
    EXPECT_FALSE(dungeon::MakeAskedSwitch()) << "asked once";
    status.cur_chara = game::CHARA_OSMOND;
    status.party_size = 6;
    game::BtActStatus.ground_kind = 10;
    EXPECT_EQ(real.SwitchRefusal(1), quest::Switch::OsmondGround);
}

TEST_F(ScriptCalls, AShopsGoodsAreReadAsItsDocumentsLeaveThem) {
    shop::LoadStock();
    const shop::Stock *gaffer = shop::Find("vanilla:gaffer");
    ASSERT_NE(gaffer, nullptr);
    const std::vector<shop::Good> goods = shop::OnSale(*gaffer);
    ASSERT_FALSE(goods.empty());
    const std::optional<shop::Prices> own = shop::ItemPrices(goods[0].item);
    ASSERT_TRUE(own.has_value());
    Run(R"(
        local s = game.shops.get({id = "vanilla:gaffer"}) print(s.id, s.shop_no, s.keeper, s.currency, s.item_count, #s.items)
        local first = s.items[1] print(first.slot, first.id, first.buy_price, first.sell_price)
        print(game.shops.get({shop_no = 13}).id)
        print(game.shops.get({}))
        print(game.shops.get({id = "vanilla:gaffer", shop_no = 0}))
        print(game.shops.get({id = "vanilla:nobody"}))
        print(game.shops.get({shop_no = 18}))
    )");
    ASSERT_EQ(printed.size(), 7u);
    EXPECT_EQ(printed[0], std::format("vanilla:gaffer\t0\t{}\tgilda\t{}\t{}", gaffer->keeper, goods.size(), goods.size()));
    EXPECT_EQ(printed[1], std::format("0\t{}\t{}\t{}", item::Find(goods[0].item)->id, goods[0].price >= 0 ? goods[0].price : own->buy, own->sell));
    EXPECT_EQ(printed[2], "vanilla:gaffer_early");
    EXPECT_EQ(printed[3], "nil\tgame.shops.get takes exactly one of id or shop_no\tinvalid_argument");
    EXPECT_EQ(printed[4], "nil\tgame.shops.get takes exactly one of id or shop_no\tinvalid_argument");
    EXPECT_EQ(printed[5], "nil\tgame.shops.get: id is a shop's ID, as vanilla:gaffer\tinvalid_argument");
    EXPECT_EQ(printed[6], "nil\tgame.shops.get: shop_no is a whole number from 0 to 17\tinvalid_argument");
}

TEST_F(ScriptCalls, ADungeonIsReadByID) {
    enemies::LoadFloors();
    game.deepest[1] = 4;
    game.deepest[2] = -1;
    game.deepest[5] = 25; // the final battle's list
    Run(R"(
        local d = game.dungeons.get({id = "vanilla:wise_owl_forest"}) print(d.id, d.native_id, d.floor_count, d.deepest_floor_reached, d.started)
        local s = game.dungeons.get({id = "vanilla:shipwreck"}) print(s.native_id, s.deepest_floor_reached, s.started)
        print(game.dungeons.get({id = "wise_owl_forest"}))
        local g = game.dungeons.get({id = "vanilla:gallery_of_time"}) print(g.floor_count, g.deepest_floor_reached)
    )");
    ASSERT_EQ(printed.size(), 4u);
    EXPECT_EQ(printed[3], "25\t25") << "the final battle's list counts as the last floor, as the floor select counts it";
    EXPECT_EQ(printed[0], std::format("vanilla:wise_owl_forest\t1\t{}\t5\ttrue", enemies::FloorCount(1))) << "floors counted from 1, as the floor select";
    EXPECT_EQ(printed[1], "2\tnil\tfalse") << "never entered";
    EXPECT_EQ(printed[2], "nil\tgame.dungeons.get: id is a dungeon's ID, as vanilla:divine_beast_cave\tinvalid_argument");
    EXPECT_GT(enemies::FloorCount(1), 0);

    Run(R"(
        local counts = {}
        for _, id in {"vanilla:divine_beast_cave", "vanilla:wise_owl_forest", "vanilla:shipwreck", "vanilla:sun_and_moon_temple", "vanilla:moon_sea", "vanilla:gallery_of_time", "vanilla:demon_shaft"} do
            table.insert(counts, game.dungeons.get({id = id}).floor_count)
        end
        print(table.concat(counts, " "))
    )");
    ASSERT_EQ(printed.size(), 1u);
    EXPECT_EQ(printed[0], "15 17 18 18 15 25 100") << "as each floor select shows them, the Gallery of Time's final battle not among them";

    game.in_play = false;
    Run(R"(local d = game.dungeons.get({id = "vanilla:wise_owl_forest"}) print(d.native_id, d.deepest_floor_reached, d.started))");
    ASSERT_EQ(printed.size(), 1u);
    EXPECT_EQ(printed[0], "1\tnil\tnil");
}

TEST_F(ScriptCalls, ASeedIsKeptForTheNextFloorBuiltOnce) {
    dungeon::SetKeptSeed(std::nullopt);
    Run(R"(
        local a = game.dungeons.set_seed({seed = 4242}) print(a.seed, a.previous)
        local b = game.dungeons.set_seed({seed = 7}) print(b.seed, b.previous)
        print(game.dungeons.set_seed({seed = -1}))
        print(game.dungeons.set_seed({seed = 1.5}))
        print(game.dungeons.set_seed({size = 3}))
    )");
    ASSERT_EQ(printed.size(), 5u);
    EXPECT_EQ(printed[0], "4242\trandom");
    EXPECT_EQ(printed[1], "7\t4242");
    EXPECT_EQ(printed[2], "nil\tgame.dungeons.set_seed: seed is a whole number from 0 to 2147483647\tinvalid_argument");
    EXPECT_EQ(printed[3], "nil\tgame.dungeons.set_seed: seed is a whole number from 0 to 2147483647\tinvalid_argument");
    EXPECT_TRUE(printed[4].starts_with("nil\t")) << "a field it doesn't take";
    EXPECT_EQ(dungeon::KeptSeed(), 7) << "a refused call changes nothing";
    // The floor built takes it, once.
    EXPECT_EQ(dungeon::TakeKeptSeed(), 7);
    EXPECT_EQ(dungeon::TakeKeptSeed(), std::nullopt);
    Run(R"(game.dungeons.set_seed({seed = 9}) local c = game.dungeons.set_seed({}) print(c.seed, c.previous))");
    ASSERT_EQ(printed.size(), 1u);
    EXPECT_EQ(printed[0], "random\t9") << "{} drops a seed not yet used";
    EXPECT_EQ(dungeon::KeptSeed(), std::nullopt);

    game.in_play = false;
    Run(R"(print(game.dungeons.set_seed({seed = 1})))");
    ASSERT_EQ(printed.size(), 1u);
    EXPECT_TRUE(printed[0].starts_with("nil\t")) << "only while a save is played";
    EXPECT_EQ(dungeon::KeptSeed(), std::nullopt);
}

TEST_F(ScriptCalls, ABossCardShowsInADungeonOneAtATime) {
    // The bosses' name font letters it: with no font, the card is refused.
    ASSERT_TRUE(text::capfont::Load(std::filesystem::path(__FILE__).parent_path().parent_path().parent_path().parent_path() / "tools/font/ChronicleSharp-Bold.ttf"));
    ASSERT_TRUE(text::caption::BossReady());
    ui::boss_caption::ClearScript();
    game.dungeon = -1;
    Run(R"(print(game.ui.boss_card({name = "DRAN"})))");
    ASSERT_EQ(printed.size(), 1u);
    EXPECT_EQ(printed[0], "nil\tgame.ui.boss_card: a boss's card shows in a dungeon only\tfailed");
    game.dungeon = 0;
    Run(R"(
        local r = game.ui.boss_card({kicker = "DIVINE BEAST", name = "DRAN", epithet = "OF THE OLD CAVE"}) print(r.frames)
        print(game.ui.boss_card({name = "AGAIN", frames = 60}))
        print(game.ui.boss_card({name = ""}))
        print(game.ui.boss_card({name = "DRAN", frames = 10}))
        print(game.ui.boss_card({name = string.rep("X", 41)}))
    )");
    ASSERT_EQ(printed.size(), 5u);
    EXPECT_EQ(printed[0], "180") << "the default";
    EXPECT_EQ(printed[1], "nil\tgame.ui.boss_card: a card is waiting or showing already; try again once it has gone\tfailed");
    EXPECT_TRUE(printed[2].ends_with("invalid_argument")) << "a name of nothing";
    EXPECT_EQ(printed[3], "nil\tgame.ui.boss_card: frames is a whole number from 30 to 600\tinvalid_argument");
    EXPECT_TRUE(printed[4].ends_with("invalid_argument")) << "a name past 40 bytes";
    // Shown once the player walks freely, for its frames, play held.
    EXPECT_TRUE(ui::boss_caption::Busy());
    ASSERT_TRUE(ui::boss_caption::BeginDungeon());
    EXPECT_FALSE(ui::boss_caption::BeginDungeon()) << "already showing";
    int ticks = 1;
    while (ui::boss_caption::StepDungeon()) {
        ticks++;
    }
    EXPECT_EQ(ticks, 180);
    EXPECT_FALSE(ui::boss_caption::Busy());
    // A pack's scripts stopping take its card away.
    Run(R"(game.ui.boss_card({name = "DRAN", frames = 30}))", "carder");
    ui::boss_caption::RemovePack("another");
    EXPECT_TRUE(ui::boss_caption::Busy()) << "another pack's going leaves it";
    ui::boss_caption::RemovePack("carder");
    EXPECT_FALSE(ui::boss_caption::Busy());
    // Leaving the dungeon forgets one waiting; the dungeon starting again keeps it, to show once the player walks freely.
    Run(R"(game.ui.boss_card({name = "DRAN"}))", "leaver");
    ASSERT_TRUE(ui::boss_caption::BeginDungeon());
    ui::boss_caption::ModeStarts(true);
    EXPECT_TRUE(ui::boss_caption::Busy());
    EXPECT_TRUE(ui::boss_caption::BeginDungeon()) << "shown again from its start";
    ui::boss_caption::ModeStarts(false);
    EXPECT_FALSE(ui::boss_caption::Busy());
    ui::boss_caption::ClearScript();
}

TEST_F(ScriptCalls, TheNumberedSaveBeingPlayed) {
    game.slot = 3;
    Run("print(game.save.slot_id().slot_id)");
    EXPECT_EQ(printed, std::vector<std::string>{"3"});
    game.slot = 0;
    Run("print(game.save.slot_id().slot_id)");
    EXPECT_EQ(printed, std::vector<std::string>{"nil"}) << "a new game, or the autosave";
    game.slot = 3;
    game.in_play = false;
    Run("print(game.save.slot_id().slot_id)");
    EXPECT_EQ(printed, std::vector<std::string>{"nil"}) << "the title";
}

TEST_F(ScriptCalls, TheCharacterBeingPlayed) {
    game.slot = 2;
    game.character = 4;
    Run("local s = game.save.slot_id() print(s.slot_id, s.character)");
    EXPECT_EQ(printed, std::vector<std::string>{"2\t4"});
    game.slot = 0;
    game.character = 0;
    Run("print(game.save.slot_id().character)");
    EXPECT_EQ(printed, std::vector<std::string>{"nil"}) << "a new game not saved yet";
    game.character = 4;
    game.in_play = false;
    Run("print(game.save.slot_id().character)");
    EXPECT_EQ(printed, std::vector<std::string>{"nil"}) << "the title";
}

TEST_F(ScriptCalls, APacksQuestsAreReadStartedAndAdvancedOnTheirStagesAndNumbers) {
    quest::Clear();

    const struct Forget {
        ~Forget() { quest::Clear(); }
    } forget;

    quest::Register(quest::Builder("q1:errand").Stages({"hidden", "asked", "done"}).Advance("asked", quest::VarAtLeast("found", 3), "done").Build());
    quest::Register(quest::Builder("q1:other").Stages({"start", "middle", "end"}).Build());
    quest::Register(quest::Builder("q1:single").Stages({"only"}).Build());
    quest::Register(quest::Builder("other:theirs").Stages({"a", "b"}).Build());
    quest::Register(quest::Builder("mayor_x").Stages({"a", "b"}).Build());
    Run(R"(
        local all = game.quests.get() print(#all.quests, all.quests[1].id, all.quests[1].status, all.quests[1].stages[3], all.quests[2].id)
        local theirs = game.quests.get({id = "other:theirs"}) print(theirs.id, theirs.stage, theirs.status)
        print(game.quests.get({id = "nobody:quest"}))
        print(game.quests.advance({id = "other:theirs", objective = "x"}))
        print(game.quests.start({id = "mayor_x"}))
        local s = game.quests.start({id = "q1:errand"}) print(s.id, s.stage, s.status, s.idempotent)
        print(game.quests.start({id = "q1:errand"}).idempotent)
        local a = game.quests.advance({id = "q1:errand", objective = "found", amount = 2}) print(a.progress, a.advanced, a.stage, a.status)
        local b = game.quests.advance({id = "q1:errand", objective = "found"}) print(b.progress, b.advanced, b.stage, b.status)
        print(game.quests.get({id = "q1:errand"}).vars.found)
        print(game.quests.advance({id = "q1:errand", objective = "found"}))
        print(game.quests.start({id = "q1:errand"}))
        print(game.quests.start({id = "q1:other", stage = "start"}))
        print(game.quests.start({id = "q1:other", stage = "end"}).status)
        print(game.quests.start({id = "q1:single"}))
        print(game.quests.advance({id = "q1:other", objective = "bad name!"}))
        print(game.quests.advance({id = "q1:other", objective = "n", amount = 0}))
        print(game.quests.start({id = "q1:missing"}))
    )",
        "q1");
    ASSERT_EQ(printed.size(), 18u);
    EXPECT_EQ(printed[0], "3\tq1:errand\tregistered\tdone\tq1:other") << "this pack's own, in the order registered";
    EXPECT_EQ(printed[1], "other:theirs\ta\tregistered") << "any quest may be read";
    EXPECT_EQ(printed[2], "nil\tgame.quests.get: id is a quest's ID, as mypack:lost_ring\tinvalid_argument");
    EXPECT_EQ(printed[3], "nil\tgame.quests.advance: other:theirs isn't this pack's quest; a pack changes only its own, q1:...\tinvalid_argument");
    EXPECT_EQ(printed[4], "nil\tgame.quests.start: mayor_x isn't this pack's quest; a pack changes only its own, q1:...\tinvalid_argument");
    EXPECT_EQ(printed[5], "q1:errand\tasked\tactive\tfalse");
    EXPECT_EQ(printed[6], "true");
    EXPECT_EQ(printed[7], "2\t2\tasked\tactive");
    EXPECT_EQ(printed[8], "3\t1\tdone\tcompleted") << "the quest's rule applies at once";
    EXPECT_EQ(printed[9], "3");
    EXPECT_EQ(printed[10], "nil\tgame.quests.advance: q1:errand is completed\tfailed");
    EXPECT_EQ(printed[11], "nil\tgame.quests.start: q1:errand is completed\tfailed");
    EXPECT_EQ(printed[12], "nil\tgame.quests.start: stage is one of q1:other's stages after its first\tinvalid_argument");
    EXPECT_EQ(printed[13], "completed") << "started straight to its last stage";
    EXPECT_EQ(printed[14], "nil\tgame.quests.start: q1:single has one stage; there's nothing to start\tfailed");
    EXPECT_EQ(printed[15], "nil\tgame.quests.advance: objective is one of the quest's numbers, 1 to 64 of a-z, A-Z, 0-9, _, . and -\tinvalid_argument");
    EXPECT_EQ(printed[16], "nil\tgame.quests.advance: amount is a whole number from 1 to 1000000000\tinvalid_argument");
    EXPECT_EQ(printed[17], "nil\tgame.quests.start: q1:missing isn't registered (no such quest document loaded)\tfailed");
    EXPECT_EQ(quest::FindProgress("other:theirs")->stage, "a");

    game.free_play = false;
    Run(R"(
        print(game.quests.advance({id = "q1:other", objective = "n"}))
        print(#game.quests.get().quests)
    )",
        "q1");
    ASSERT_EQ(printed.size(), 2u);
    EXPECT_TRUE(printed[0].ends_with("phase_violation"));
    EXPECT_EQ(printed[1], "3");
}

// A burst plays where it's asked, drawn only, at most four a pack a tick (those refused for their arguments not counted; another pack
// has its own four); off a dungeon floor it fails.
TEST_F(ScriptCalls, ABurstPlaysAtAPointFourAPackATick) {
    Run(R"(
        print(game.effects.burst({kind = "sparks", position = {x = 1, y = 2, z = 3}, scale = 2}).kind)
        print(game.effects.burst({kind = "heal", position = {x = 0, y = 0, z = 0}}).kind)
        print(game.effects.burst({kind = "smoke", position = {x = 0, y = 0, z = 0}}))
        print(game.effects.burst({kind = "impact", position = {x = 0, y = 0}}))
        print(game.effects.burst({kind = "impact", position = {x = 0, y = 0, z = 0}, scale = 5}))
        for i = 3, 4 do
            game.effects.burst({kind = "impact", position = {x = i, y = 0, z = 0}})
        end
        print(game.effects.burst({kind = "guard", position = {x = 0, y = 0, z = 0}}))
        game.runtime.wait(1)
        print(game.effects.burst({kind = "explosion", position = {x = 0, y = 0, z = 0}}).kind)
    )", "bursts");
    ASSERT_EQ(printed.size(), 6u);
    EXPECT_EQ(printed[0], "sparks");
    EXPECT_EQ(printed[1], "heal");
    EXPECT_EQ(printed[2], "nil\tgame.effects.burst: kind is \"explosion\", \"heal\", \"sparks\", \"guard\" or \"impact\"\tinvalid_argument");
    EXPECT_EQ(printed[3], "nil\tgame.effects.burst: position is {x, y, z}, each within 1e+06\tinvalid_argument");
    EXPECT_EQ(printed[4], "nil\tgame.effects.burst: scale is a number from 0.1 to 4\tinvalid_argument");
    EXPECT_EQ(printed[5], "nil\tgame.effects.burst: a pack plays at most 4 bursts a tick\tfailed");
    ASSERT_EQ(game.bursts.size(), 4u);
    EXPECT_EQ(game.bursts[0].kind, quest::Burst::Sparks);
    EXPECT_FLOAT_EQ(game.bursts[0].z, 3.0f);
    EXPECT_FLOAT_EQ(game.bursts[0].scale, 2.0f);
    EXPECT_EQ(game.bursts[1].kind, quest::Burst::Heal);
    EXPECT_FLOAT_EQ(game.bursts[1].scale, 1.0f) << "scale 1 unless given";
    EXPECT_EQ(game.bursts[3].kind, quest::Burst::Impact);

    // Another pack, the same tick.
    Run(R"(print(game.effects.burst({kind = "sparks", position = {x = 0, y = 0, z = 0}}).kind))", "bursts_too");
    ASSERT_EQ(printed.size(), 1u);
    EXPECT_EQ(printed[0], "sparks") << "its own four";
    ASSERT_EQ(game.bursts.size(), 5u);

    printed.clear();
    host.Deliver();
    ASSERT_EQ(printed.size(), 1u);
    EXPECT_EQ(printed[0], "explosion") << "the next tick's own four";
    ASSERT_EQ(game.bursts.size(), 6u);
    EXPECT_EQ(game.bursts[5].kind, quest::Burst::Explosion);

    game.on_floor = false;
    Run(R"(print(game.effects.burst({kind = "explosion", position = {x = 0, y = 0, z = 0}})))");
    ASSERT_EQ(printed.size(), 1u);
    EXPECT_EQ(printed[0], "nil\tgame.effects.burst: no dungeon floor is under the player's control, or this floor has no bomb's picture\tfailed");

    // As the game starts there's no game to ask.
    quest::SetGame(nullptr);
    Run(R"(print(game.effects.burst({kind = "heal", position = {x = 0, y = 0, z = 0}})))");
    quest::SetGame(&game);
    ASSERT_EQ(printed.size(), 1u);
    EXPECT_EQ(printed[0], "nil\tgame.effects.burst: no dungeon floor is under the player's control\tfailed");
}

// A transition names a town or a dungeon by ID (or the game's bare name), asked while the player walks freely; where the player is asks
// nothing, and a place the world map doesn't offer, or a call from outside a town's ground, fails.
TEST_F(ScriptCalls, ATransitionGoesToATownOrDungeonTheWorldMapOffers) {
    Run(R"(
        local t = assert(game.world.transition({id = "vanilla:queens"}))
        print(t.id, t.context, t.queued, t.changed)
        print(game.world.transition({id = "wise_owl_forest"}).context)
        print(game.world.transition({id = "vanilla:brownboo"}))
        print(game.world.transition({id = 3}))
    )");
    ASSERT_EQ(printed.size(), 4u);
    EXPECT_EQ(printed[0], "vanilla:queens\ttown\ttrue\ttrue");
    EXPECT_EQ(printed[1], "dungeon");
    EXPECT_EQ(printed[2], "nil\tgame.world.transition: vanilla:brownboo is no town or dungeon\tinvalid_argument");
    EXPECT_TRUE(printed[3].ends_with("invalid_argument")) << printed[3];
    EXPECT_EQ(game.transitions, (std::vector<std::pair<quest::TransitionTo, int>>{{quest::TransitionTo::Town, 2}, {quest::TransitionTo::Dungeon, 1}}));

    game.transition_answer = quest::Transition::Here;
    Run(R"(local t = game.world.transition({id = "vanilla:norune"}) print(t.queued, t.changed))");
    EXPECT_EQ(printed, (std::vector<std::string>{"false\tfalse"}));
    game.transition_answer = quest::Transition::NotOffered;
    Run(R"(print(game.world.transition({id = "vanilla:demon_shaft"})))");
    EXPECT_EQ(printed, (std::vector<std::string>{"nil\tgame.world.transition: the world map doesn't offer vanilla:demon_shaft now\tfailed"}));
    game.transition_answer = quest::Transition::NotInTown;
    Run(R"(print(game.world.transition({id = "vanilla:norune"})))");
    ASSERT_EQ(printed.size(), 1u);
    EXPECT_TRUE(printed[0].ends_with("failed")) << printed[0];

    game.free_play = false;
    Run(R"(print(game.world.transition({id = "vanilla:norune"})))");
    ASSERT_EQ(printed.size(), 1u);
    EXPECT_TRUE(printed[0].ends_with("phase_violation")) << printed[0];
}

// What the game offers, by name: a call with or without game., an event by its name or Jeffie's alias, a hook by its ID, an attached
// script's handler or decision; anything else isn't offered. The list holds every one, each as Jeffie's records begin.
TEST_F(ScriptCalls, WhatTheGameOffersIsAskedByNameAndListed) {
    Run(R"(
        local function say(path)
            local r = game.api.supports(path)
            print(r.path, r.supported, r.status, r.kind, r.reason)
        end
        say("items.give")
        say("game.items.give")
        say("game.enemy_defeated")
        say("runtime.started")
        say("vanilla:combat.monster_damage")
        say("on_used")
        say("decide_price")
        say("georama.river_set")
        say("items.give\0x")
        print(game.api.supports(3))
        local counts = {call = 0, event = 0, hook = 0, handler = 0, decision = 0}
        local give, started, damage, used, price
        for _, entry in game.api.list() do
            assert(entry.supported == true and entry.status == "supported" and entry.reason == "")
            counts[entry.kind] += 1
            if entry.path == "items.give" then give = entry end
            if entry.path == "game.runtime.started" then started = entry end
            if entry.path == "vanilla:combat.monster_damage" then damage = entry end
            if entry.path == "on_used" then used = entry end
            if entry.path == "decide_price" then price = entry end
        end
        print(counts.call, counts.event, counts.hook, counts.handler, counts.decision)
        print(give.domain, give.operation, give.phase, give.permission, started.alias, damage.scripts)
        print(give.since, started.since, damage.since, used.since, price.since)
    )");
    ASSERT_EQ(printed.size(), 13u);
    EXPECT_EQ(printed[0], "items.give\ttrue\tsupported\tcall\t");
    EXPECT_EQ(printed[1], "game.items.give\ttrue\tsupported\tcall\t");
    EXPECT_EQ(printed[2], "game.enemy_defeated\ttrue\tsupported\tevent\t");
    EXPECT_EQ(printed[3], "runtime.started\ttrue\tsupported\tevent\t") << "Jeffie's alias";
    EXPECT_EQ(printed[4], "vanilla:combat.monster_damage\ttrue\tsupported\thook\t");
    EXPECT_EQ(printed[5], "on_used\ttrue\tsupported\thandler\t");
    EXPECT_EQ(printed[6], "decide_price\ttrue\tsupported\tdecision\t");
    EXPECT_EQ(printed[7], "georama.river_set\tfalse\tunsupported\tnil\tnot in this game (docs/MOONFACTORY.md: what stands for each of Jeffie's operations)");
    EXPECT_TRUE(printed[8].starts_with("items.give")) << printed[8];
    EXPECT_TRUE(printed[8].contains("false\tunsupported")) << "the whole string, not cut at its zero byte";
    EXPECT_TRUE(printed[9].ends_with("invalid_argument")) << printed[9];
    EXPECT_EQ(printed[10], std::format("{}\t{}\t{}\t{}\t{}", script::Calls().size(), script::Events().size(), hooks::All().size(),
                                       script::AttachHandlers().size(), script::AttachDecisions().size()));
    EXPECT_EQ(printed[11], "items\tgive\tfree\tgame.write\truntime.started\ttrue");
    EXPECT_EQ(printed[12], "1.0.0\t1.0.0\t1.0.0\t1.0.0\t1.0.0") << "each entry's version it came in";
}

// Every name offered says the game's version it came in, a release's number (X.Y.Z, no part with a leading zero): 1.0.0 or later, and,
// in a test build given a release's version (NOKTUS_RELEASE_VERSION, which CI's builds leave empty), not after that release (a release
// candidate's names are its release's).
TEST(ScriptApi, EveryNameSaysTheVersionItCameIn) {
    const auto check = [](std::string_view what, std::string_view name, std::string_view since) {
        int parts = 0;
        for (std::string_view rest = since; parts < 4;) {
            const std::size_t dot = rest.find('.');
            const std::string_view part = rest.substr(0, dot);
            EXPECT_TRUE(!part.empty() && (part.size() == 1 || part[0] != '0') && std::ranges::all_of(part, [](char c) { return c >= '0' && c <= '9'; }))
                << what << " " << name << ": " << since;
            ++parts;
            if (dot == std::string_view::npos) {
                break;
            }
            rest.remove_prefix(dot + 1);
        }
        EXPECT_EQ(parts, 3) << what << " " << name << ": " << since;
        EXPECT_GE(noktus::packs::CompareVersions(since, "1.0.0"), 0) << what << " " << name << ": " << since;
        const std::string_view release = app::ReleaseVersion();
        if (!release.empty()) {
            EXPECT_LE(noktus::packs::CompareVersions(since, release.substr(0, release.find('-'))), 0) << what << " " << name << ": " << since;
        }
    };
    for (const script::Call &call : script::Calls()) {
        check("call", std::format("{}.{}", call.domain, call.name), call.since);
    }
    for (const script::EventInfo &event : script::Events()) {
        check("event", event.name, event.since);
    }
    for (const script::AttachHandler &handler : script::AttachHandlers()) {
        check("handler", handler.name, handler.since);
    }
    for (const script::AttachDecision &decision : script::AttachDecisions()) {
        check("decision", decision.name, decision.since);
    }
    for (const hooks::Hook *hook : hooks::All()) {
        check("hook", hook->Declared().id, hook->Declared().since);
    }
}

// entities.tint and scale_set (docs/SCRIPTING.md): a tint replaces the last and counts down with the monster's ticks; a scale is the
// calling pack's, another pack's script refused, 1 giving it back, and a pack's scales given back as its scripts are suspended.
TEST_F(ScriptCalls, AMonstersTintCountsDownAndItsScaleIsTheCallingPacks) {
    const struct Reset {
        ~Reset() { combat::ReleaseAll(); }
    } reset;
    const int skeleton = enemies::SpeciesEntry("vanilla:skeleton_soldier");
    combat::MonsterStarted(3, skeleton, "e03a");
    combat::MonsterStarted(4, skeleton, "e03a");
    const int first = combat::EnemyAt(3)->handle;
    const int second = combat::EnemyAt(4)->handle;
    game.monsters[3] = {.hp = 30, .max_hp = 40, .defense = 3, .reward_exp = 4, .reward_money = 6, .drop_item = -1, .x = 0.0f, .y = 0.0f, .z = 0.0f};
    game.monsters[4] = game.monsters[3];
    Run(std::format(R"(
        local t = assert(game.entities.tint({{entity = {0}, color = {{r = 255, g = 51, b = 0}}, frames = 2}}))
        print(t.entity == {0}, t.color.r, t.color.g, t.color.b, t.frames)
        print(game.entities.tint({{entity = {0}, color = {{r = 256, g = 0, b = 0}}, frames = 2}}))
        print(game.entities.tint({{entity = {0}, color = {{r = 1, g = 0}}, frames = 2}}))
        print(game.entities.tint({{entity = {0}, color = {{r = 0, g = 0, b = 0}}, frames = 3601}}))
        local s = assert(game.entities.scale_set({{entity = {0}, scale = 2}}))
        print(s.changed, s.previous_factor, s.scale, s.owner)
        print(game.entities.scale_set({{entity = {0}, scale = 3.5}}))
    )", first), "sizer");
    ASSERT_EQ(printed.size(), 6u);
    EXPECT_EQ(printed[0], "true\t255\t51\t0\t2");
    EXPECT_TRUE(printed[1].ends_with("invalid_argument")) << printed[1];
    EXPECT_TRUE(printed[2].ends_with("invalid_argument")) << "a channel missing: " << printed[2];
    EXPECT_TRUE(printed[3].ends_with("invalid_argument")) << printed[3];
    EXPECT_EQ(printed[4], "true\t1\t2\tsizer");
    EXPECT_TRUE(printed[5].ends_with("invalid_argument")) << printed[5];
    const std::optional<combat::Tint> tint = combat::TintOf(3);
    ASSERT_TRUE(tint.has_value());
    EXPECT_FLOAT_EQ(tint->r, 1.0f);
    EXPECT_FLOAT_EQ(tint->g, 0.2f);
    EXPECT_FLOAT_EQ(tint->b, 0.0f);
    combat::StepTint(3);
    EXPECT_TRUE(combat::TintOf(3).has_value());
    combat::StepTint(3);
    EXPECT_FALSE(combat::TintOf(3).has_value()) << "its frames spent";
    ASSERT_NE(combat::ScaleOf(3), nullptr);
    EXPECT_DOUBLE_EQ(combat::ScaleOf(3)->factor, 2.0);

    // Another pack's script can't change it; the owner gives a second monster's back with 1.
    Run(std::format(R"(
        print(game.entities.scale_set({{entity = {0}, scale = 1.5}}))
        local s = assert(game.entities.scale_set({{entity = {1}, scale = 0.5}}))
        local back = assert(game.entities.scale_set({{entity = {1}, scale = 1}}))
        print(s.previous_factor, back.changed, back.previous_factor, back.scale)
    )", first, second), "other");
    ASSERT_EQ(printed.size(), 2u);
    EXPECT_TRUE(printed[0].contains("is pack sizer's") && printed[0].ends_with("failed")) << printed[0];
    EXPECT_EQ(printed[1], "1\ttrue\t0.5\t1");
    EXPECT_EQ(combat::ScaleOf(4), nullptr) << "given back";

    // A new tint replaces the last; 0 frames ends it.
    Run(std::format(R"(
        assert(game.entities.tint({{entity = {0}, color = {{r = 0, g = 0, b = 255}}, frames = 10}}))
        assert(game.entities.tint({{entity = {0}, color = {{r = 0, g = 255, b = 0}}, frames = 5}}))
        print(game.entities.scale_set({{entity = {0}, scale = 1}}).owner == "")
    )", second), "painter");
    ASSERT_EQ(printed.size(), 1u);
    EXPECT_EQ(printed[0], "true") << "no owner once given back";
    ASSERT_TRUE(combat::TintOf(4).has_value());
    EXPECT_FLOAT_EQ(combat::TintOf(4)->g, 1.0f);
    EXPECT_FLOAT_EQ(combat::TintOf(4)->b, 0.0f);
    EXPECT_EQ(combat::TintOf(4)->frames, 5);
    Run(std::format("assert(game.entities.tint({{entity = {0}, color = {{r = 0, g = 0, b = 0}}, frames = 0}}))", second), "ender");
    EXPECT_FALSE(combat::TintOf(4).has_value()) << "0 frames ends it";
    EXPECT_DOUBLE_EQ(combat::ScaleOf(3)->factor, 2.0) << "the other pack's call changed nothing";

    // A pack's scales go as its scripts are suspended; a tint or scale on no live monster fails.
    combat::ForgetScalesOf("sizer");
    EXPECT_EQ(combat::ScaleOf(3), nullptr);
    combat::MonsterGone(4);
    Run(std::format(R"(
        print(game.entities.tint({{entity = {0}, color = {{r = 0, g = 0, b = 0}}, frames = 1}}))
        print(game.entities.scale_set({{entity = {0}, scale = 2}}))
    )", second), "late");
    ASSERT_EQ(printed.size(), 2u);
    EXPECT_FALSE(printed[0].starts_with("table")) << printed[0];
    EXPECT_TRUE(printed[0].starts_with("nil")) << printed[0];
    EXPECT_TRUE(printed[1].starts_with("nil")) << printed[1];
}

// dungeons.set_modifiers and set_layout (docs/SCRIPTING.md): checked against the game's tables, each pack's kept apart, {} taking it away.
TEST_F(ScriptCalls, FloorsModifiersAndLayoutsAreAskedWithinTheGamesTables) {
    const struct Reset {
        ~Reset() { dungeon::ForgetAllRequests(); }
    } reset;
    Run(R"(
        local m = assert(game.dungeons.set_modifiers({rooms = 50, chests = -20}))
        print(m.rooms, m.monsters, m.chests, m.chest_value)
        print(game.dungeons.set_modifiers({monsters = 301}))
        print(game.dungeons.set_modifiers({chest_value = 10}))
        print(game.dungeons.set_modifiers({chest_value = 0}).rooms)
        local l = assert(game.dungeons.set_layout({rooms = 10, area = 12, room_min = 3, room_max = 5}))
        print(l.rooms, l.area, l.room_min, l.room_max, l.grid, l.room_limit)
        print(game.dungeons.set_layout({rooms = 17}))
        print(game.dungeons.set_layout({area = 10}))
        print(game.dungeons.set_layout({rooms = 4, area = 14, room_min = 6, room_max = 6}).room_max)
        print(game.dungeons.set_layout({rooms = 4, area = 6}))
        print(game.dungeons.set_layout({rooms = 4, area = 8, room_min = 4}))
    )", "builder");
    ASSERT_EQ(printed.size(), 10u);
    EXPECT_EQ(printed[0], "50\t0\t-20\t0");
    EXPECT_TRUE(printed[1].ends_with("invalid_argument")) << printed[1];
    EXPECT_TRUE(printed[2].contains("never Gilda")) << printed[2];
    EXPECT_EQ(printed[3], "0") << "{chest_value = 0} alone takes the pack's modifiers away";
    EXPECT_EQ(printed[4], "10\t12\t3\t5\t20\t16");
    EXPECT_TRUE(printed[5].ends_with("invalid_argument")) << printed[5];
    EXPECT_TRUE(printed[6].contains("rooms is needed")) << printed[6];
    EXPECT_EQ(printed[7], "6");
    EXPECT_TRUE(printed[8].ends_with("invalid_argument")) << printed[8];
    EXPECT_TRUE(printed[9].contains("hold two rooms of its smallest")) << "two rooms of 4 need 10 squares: " << printed[9];
    EXPECT_EQ(dungeon::ShapeForFloor(6).rooms, 4) << "the last layout asked";
    Run(R"(
        print(game.dungeons.set_layout({}).rooms)
    )", "other");
    EXPECT_EQ(printed[0], "4") << "another pack's {} takes its own away, not the first's";
    Run(R"(
        print(game.dungeons.set_layout({}).rooms)
    )", "builder2");
    EXPECT_EQ(printed[0], "4") << "a pack whose name begins with another's takes only its own away";
    dungeon::ForgetRequestsOf("builder");
    EXPECT_FALSE(dungeon::CurrentLayout().has_value());
}

TEST_F(ScriptCalls, AGameSoundIsPlayedByItsTableNumber) {
    game.free_play = false;
    game.silent = {3};
    Run(R"(
        print(game.audio.se_play({se = 20}).se)
        print(game.audio.se_play({se = 5, volume = 64}).se)
        print(game.audio.se_play({se = 2800}))
        print(game.audio.se_play({se = 1, volume = 200}))
        print(game.audio.se_play({se = 3}))
    )");
    ASSERT_EQ(printed.size(), 5u);
    EXPECT_EQ(printed[4], "nil\tgame.audio.se_play: 3 is no sound here (an empty row of the table, or past the end of this area's, chapter's or voices' own)\tfailed");
    EXPECT_EQ(printed[0], "20") << "in a menu too";
    EXPECT_EQ(printed[1], "5");
    EXPECT_EQ(printed[2], "nil\tgame.audio.se_play: se is a whole number from 0 to 2799\tinvalid_argument");
    EXPECT_EQ(printed[3], "nil\tgame.audio.se_play: volume is a whole number from 0 to 127\tinvalid_argument");
    EXPECT_EQ(game.sounds, (std::vector<std::pair<int, int>>{
                               {20, -1},
                               {5,  64}
    }));

    game.in_play = false;
    Run("print(game.audio.se_play({se = 20}))");
    ASSERT_EQ(printed.size(), 1u);
    EXPECT_TRUE(printed[0].ends_with("phase_violation"));
}

// The sound tables' rows a script's number may name (SndSePlayable): the game's table's own, an empty row not, and none past the end
// of the area's table (the first area's, geo, whose 199 rows end in its -128 row, picked before any area is set).
TEST(ScriptCallsSound, OnlyANumberNamingASoundHereIsPlayed) {
    EXPECT_TRUE(game::SndSePlayable(0));
    EXPECT_FALSE(game::SndSePlayable(3)) << "an empty row";
    EXPECT_FALSE(game::SndSePlayable(299)) << "past geo's end (or, with no area's table picked, an empty row of the game's)";
    EXPECT_FALSE(game::SndSePlayable(-1));
    EXPECT_FALSE(game::SndSePlayable(2800));
}

// Text the player reads may be a lang key (docs/SCRIPTING.md, "Text the player reads"): the player's language's text from the lang files,
// else the text given, else the key, its %1... filled by args; a translation too long is cut, one that isn't plain text isn't used.
TEST_F(ScriptCalls, TextThePlayerReadsMayBeALangKey) {
    ui::notices::Notices().Clear();
    ui::script_hud::Clear();
    const std::filesystem::path dir = datafix::TempDir("script_lang");
    std::filesystem::create_directories(dir);
    std::ofstream(dir / "fr_fr.json") << R"({"pack.test.ready": "Prêt, %1 pains", "pack.test.brace": "{rouge}", "pack.test.long": ")"
                                      << std::string(250, 'e') << R"("})";
    localize::LocalizeReset();
    localize::LocalizeSetDirectories({dir});
    const int language = game::LanguageCode;
    game::LanguageCode = 3;
    const struct Forget {
        std::filesystem::path dir;
        int                   language;
        ~Forget() {
            ui::notices::Notices().Clear();
            ui::script_hud::Clear();
            dialog::script_choice::Clear();
            input::pack_actions::Clear();
            ui::boss_caption::ClearScript();
            localize::LocalizeReset();
            localize::LocalizeSetDirectories({});
            game::LanguageCode = language;
            std::error_code error;
            std::filesystem::remove_all(dir, error);
        }
    } forget{dir, language};

    game.in_play = false;
    Run(R"(
        print(game.ui.notify({message = {key = "pack.test.ready", text = "Ready, %1 loaves", args = {2}}}).queued)
        print(game.ui.notify({message = {key = "pack.test.missing", text = "Fallback"}}).queued)
        print(game.ui.notify({message = {key = "pack.test.brace", text = "Plain"}}).queued)
        print(game.ui.notify({message = {key = "pack.test.long"}}).queued)
        print(game.ui.notify({message = {key = "bad key!"}}))
        print(game.ui.notify({message = {key = "pack.test.ready", colour = "red"}}))
        print(game.ui.notify({message = {}}))
        print(game.ui.notify({message = {text = "{no}"}}))
        print(game.ui.notify({message = {key = "pack.test.ready", args = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10}}}))
        print(game.render.layer_register({id = "line", text = {key = "pack.test.missing"}}).text)
        print(game.render.layer_register({id = "line2", text = {text = "%1 rats", args = {2.5}}}).text)
        print(game.render.bar_register({id = "bar", label = {text = "%1", args = {"ヘルスポイントとスタミナ"}}, current = 1, max = 2}).label)
        print(game.render.bar_register({id = "bar", label = {text = "%1!", args = {string.rep("ス", 30)}}, current = 1, max = 2}).label)
        print(game.render.layer_register({id = "line3", text = {text = "%1", args = {"ok\0{x}"}}}))
    )");
    ASSERT_EQ(printed.size(), 14u);
    const auto &held = ui::notices::Notices().Held();
    ASSERT_EQ(held.size(), 4u);
    EXPECT_EQ(held[0].text, "Prêt, 2 pains") << "the player's language, %1 its first arg";
    EXPECT_EQ(held[1].text, "Fallback") << "a key no lang file has: the text given";
    EXPECT_EQ(held[2].text, "Plain") << "a translation that isn't plain text isn't used";
    EXPECT_EQ(held[3].text, std::string(200, 'e')) << "a translation past the limit is cut to it";
    for (std::size_t i = 4; i < 9; i++) {
        EXPECT_TRUE(printed[i].starts_with("nil\tgame.ui.notify: message is")) << i << ": " << printed[i];
    }
    EXPECT_EQ(printed[9], "pack.test.missing") << "no text given: the key itself";
    EXPECT_EQ(printed[10], "2.5 rats");
    EXPECT_EQ(printed[11], "ヘルスポイントとスタミナ") << "an arg is held to the limit as the text is, in characters here";
    std::string cut;
    for (int i = 0; i < 24; i++) {
        cut += "ス";
    }
    EXPECT_EQ(printed[12], cut) << "a text an arg makes too long is cut at a whole character";
    EXPECT_TRUE(printed[13].starts_with("nil\tgame.render.layer_register: text is")) << "an arg's NUL, read whole, isn't plain text";

    // A question's title, subtitle, options and lines (a line's tone beside its key), a HUD value, an action's label and a boss's card
    // take it too.
    ASSERT_TRUE(text::capfont::Load(std::filesystem::path(__FILE__).parent_path().parent_path().parent_path().parent_path() / "tools/font/ChronicleSharp-Bold.ttf"));
    dialog::script_choice::Clear();
    input::pack_actions::Clear();
    ui::boss_caption::ClearScript();
    printed.clear();
    game.in_play = true; // a boss's card needs a save being played
    game.dungeon = 0;
    Run(R"(
        print(game.ui.choice_open({id = "x", title = "x", options = {{title = "x", lines = {{key = "pack.test.ready", colour = "red"}}}}}))
        print(game.ui.choice_open({id = "ask", title = {key = "pack.test.ready", text = "x", args = {3}}, subtitle = {text = "Sub %1", args = {"a"}},
            options = {{title = {key = "pack.test.missing", text = "Go"}, lines = {{key = "pack.test.ready", args = {4}, tone = "gold"}, {text = "plain"}, "string"}}}}).id)
        print(game.ui.hud_set({values = {title = {key = "pack.test.ready", args = {5}}}}).set)
        print(game.input.bind({id = "map", keys = {"F6"}, label = {key = "pack.test.missing", text = "Carte"}}).id)
        print(game.ui.boss_card({name = {key = "pack.test.ready", args = {6}}, kicker = {text = "K"}}).frames)
    )",
        "texts");
    ASSERT_EQ(printed.size(), 5u);
    EXPECT_TRUE(printed[0].starts_with("nil\tgame.ui.choice_open: options is a list")) << "a line's table takes tone, nothing else";
    EXPECT_EQ(printed[1], "ask");
    const dialog::script_choice::Request *asked = dialog::script_choice::Current();
    ASSERT_NE(asked, nullptr);
    EXPECT_EQ(asked->title, "Prêt, 3 pains");
    EXPECT_EQ(asked->subtitle, "Sub a");
    ASSERT_EQ(asked->options.size(), 1u);
    EXPECT_EQ(asked->options[0].title, "Go");
    ASSERT_EQ(asked->options[0].lines.size(), 3u);
    EXPECT_EQ(asked->options[0].lines[0].text, "Prêt, 4 pains");
    EXPECT_EQ(asked->options[0].lines[0].tone, dialog::script_choice::Tone::Gold);
    EXPECT_EQ(asked->options[0].lines[1].text, "plain");
    EXPECT_EQ(asked->options[0].lines[2].text, "string");
    EXPECT_EQ(printed[2], "1");
    EXPECT_EQ(ui::script_hud::ValueText(ui::script_hud::FindValue("texts:title")), "Prêt, 5 pains");
    ASSERT_NE(input::pack_actions::Find("texts:map"), nullptr);
    EXPECT_EQ(input::pack_actions::Find("texts:map")->label, "Carte");
    EXPECT_EQ(printed[4], "180") << "a boss's card, its name a key";
}

TEST_F(ScriptCalls, ANoticeIsQueuedForTheGamesMessageWindow) {
    ui::notices::Notices().Clear();

    const struct Forget {
        ~Forget() { ui::notices::Notices().Clear(); }
    } forget;

    game.in_play = false;
    Run(R"(
        local n = game.ui.notify({message = "Ready"}) print(n.queued, n.duration_frames)
        print(game.ui.notify({message = "Longer", duration_frames = 600}).duration_frames)
        print(game.ui.notify({message = "Short", duration_frames = 10}).duration_frames)
        print(game.ui.notify({message = "Ready", duration_frames = 300}).duration_frames)
        print(game.ui.notify({message = "Fourth"}).queued)
        print(game.ui.notify({message = "Fifth"}))
        print(game.ui.notify({message = ""}))
        print(game.ui.notify({message = string.rep("a", 201)}))
        print(game.ui.notify({message = "tab\there"}))
        print(game.ui.notify({message = "{red}"}))
        print(game.ui.notify({message = "c1 \u{85} here"}))
        print(game.ui.notify({message = "bad \xC3"}))
        print(game.ui.notify({message = "x", duration_frames = 0}))
        print(game.ui.notify({message = "x", icon = "poison"}))
    )");
    ASSERT_EQ(printed.size(), 14u);
    EXPECT_EQ(printed[0], "true\t240") << "queued on the title, shown once play begins";
    EXPECT_EQ(printed[1], "600");
    EXPECT_EQ(printed[2], "180") << "long enough to read";
    EXPECT_EQ(printed[3], "300") << "the same text replaces the earlier";
    EXPECT_EQ(printed[4], "true");
    EXPECT_EQ(printed[5], "nil\tgame.ui.notify: 4 notices are waiting already; try again once one has been shown\tfailed");
    const std::string bad = "nil\tgame.ui.notify: message is 1 to 200 bytes of text, without control characters or braces (or {key, text, args}: docs/SCRIPTING.md, \"Text the player reads\")\tinvalid_argument";
    EXPECT_EQ(printed[6], bad);
    EXPECT_EQ(printed[7], bad);
    EXPECT_EQ(printed[8], bad);
    EXPECT_EQ(printed[9], bad);
    EXPECT_EQ(printed[10], bad) << "a C1 control character";
    EXPECT_EQ(printed[11], bad) << "not UTF-8";
    EXPECT_EQ(printed[12], "nil\tgame.ui.notify: duration_frames is a whole number from 1 to 3600\tinvalid_argument");
    EXPECT_TRUE(printed[13].ends_with("invalid_argument")) << "no icons yet";
    const auto &held = ui::notices::Notices().Held();
    ASSERT_EQ(held.size(), 4u);
    EXPECT_EQ(held[0].text, "Ready");
    EXPECT_EQ(held[0].frames, 300);
    EXPECT_EQ(held[3].text, "Fourth");
}

TEST_F(ScriptCalls, APacksBarsAndLinesGoOnTheHudUnderItsOwnNames) {
    ui::script_hud::Clear();
    const struct Forget {
        ~Forget() { ui::script_hud::Clear(); }
    } forget;

    game.in_play = false;
    Run(R"(
        local b = game.render.bar_register({id = "rats", label = "Rats left", current = 3, max = 5})
        print(b.id, b.label, b.current, b.max, b.percent, b.status)
        print(game.render.bar_register({id = "hud:rats", label = "Rats", current = 4, max = 5, color = {90, 170, 255}, where = "dungeon"}).percent)
        local l = game.render.layer_register({id = "status", text = "Hunting"}) print(l.id, l.text, l.status)
        print(game.render.bar_register({id = "boss", label = "Dran", current = 1, max = 3, boss = true}).percent)
        print(game.render.bar_register({id = "boss2", label = "Other", current = 1, max = 3, boss = true}))
        print(game.render.layer_register({id = "rats", text = "x"}))
        print(game.render.bar_register({id = "status", label = "x", current = 0, max = 1}))
        print(game.render.bar_register({id = "other:rats", label = "x", current = 0, max = 1}))
        print(game.render.bar_register({id = "Rats", label = "x", current = 0, max = 1}))
        print(game.render.bar_register({id = "a", label = "", current = 0, max = 1}))
        print(game.render.bar_register({id = "a", label = string.rep("a", 25), current = 0, max = 1}))
        print(game.render.bar_register({id = "a", label = string.rep("\u{E9}", 24), current = 0, max = 1}).percent)
        print(game.render.bar_register({id = "a", label = "x", current = 0, max = 0}))
        print(game.render.bar_register({id = "a", label = "x", current = 2, max = 1}))
        print(game.render.bar_register({id = "a", label = "x", current = 0/0, max = 1}))
        print(game.render.bar_register({id = "a", label = "x", current = 0, max = 1, color = {1, 2, 3, 4}}))
        print(game.render.bar_register({id = "a", label = "x", current = 0, max = 1, color = {256, 0, 0}}))
        print(game.render.bar_register({id = "a", label = "x", current = 0, max = 1, where = "sky"}))
        print(game.render.layer_register({id = "b", text = string.rep("a", 49)}))
        print(game.render.layer_register({id = "b", text = "{red}"}))
        print(game.render.bar_remove({id = "nothing"}))
        print(game.render.layer_remove({id = "rats"}))
        local r = game.render.layer_remove({id = "status"}) print(r.id, r.removed)
    )",
        "hud");
    ASSERT_EQ(printed.size(), 23u);
    EXPECT_EQ(printed[0], "hud:rats\tRats left\t3\t5\t60\tregistered");
    EXPECT_EQ(printed[1], "80") << "the same bar, its qualified name";
    EXPECT_EQ(printed[2], "hud:status\tHunting\tregistered");
    EXPECT_EQ(printed[3], "33");
    EXPECT_EQ(printed[4], "nil\tgame.render.bar_register: hud:boss is the boss bar; one shows at a time\tfailed");
    EXPECT_EQ(printed[5], "nil\tgame.render.layer_register: hud:rats is a bar's id (render.bar_register); a line takes another\tinvalid_argument");
    EXPECT_EQ(printed[6], "nil\tgame.render.bar_register: hud:status is a line's id (render.layer_register); a bar takes another\tinvalid_argument");
    const std::string id = "nil\tgame.render.bar_register: id is one of this pack's names: 1 to 32 of a-z, 0-9 and _, or hud:<name>\tinvalid_argument";
    EXPECT_EQ(printed[7], id) << "another pack's";
    EXPECT_EQ(printed[8], id);
    const std::string label = "nil\tgame.render.bar_register: label is 1 to 24 characters of text, without control characters or braces (or {key, text, args}: docs/SCRIPTING.md, \"Text the player reads\")\tinvalid_argument";
    EXPECT_EQ(printed[9], label);
    EXPECT_EQ(printed[10], label);
    EXPECT_EQ(printed[11], "0") << "characters, not bytes";
    EXPECT_EQ(printed[12], "nil\tgame.render.bar_register: max is a number above 0\tinvalid_argument");
    EXPECT_EQ(printed[13], "nil\tgame.render.bar_register: current is a number from 0 to max\tinvalid_argument");
    EXPECT_EQ(printed[14], printed[13]) << "not a number";
    const std::string color = "nil\tgame.render.bar_register: color is {r, g, b}, three whole numbers from 0 to 255\tinvalid_argument";
    EXPECT_EQ(printed[15], color);
    EXPECT_EQ(printed[16], color);
    EXPECT_EQ(printed[17], "nil\tgame.render.bar_register: where is \"town\", \"dungeon\" or \"both\"\tinvalid_argument");
    const std::string text = "nil\tgame.render.layer_register: text is 1 to 48 characters of text, without control characters or braces (or {key, text, args}: docs/SCRIPTING.md, \"Text the player reads\")\tinvalid_argument";
    EXPECT_EQ(printed[18], text);
    EXPECT_EQ(printed[19], text);
    EXPECT_EQ(printed[20], "nil\tgame.render.bar_remove: this pack has no bar called hud:nothing\tinvalid_argument");
    EXPECT_EQ(printed[21], "nil\tgame.render.layer_remove: this pack has no line called hud:rats\tinvalid_argument") << "a bar's";
    EXPECT_EQ(printed[22], "hud:status\ttrue");

    // In the order they were added, a bar changed in its place.
    const auto &entries = ui::script_hud::Entries();
    ASSERT_EQ(entries.size(), 3u);
    EXPECT_EQ(entries[0].id, "hud:rats");
    const auto *rats = std::get_if<ui::script_hud::Bar>(&entries[0].what);
    ASSERT_NE(rats, nullptr);
    EXPECT_EQ(rats->label, "Rats");
    EXPECT_EQ(rats->where, ui::script_hud::Where::Dungeon);
    ASSERT_TRUE(rats->color.has_value());
    EXPECT_EQ(rats->color->b, 255);
    EXPECT_EQ(entries[1].id, "hud:boss");
    EXPECT_EQ(entries[2].id, "hud:a");
    EXPECT_EQ(ui::script_hud::BossBar(), "hud:boss");

    // Its scripts stopped: its bars and lines go, the boss bar free for another.
    ui::script_hud::RemovePack("hud");
    EXPECT_TRUE(ui::script_hud::Entries().empty());
    EXPECT_TRUE(ui::script_hud::BossBar().empty());
}

TEST_F(ScriptCalls, TwelveBarsAndLinesAreOnTheHudAtMostEveryPacksTogether) {
    ui::script_hud::Clear();
    const struct Forget {
        ~Forget() { ui::script_hud::Clear(); }
    } forget;

    Run(R"(
        for i = 1, 8 do game.render.bar_register({id = "b" .. i, label = "x", current = 0, max = 1}) end
    )",
        "first");
    Run(R"(
        for i = 1, 4 do game.render.layer_register({id = "l" .. i, text = "x"}) end
        print(game.render.layer_register({id = "l5", text = "x"}))
        print(game.render.layer_register({id = "l4", text = "changed"}).text)
        print(game.render.bar_register({id = "first:b1", label = "x", current = 0, max = 1}))
    )",
        "second");
    ASSERT_EQ(printed.size(), 3u);
    EXPECT_EQ(printed[0], "nil\tgame.render.layer_register: 12 bars and lines are on the HUD already, every pack's together; remove one first\tfailed");
    EXPECT_EQ(printed[1], "changed") << "one already there is changed";
    EXPECT_TRUE(printed[2].ends_with("invalid_argument")) << "another pack's bar";
    EXPECT_EQ(ui::script_hud::Entries().size(), 12u);
}

TEST_F(ScriptCalls, APacksHudValuesAreItsOwnSetAllOrNone) {
    ui::script_hud::Clear();
    const struct Forget {
        ~Forget() { ui::script_hud::Clear(); }
    } forget;

    game.in_play = false;
    Run(R"(
        print(game.ui.hud_set({values = {rats = 3, title = "Rats", done = false}}).set)
        print(game.ui.hud_set({values = {["vals:rats"] = 4}}).set)
        print(game.ui.hud_set({values = {}}))
        print(game.ui.hud_set({values = {good = 1, ["other:rats"] = 2}}))
        print(game.ui.hud_set({values = {Bad = 1}}))
        print(game.ui.hud_set({values = {x = {}}}))
        print(game.ui.hud_set({values = {x = 1/0}}))
        print(game.ui.hud_set({values = {x = "{red}"}}))
        print(game.ui.hud_set({values = {[1] = 2}}))
        local many = {} for i = 1, 29 do many["n" .. i] = i end
        print(game.ui.hud_set({values = many}).set)
        print(game.ui.hud_set({values = {one = 1, two = 2}}))
        print(game.ui.hud_set({values = {rats = 5, n1 = 0}}).set)
        print(game.ui.hud_set({values = {rats = 6, ["vals:rats"] = 7}}))
    )",
        "vals");
    ASSERT_EQ(printed.size(), 13u);
    EXPECT_EQ(printed[0], "3");
    EXPECT_EQ(printed[1], "1") << "its qualified name";
    const std::string wrong =
        "nil\tgame.ui.hud_set: values is a table of 1 to 32 of this pack's names (1 to 32 of a-z, 0-9 and _), each a finite number, true or false, "
        "or 1 to 48 characters of text without control characters or braces (or {key, text, args}: docs/SCRIPTING.md, \"Text the player reads\")\tinvalid_argument";
    for (int i = 2; i <= 8; i++) {
        EXPECT_EQ(printed[static_cast<std::size_t>(i)], wrong) << i;
    }
    EXPECT_EQ(printed[9], "29");
    EXPECT_EQ(printed[10], "nil\tgame.ui.hud_set: a pack holds 32 values at most; this would make 34\tfailed");
    EXPECT_EQ(printed[11], "2") << "ones it holds already";
    EXPECT_EQ(printed[12], wrong) << "one name twice";
    EXPECT_EQ(ui::script_hud::ValueCount("vals"), 32u);
    EXPECT_EQ(ui::script_hud::FindValue("vals:good"), nullptr) << "nothing of a refused call is kept";
    EXPECT_EQ(ui::script_hud::FindValue("vals:one"), nullptr);
    EXPECT_EQ(ui::script_hud::ValueText(ui::script_hud::FindValue("vals:rats")), "5");
    EXPECT_EQ(ui::script_hud::ValueText(ui::script_hud::FindValue("vals:title")), "Rats");
    EXPECT_EQ(ui::script_hud::ValueText(ui::script_hud::FindValue("vals:done")), "false");

    // A pack's scripts stopped: its values go, another's stay.
    EXPECT_TRUE(ui::script_hud::SetValue("valsx", "valsx:rats", 1.0));
    ui::script_hud::RemovePack("vals");
    EXPECT_EQ(ui::script_hud::ValueCount("vals"), 0u);
    EXPECT_EQ(ui::script_hud::FindValue("vals:rats"), nullptr);
    EXPECT_NE(ui::script_hud::FindValue("valsx:rats"), nullptr);
}

TEST_F(ScriptCalls, APacksActionsAreItsOwnOffTheGamesKeys) {
    input::pack_actions::Clear();
    const struct Forget {
        ~Forget() { input::pack_actions::Clear(); }
    } forget;

    game.in_play = false;
    Run(R"(
        local b = game.input.bind({id = "map", keys = {"f6", "gamepad:paddle3", "F6"}, label = "Open Map"})
        print(b.id, #b.keys, b.keys[1], b.keys[2], b.context, b.player_chosen)
        print(game.input.bind({id = "x", keys = {"E"}}))
        print(game.input.bind({id = "x", keys = {"Gamepad:a"}}))
        print(game.input.bind({id = "x", keys = {"Escape"}}))
        print(game.input.bind({id = "x", keys = {}}))
        print(game.input.bind({id = "x", keys = {"F7", "F8", "F9", "F10", "F11", "F12", "Mouse4", "Mouse5", "Insert"}}))
        print(game.input.bind({id = "bad id!", keys = {"F7"}}))
        print(game.input.bind({id = "other:x", keys = {"F7"}}))
        print(game.input.bind({id = "x", keys = {"F7"}, context = "default"}).context)
        print(game.input.bind({id = "keys:y", keys = {"F8"}, context = "menu"}).context)
        local s = game.input.state({id = "map"}) print(s.id, s.context, s.active, s.down)
        print(game.input.consume({id = "map"}).pressed)
        print(game.input.state({id = "nothing"}))
        local p = game.input.context_push({id = "menu"}) print(p.id, p.active, p.depth)
        print(game.input.context_push({id = "default"}))
        print(game.input.state({id = "map"}).active, game.input.state({id = "y"}).active)
        local g = game.input.context_get() print(g.active, g.depth, g.stack[1].id, g.stack[1].owner, g.stack[1].token == p.token)
        print(game.input.context_pop({token = "nope"}))
        local q = game.input.context_pop({token = p.token}) print(q.id, q.active, q.depth)
        local a = game.input.axis({axis = "left_x"}) print(a.axis, a.pad, a.value)
        print(game.input.axis({axis = "up"}))
        print(game.input.axis({axis = "left_y", pad = 2}))
        print(game.input.unbind({id = "x"}).removed)
        print(game.input.unbind({id = "x"}))
        print(game.input.bind({id = "a_name_longer_than_a_row_takes", keys = {"F10"}}).id)
    )",
        "keys");
    ASSERT_EQ(printed.size(), 25u);
    EXPECT_EQ(printed[0], "keys:map\t2\tF6\tGamepad:paddle3\tdefault\tfalse") << "a key given twice is once";
    EXPECT_EQ(printed[1],
              "nil\tgame.input.bind: E is the game's square now (Options, Bindings); a pack's key can't be one the game uses, though the player may choose "
              "it on the Mods page\tfailed");
    EXPECT_TRUE(printed[2].starts_with("nil\tgame.input.bind: Gamepad:a is the game's cross now")) << printed[2];
    const std::string keys = "nil\tgame.input.bind: keys is a list of 1 to 8 keys (SDL's names, as F or Left Shift), mouse buttons (Mouse1 to Mouse5) or "
                             "gamepad buttons (Gamepad:a, Gamepad:lefttrigger...); not Escape";
    EXPECT_EQ(printed[3], keys + ": Escape names no key, mouse button or gamepad button\tinvalid_argument");
    EXPECT_EQ(printed[4], keys + "\tinvalid_argument");
    EXPECT_EQ(printed[5], keys + "\tinvalid_argument") << "nine";
    const std::string id = "nil\tgame.input.bind: id is one of this pack's names: 1 to 64 of letters, digits, _, . and -, or keys:<name>\tinvalid_argument";
    EXPECT_EQ(printed[6], id);
    EXPECT_EQ(printed[7], id) << "another pack's";
    EXPECT_EQ(printed[8], "default");
    EXPECT_EQ(printed[9], "keys:menu");
    EXPECT_EQ(printed[10], "keys:map\tdefault\ttrue\tfalse");
    EXPECT_EQ(printed[11], "false");
    EXPECT_EQ(printed[12], "nil\tgame.input.state: this pack has no action called keys:nothing (input.bind)\tinvalid_argument");
    EXPECT_EQ(printed[13], "keys:menu\tkeys:menu\t1");
    EXPECT_EQ(printed[14], "nil\tgame.input.context_push: \"default\" is no pack's to push\tinvalid_argument");
    EXPECT_EQ(printed[15], "false\ttrue");
    EXPECT_EQ(printed[16], "keys:menu\t1\tkeys:menu\tkeys\ttrue");
    EXPECT_EQ(printed[17], "nil\tgame.input.context_pop: token is one this pack's context_push gave, still on the stack\tinvalid_argument");
    EXPECT_EQ(printed[18], "keys:menu\tdefault\t0");
    EXPECT_EQ(printed[19], "left_x\t0\t0");
    EXPECT_EQ(printed[20], "nil\tgame.input.axis: axis is left_x, left_y, right_x, right_y, left_trigger or right_trigger\tinvalid_argument");
    EXPECT_EQ(printed[21], "nil\tgame.input.axis: pad is a whole number from 0 to 1\tinvalid_argument");
    EXPECT_EQ(printed[22], "true");
    EXPECT_EQ(printed[23], "nil\tgame.input.unbind: this pack has no action called keys:x (input.bind)\tinvalid_argument");
    ASSERT_NE(input::pack_actions::Find("keys:map"), nullptr);
    EXPECT_EQ(input::pack_actions::Find("keys:map")->label, "Open Map");
    EXPECT_EQ(input::pack_actions::Find("keys:y")->label, "y") << "its name without a label";
    EXPECT_EQ(input::pack_actions::Find("keys:a_name_longer_than_a_row_takes")->label, "a_name_longer_than_a_row") << "as long as a row takes";
}

TEST_F(ScriptCalls, AQuestionWaitsForFreePlayOneAtATime) {
    dialog::script_choice::Clear();
    const struct Forget {
        ~Forget() { dialog::script_choice::Clear(); }
    } forget;

    game.in_play = false;
    Run(R"(
        local options = {
            {title = "River", subtitle = "Quicker", lines = {"plain", {text = "fish", tone = "good"}, {text = "wet", tone = "bad"}}},
            {title = "Mine", lines = {{text = "dark", tone = "dim"}, {text = "gold", tone = "gold"}}},
            {title = "Home"},
        }
        print(game.ui.choice_open({id = "road", title = "Which road?", options = options, cancel = true, cursor = 2, town = true}).id)
        print(game.ui.choice_open({id = "again", title = "Again?", options = {{title = "x"}}}))
        print(game.ui.choice_close().closed)
        print(game.ui.choice_open({id = "", title = "x", options = {{title = "x"}}}))
        print(game.ui.choice_open({id = "x", title = "{red}", options = {{title = "x"}}}))
        print(game.ui.choice_open({id = "x", title = "x", options = {}}))
        print(game.ui.choice_open({id = "x", title = "x", options = {{title = "1"}, {title = "2"}, {title = "3"}, {title = "4"}, {title = "5"}, {title = "6"}, {title = "7"}}}))
        print(game.ui.choice_open({id = "x", title = "x", options = {{title = "x", lines = {{text = "y", tone = "loud"}}}}}))
        print(game.ui.choice_open({id = "x", title = "x", options = {{title = "x", colour = "red"}}}))
        print(game.ui.choice_open({id = "x", title = "x", options = {{title = "x"}}, cursor = 2}))
        print(game.ui.choice_open({id = "keep", title = "Kept", options = {{title = "x"}}}).id)
        print(game.ui.choice_open({id = "x", title = "x", options = {{title = "x", lines = {{tone = "good"}}}}}))
        print(game.ui.choice_open({id = "x", title = "x", options = {{title = "x"}, stray = 1}}))
    )",
        "asks");
    ASSERT_EQ(printed.size(), 13u);
    EXPECT_EQ(printed[0], "road");
    EXPECT_EQ(printed[1], "nil\tgame.ui.choice_open: a question is waiting or open already; one at a time\tfailed");
    EXPECT_EQ(printed[2], "true");
    const std::string texts =
        "nil\tgame.ui.choice_open: id is 1 to 48 bytes and title 1 to 64, subtitle up to 96, of text without control characters or braces (or {key, text, args}: docs/SCRIPTING.md, \"Text the player reads\")\tinvalid_argument";
    EXPECT_EQ(printed[3], texts);
    EXPECT_EQ(printed[4], texts);
    for (int i = 5; i <= 8; i++) {
        EXPECT_TRUE(printed[static_cast<std::size_t>(i)].starts_with("nil\tgame.ui.choice_open: options is a list of 1 to 6 options")) << i;
    }
    EXPECT_EQ(printed[9], "nil\tgame.ui.choice_open: cursor is a whole number from 1 to 1\tinvalid_argument");
    EXPECT_EQ(printed[10], "keep");
    EXPECT_TRUE(printed[11].starts_with("nil\tgame.ui.choice_open: options is a list")) << "a toned line has text";
    EXPECT_TRUE(printed[12].starts_with("nil\tgame.ui.choice_open: options is a list")) << "a list, only";

    const dialog::script_choice::Request *held = dialog::script_choice::Current();
    ASSERT_NE(held, nullptr);
    EXPECT_EQ(held->id, "keep");
    EXPECT_EQ(held->pack, "asks");
    EXPECT_FALSE(dialog::script_choice::Showing()) << "waits for free play";
    EXPECT_FALSE(dialog::script_choice::Close("other")) << "another pack's";
    dialog::script_choice::RemovePack("asks");
    EXPECT_EQ(dialog::script_choice::Current(), nullptr) << "gone with its pack's scripts";
}

TEST_F(ScriptCalls, AQuestionTakesTheWindowsTenRowsAtMost) {
    dialog::script_choice::Clear();
    dialog::SetTextMeasurer([](std::string_view text) { return 10.0f * static_cast<float>(text.size()); });
    const struct Forget {
        ~Forget() {
            dialog::script_choice::Clear();
            dialog::SetTextMeasurer(nullptr);
        }
    } forget;

    Run(R"(
        local six = {{title = "1"}, {title = "2"}, {title = "3"}, {title = "4"}, {title = "5"}, {title = "6"}}
        print(game.ui.choice_open({id = "x", title = "Which road do you take from here, traveller, at this late hour?", subtitle = string.rep("word ", 19), options = six}))
        print(game.ui.choice_open({id = "y", title = "Which road?", subtitle = "short", options = six}).id)
    )",
        "rows");
    ASSERT_EQ(printed.size(), 2u);
    EXPECT_TRUE(printed[0].starts_with("nil\tgame.ui.choice_open: its title, subtitle and options take 11 rows of the window's 10")) << printed[0];
    EXPECT_EQ(printed[1], "y");
}

TEST(ScriptChoice, OneAskedAfterTheOneShowingWasTakenBackFollowsIt) {
    namespace choice = dialog::script_choice;
    choice::Clear();
    const struct Forget {
        ~Forget() { choice::Clear(); }
    } forget;
    EXPECT_TRUE(choice::Open({.id = "first", .pack = "p", .title = "First", .options = {{.title = "x"}}}));
    EXPECT_FALSE(choice::Open({.id = "second", .pack = "p", .title = "Second", .options = {{.title = "x"}}})) << "one waiting";
    EXPECT_TRUE(choice::Close("p"));
    EXPECT_EQ(choice::Current(), nullptr);
    EXPECT_TRUE(choice::Open({.id = "second", .pack = "p", .title = "Second", .options = {{.title = "x"}}})) << "the waiting one was taken back";
    ASSERT_NE(choice::Current(), nullptr);
    EXPECT_EQ(choice::Current()->id, "second");
}

TEST(ScriptChoice, AQuestionFollowingOneTakenBackCanBeTakenBackToo) {
    namespace choice = dialog::script_choice;
    choice::Clear();
    const struct Forget {
        ~Forget() { choice::Clear(); }
    } forget;
    ASSERT_TRUE(choice::Open({.id = "first", .pack = "p", .title = "First", .options = {{.title = "x"}}}));
    ASSERT_TRUE(choice::BeginDungeon());
    EXPECT_TRUE(choice::Showing());
    EXPECT_TRUE(choice::Close("p")) << "taken back, ended at its host's next tick";
    EXPECT_TRUE(choice::Open({.id = "second", .pack = "q", .title = "Second", .options = {{.title = "x"}}}));
    ASSERT_NE(choice::Current(), nullptr);
    EXPECT_EQ(choice::Current()->id, "second") << "the one to follow";
    EXPECT_FALSE(choice::Close("p")) << "not p's";
    EXPECT_TRUE(choice::Close("q"));
    EXPECT_EQ(choice::Current(), nullptr);
    EXPECT_FALSE(choice::StepDungeon()) << "the first ends, nothing after it";
    EXPECT_FALSE(choice::Showing());
    EXPECT_EQ(choice::Current(), nullptr);
}

TEST(ScriptNotices, OneShowsAtATimeCountingDownOnlyWhileShown) {
    ui::notices::Queue queue;
    EXPECT_EQ(queue.Tick(true), nullptr);
    EXPECT_EQ(queue.Push("one", 1), ui::notices::Queue::Queued::Added);
    EXPECT_EQ(queue.Push("two", 200), ui::notices::Queue::Queued::Added);
    EXPECT_EQ(queue.Tick(false), nullptr) << "the window is the game's";
    EXPECT_EQ(queue.Held().front().left, ui::notices::kLeastShown) << "no time passes unseen";
    for (int frame = 0; frame < ui::notices::kLeastShown; frame++) {
        const ui::notices::Notice *shown = queue.Tick(true);
        ASSERT_NE(shown, nullptr);
        ASSERT_EQ(shown->text, "one") << frame;
    }
    const ui::notices::Notice *next = queue.Tick(true);
    ASSERT_NE(next, nullptr);
    EXPECT_EQ(next->text, "two");
    EXPECT_EQ(next->left, 199);
    EXPECT_EQ(queue.Push("two", 400), ui::notices::Queue::Queued::Replaced);
    EXPECT_EQ(queue.Held().front().left, 199) << "the one showing keeps its time: a text queued again and again can't hold the window";
    EXPECT_EQ(queue.Push("three", 200), ui::notices::Queue::Queued::Added);
    EXPECT_EQ(queue.Push("three", 500), ui::notices::Queue::Queued::Replaced);
    EXPECT_EQ(queue.Held().back().left, 500) << "one waiting takes the new time";
    EXPECT_EQ(queue.Size(), 2u);
}

TEST(ScriptNotices, ALongNoticeIsWrappedToItsRowsAndEndsInDots) {
    dialog::SetTextMeasurer([](std::string_view text) { return 10.0f * static_cast<float>(text.size()); });

    const struct Reset {
        ~Reset() { dialog::SetTextMeasurer(nullptr); }
    } reset;

    EXPECT_EQ(ui::notices::Layout("short", 100.0f, 3), "short");
    EXPECT_EQ(ui::notices::Layout("aaa bbb ccc ddd", 70.0f, 3), "aaa bbb\nccc ddd");
    EXPECT_EQ(ui::notices::Layout("one two three four five six seven", 90.0f, 2), "one two\nthree...");
    EXPECT_EQ(ui::notices::Layout("abcdefghij klmnopqrst uvwxyz", 100.0f, 2), "abcdefghij\nklmnopq...");
    EXPECT_EQ(ui::notices::Layout(std::string(25, 'a'), 100.0f, 3), "aaaaaaaaaa\naaaaaaaaaa\naaaaa") << "a word wider than the window is broken";
    EXPECT_EQ(ui::notices::Layout(std::string(40, 'a'), 100.0f, 2), "aaaaaaaaaa\naaaaaaa...");
    // The measurer counts bytes: "\xC3\xA9" (é) is two, so a row of 100 holds 5 of them.
    std::string accents;
    for (int at = 0; at < 8; at++) {
        accents += "\xC3\xA9";
    }
    EXPECT_EQ(ui::notices::Layout(accents, 100.0f, 1), "\xC3\xA9\xC3\xA9\xC3\xA9...") << "trimmed by whole characters";
    EXPECT_EQ(ui::notices::Layout("x\xC3\xA9y" + std::string(20, ' ') + "zzzzzzzzzzzz", 60.0f, 1), "x\xC3\xA9...")
        << "the y goes, not the character before it";
}

// The save's own game (quest/host.cpp): a weapon given as a treasure box gives it, and a copy set within retail's caps.
TEST(ScriptCallsSave, TheSavesWeaponsAreGivenAndSetWithinRetailsCaps) {
    item::Load();
    quest::QuestHostSetup();
    alignas(64) static game::CSaveData save;
    save = {};
    game::SaveData = &save;

    const struct Reset {
        ~Reset() { game::SaveData = nullptr; }
    } reset;

    game::CDngStatusData &status = *save.GetDngStatus();
    quest::IGame         &real = *quest::Game();
    status.chara_weapons[0][0].item_no = game::ITEM_WEAPON_DAGGER;
    status.equipped_weapon_slot[0] = 0;

    const int slot = real.GiveWeapon(game::ITEM_WEAPON_BASELARD);
    EXPECT_EQ(slot, 1) << "the first empty slot";
    const game::WEAPON_DATA *data = game::GetWeaponData(game::ITEM_WEAPON_BASELARD);
    ASSERT_NE(data, nullptr);
    std::optional<quest::WeaponCopy> copy = real.Weapon(0, slot);
    ASSERT_TRUE(copy.has_value());
    EXPECT_EQ(copy->item, game::ITEM_WEAPON_BASELARD);
    EXPECT_EQ(copy->attack, data->attack);
    EXPECT_EQ(copy->max_durability, data->durability);
    EXPECT_DOUBLE_EQ(copy->durability, data->durability);
    EXPECT_FALSE(copy->equipped);
    EXPECT_TRUE(real.Weapon(0, 0)->equipped);
    EXPECT_FALSE(real.Weapon(0, 2).has_value());
    EXPECT_EQ(real.GiveWeapon(game::ITEM_WEAPON_GOLD_RING), 0) << "into Ruby's row, joined or not: the call checks the party";

    // Past every cap, each held to it; the element chosen dropped where the new elements no longer give it.
    copy->attack = 5000;
    copy->endurance = 150;
    copy->speed = -3;
    copy->magic = 5000;
    copy->max_durability = 120;
    copy->durability = 500.0;
    copy->abs = 5000;
    copy->elements = {0, 30, 120, 0, 0};
    copy->families = {200, 0, 0, 0, 0, 0, 0, 0, 0, 5};
    copy->level = 50;                            // not set: the level is the game's
    status.chara_weapons[0][slot].best_elem = 0; // fire chosen, which the new elements no longer give
    ASSERT_TRUE(real.SetWeapon(0, slot, *copy));
    const game::WEAPON_HAVE &held = status.chara_weapons[0][slot];
    EXPECT_EQ(held.attack, data->attack_max);
    EXPECT_EQ(held.endurance, 99);
    EXPECT_EQ(held.speed, 0);
    EXPECT_EQ(held.magic, data->magic_max);
    EXPECT_EQ(held.durability, 99);
    EXPECT_FLOAT_EQ(held.durability_f, 99.0f);
    EXPECT_EQ(held.experience, real.Weapon(0, slot)->abs_max);
    EXPECT_EQ(held.elem[2], 99);
    EXPECT_EQ(held.best_elem, 5) << "fire gone: none, the Baselard needing no element";
    EXPECT_EQ(held.vs_monster[0], 99);
    EXPECT_EQ(held.vs_monster[9], 5);
    EXPECT_EQ(held.level, 0);
    copy->durability = 0.0;
    ASSERT_TRUE(real.SetWeapon(0, slot, *copy));
    EXPECT_FLOAT_EQ(held.durability_f, 1.0f) << "never 0: only wear breaks a weapon";
    EXPECT_FALSE(real.SetWeapon(0, 5, *copy)) << "an empty slot";

    // Only what differs is written: a value past a cap (a pack's weapon), durability worn below 1 and the element chosen stay.
    game::WEAPON_HAVE &worn = status.chara_weapons[0][slot];
    worn.speed = 150;
    worn.durability_f = 0.5f;
    worn.best_elem = 1; // ice, which the weapon gives
    copy = real.Weapon(0, slot);
    copy->abs = 1;
    copy->families[2] = 9;
    ASSERT_TRUE(real.SetWeapon(0, slot, *copy));
    EXPECT_EQ(worn.speed, 150);
    EXPECT_FLOAT_EQ(worn.durability_f, 0.5f);
    EXPECT_EQ(worn.best_elem, 1);
    EXPECT_EQ(worn.experience, 1);
    EXPECT_EQ(worn.vs_monster[2], 9);
    copy->elements[4] = 20; // another element: ice still given, still chosen
    ASSERT_TRUE(real.SetWeapon(0, slot, *copy));
    EXPECT_EQ(worn.best_elem, 1);

    // A weapon that must have an element (Ruby's) takes its strongest where the one chosen goes.
    game::WEAPON_HAVE &ring = status.chara_weapons[3][0];
    ring.best_elem = 5;
    std::optional<quest::WeaponCopy> ring_copy = real.Weapon(3, 0);
    ring_copy->elements = {0, 0, 40, 10, 0};
    ASSERT_TRUE(real.SetWeapon(3, 0, *ring_copy));
    EXPECT_EQ(ring.best_elem, 2);

    // Ten held: no more.
    for (int more = 2; more < quest::kWeaponSlots; more++) {
        EXPECT_EQ(real.GiveWeapon(game::ITEM_WEAPON_DAGGER), more);
    }
    EXPECT_EQ(real.GiveWeapon(game::ITEM_WEAPON_DAGGER), -1);
    EXPECT_LT(status.chara_weapons[0][10].item_no, game::ITEM_WEAPON_START) << "never the overflow slot";
}

TEST_F(ScriptCalls, TheCallTablesAreReadOnly) {
    Run(R"(
        for _, write in ipairs({
            function() game.items.give = nil end,
            function() game.items = nil end,
            function() game.mine = {} end,
        }) do
            local ok, message = pcall(write)
            print(ok, string.find(message, "readonly") ~= nil)
        end
    )");
    EXPECT_EQ(printed, (std::vector<std::string>{"false\ttrue", "false\ttrue", "false\ttrue"}));
}

TEST(ScriptApi, EveryCallIsNamedOnceAndSaysWhatItTakesAndGives) {
    std::vector<std::string> names;
    for (const script::Call &call : script::Calls()) {
        names.push_back(std::format("{}.{}", call.domain, call.name));
        EXPECT_FALSE(call.summary.empty()) << names.back();
        EXPECT_TRUE(call.takes.starts_with("(") && call.takes.ends_with(")")) << names.back();
        EXPECT_FALSE(call.returns.empty()) << names.back();
        EXPECT_NE(call.function, nullptr) << names.back();
    }
    std::vector<std::string> sorted = names;
    std::ranges::sort(sorted);
    EXPECT_EQ(std::ranges::adjacent_find(sorted), sorted.end());
}

TEST(ScriptApi, TheTrackedDeclarationsAreTheDump) {
    const fs::path file = fs::canonical(fs::temp_directory_path()) / std::format("dc_script_api_{}.json", ProcessId());
    ASSERT_TRUE(script::DumpCalls(file));
    const fs::path tracked = fs::path(__FILE__).parent_path().parent_path().parent_path().parent_path() / "tools/datapacks/script_api.json";
    EXPECT_EQ(nlohmann::json::parse(std::ifstream(tracked)), nlohmann::json::parse(std::ifstream(file)));
    fs::remove(file);
}

} // namespace dc::test
