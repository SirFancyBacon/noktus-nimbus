#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <filesystem>
#include <format>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>

#include "item/framework.hpp"
#include "item/host.hpp"
#include "itemdata.hpp"
#include "platform/mod_report.hpp"
#include "quest/framework.hpp"
#include "script/api.hpp"
#include "script/host.hpp"
#include "tests/platform_fixture.hpp"
#include "tests/stub_game.hpp"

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
