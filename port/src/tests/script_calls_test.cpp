#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <filesystem>
#include <format>
#include <fstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "btactstatus.hpp"
#include "dngstatusdata.hpp"
#include "dun/gameloop.hpp"
#include "dungeon/party.hpp"
#include "item/framework.hpp"
#include "item/host.hpp"
#include "itemdata.hpp"
#include "main.hpp"
#include "platform/mod_report.hpp"
#include "quest/framework.hpp"
#include "quest/host.hpp"
#include "savedata.hpp"
#include "script/api.hpp"
#include "script/host.hpp"
#include "tests/platform_fixture.hpp"
#include "tests/stub_game.hpp"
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

    // Runs source as a pack's main script; the lines it prints are kept.
    void Run(std::string_view source) {
        printed.clear();
        static int        packs = 0;
        const std::string pack = std::format("p{}", packs++);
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
        print(w.id, w.owner, w.attack, w.endurance, w.speed, w.magic, w.durability, w.attack_max, w.magic_max, w.sockets, w.broken)
        print(w.elements.fire, w.families.mage, w.owned_count, #w.instances)
        local c = w.instances[2]
        print(c.character, c.slot, c.equipped, c.durability, c.max_durability, c.abs, c.abs_max, c.elements.ice, c.families.mimic)
        print(game.weapons.get({id = "vanilla:weapon_dagger_broken"}).broken)
    )");
    ASSERT_EQ(printed.size(), 4u);
    EXPECT_EQ(printed[0], std::format("vanilla:weapon_baselard\ttoan\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\tfalse", data->attack, data->endurance,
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
