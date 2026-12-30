#include <gtest/gtest.h>

#include <format>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "combat/hooks.hpp"
#include "dungeon/hooks.hpp"
#include "hooks/hooks.hpp"
#include "item/host.hpp"
#include "itemdata.hpp"
#include "platform/mod_report.hpp"
#include "quest/framework.hpp"
#include "script/host.hpp"
#include "script/state.hpp"
#include "shop/hooks.hpp"
#include "tests/stub_game.hpp"
#include "world/hooks.hpp"

// Scripts' handlers on hooks (game.hooks.add; docs/SCRIPTING.md, "Hooks"): run at once as the game decides, the outputs they leave checked
// as a rule's changes are.
namespace dc::test {

namespace {

using namespace std::string_literals;

struct Hit {
    std::string species = "vanilla:dran";
    double      damage = 10.0;
    std::string item = "vanilla:bread";
};

std::vector<hooks::FieldAccess<Hit>> HitFields() {
    const auto fits = [](const std::string &value) {
        return value == "vanilla:bread" || value == "vanilla:cheese" || value == "none" ? hooks::Fit::Fits
               : value.starts_with("vanilla:")                                          ? hooks::Fit::Unknown
                                                                                        : hooks::Fit::Wrong;
    };
    return {
        {.field = {.name = "species", .type = "species"}, .text = [](const Hit &hit) { return hit.species; }},
        {.field = {.name = "damage", .type = "number"},
         .number = [](const Hit &hit) { return hit.damage; },
         .set = [](Hit &hit, double value) { hit.damage = value; }},
        {.field = {.name = "item", .type = "item"},
         .text = [](const Hit &hit) { return hit.item; },
         .fits = fits,
         .set_id = [](Hit &hit, const std::string &value) { hit.item = value; }},
    };
}

hooks::Declaration HitDeclared() {
    return {
        .id = "test:script_hit",
        .kind = hooks::Kind::Value,
        .input = {{.name = "species", .type = "species"}, {.name = "damage", .type = "number"}, {.name = "item", .type = "item"}},
        .output = {{.name = "damage", .type = "number"}, {.name = "item", .type = "item"}}
    };
}

struct Plain {};

// An event scripts take part in before it happens: its fields, one it lets a before handler change, and its cancel.
struct Door {
    int  door = 3;
    int  program = 7;
    bool cancelled = false;
};

std::vector<hooks::FieldAccess<Door>> DoorFields() {
    return {
        {.field = {.name = "door", .type = "number"}, .number = [](const Door &door) { return static_cast<double>(door.door); }},
        {.field = {.name = "program", .type = "number"},
         .number = [](const Door &door) { return static_cast<double>(door.program); },
         .set = [](Door &door, double value) { door.program = static_cast<int>(value); }},
    };
}

hooks::Declaration DoorDeclared(std::string id, bool cancellable) {
    return {
        .id = std::move(id),
        .kind = hooks::Kind::Event,
        .input = {{.name = "door", .type = "number"}, {.name = "program", .type = "number"}},
        .output = {{.name = "program", .type = "number"}},
        .cancellable = cancellable
    };
}

class ScriptHooks : public ::testing::Test {
protected:
    StubGame            game;
    hooks::Point<Hit>   hook{HitDeclared(), HitFields()};
    hooks::Event<Plain> event{
        hooks::Declaration{.id = "test:script_event", .kind = hooks::Kind::Event, .cancellable = true}
    };
    // Declared before the host, so they outlive it: a host lets go of its handlers on them as it goes.
    hooks::Event<Door>       door_hook{DoorDeclared("test:script_door", true), DoorFields()};
    hooks::Event<Door>       fixed_hook{DoorDeclared("test:script_door_fixed", false), DoorFields()};
    std::vector<std::string> printed;
    std::function<void()>    on_print;
    script::Host             host{Limits(), [this](std::string_view pack, std::string_view text) {
                          printed.push_back(std::format("{}: {}", pack, text));
                          if (on_print) {
                              on_print();
                          }
                                  }};

    static script::Limits Limits() {
        script::Limits limits;
        limits.pack_ms = 60000.0;
        limits.total_ms = 60000.0;
        limits.start_ms = 60000.0;
        limits.hook_ms = 20.0;
        limits.hook_tick_ms = 60000.0;
        return limits;
    }

    void SetUp() override {
        platform::mod_report::Clear();
        item::Load(); // the game's items, whose IDs the hooks give: a test alone in its process has none yet
        quest::SetGame(&game);
        script::LoadStateChunk(nullptr);
    }

    void TearDown() override {
        script::CloseStores();
        quest::SetGame(nullptr);
        platform::mod_report::Clear();
    }

    void Add(std::string_view pack, std::string_view source) {
        ASSERT_TRUE(host.AddPack(pack, std::format("{}/scripts/main.luau", pack), source, pack)) << platform::mod_report::Entries().back().message;
    }

    Hit Run(Hit hit = {}) {
        hook.Run(hit);
        return hit;
    }

    [[nodiscard]] bool Reported(std::string_view part) const {
        return std::ranges::any_of(platform::mod_report::Entries(), [part](const platform::mod_report::Entry &entry) { return entry.message.contains(part); });
    }
};

} // namespace

TEST_F(ScriptHooks, AHandlerSeesTheFieldsAndChangesTheOutputs) {
    Add("a", R"(
        game.hooks.add("test:script_hit", function(hit)
            print(hit.species, hit.damage, hit.item)
            hit.damage = hit.damage * 2
            if hit.species == "vanilla:dran" then hit.item = "vanilla:cheese" end
            hit.species = "vanilla:other" -- an input: left as the game's
        end)
    )");
    const Hit hit = Run();
    EXPECT_EQ(hit.damage, 20.0);
    EXPECT_EQ(hit.item, "vanilla:cheese");
    EXPECT_EQ(hit.species, "vanilla:dran");
    ASSERT_EQ(printed.size(), 1u);
    EXPECT_EQ(printed[0], "a: vanilla:dran\t10\tvanilla:bread");
}

TEST_F(ScriptHooks, HandlersRunByPriorityThenOrderWithTheGamesOwn) {
    hook.Add([](Hit &hit) { hit.damage += 1; }, 0, "game");
    Add("a", R"(
        game.hooks.add("test:script_hit", function(hit) hit.damage = hit.damage * 10 end, {priority = 5})
        game.hooks.add("test:script_hit", function(hit) hit.damage = hit.damage - 3 end, {priority = -5})
    )");
    Add("b", R"(game.hooks.add("test:script_hit", function(hit) hit.damage = hit.damage / 2 end, {priority = 5}))");
    EXPECT_EQ(Run().damage, (((10.0 * 10) / 2) + 1) - 3);
}

TEST_F(ScriptHooks, AHandlerNeitherWaitsNorChangesTheSave) {
    Add("a", R"(
        game.hooks.add("test:script_hit", function(hit)
            print(game.save.set("k", 1))
            print(game.runtime.wait(1))
            print(game.save.get("k"))
            hit.damage = 1
        end)
    )");
    EXPECT_EQ(Run().damage, 1.0);
    ASSERT_EQ(printed.size(), 3u);
    EXPECT_EQ(printed[0], "a: nil\tgame.save.set changes the save, which a hook's handler doesn't: the game is partway through deciding\tphase_violation");
    EXPECT_EQ(printed[1], "a: nil\tgame.runtime.wait doesn't wait in a hook's handler: the game waits on its answer\tphase_violation");
    EXPECT_EQ(printed[2], "a: nil") << "reads still work";
}

TEST_F(ScriptHooks, AHandlerThatFailsChangesNothingAndIsSwitchedOff) {
    Add("a", R"(
        local calls = 0
        game.hooks.add("test:script_hit", function(hit)
            calls += 1
            print(calls)
            hit.damage = 99
            error("oops")
        end)
    )");
    EXPECT_EQ(Run().damage, 10.0);
    EXPECT_EQ(Run().damage, 10.0);
    EXPECT_EQ(printed.size(), 1u) << "switched off after the first";
    EXPECT_TRUE(Reported("oops"));
    EXPECT_TRUE(Reported("its handler 1 on test:script_hit is switched off for the session"));
    EXPECT_FALSE(hook.Active());
}

TEST_F(ScriptHooks, AnOutputOfTheWrongTypeChangesNothing) {
    Add("a", R"(
        game.hooks.add("test:script_hit", function(hit) hit.item = "vanilla:cheese"; hit.damage = "lots" end)
    )");
    const Hit hit = Run();
    EXPECT_EQ(hit.damage, 10.0);
    EXPECT_EQ(hit.item, "vanilla:bread") << "none of its outputs kept";
    EXPECT_TRUE(Reported("on test:script_hit is switched off for the session: it left damage string, not a number"));
    EXPECT_FALSE(hook.Active());
}

TEST_F(ScriptHooks, TheHookChecksWhatAHandlerLeaves) {
    Add("a", R"(
        game.hooks.add("test:script_hit", function(hit) hit.item = "vanilla:missing" end)
        game.hooks.add("test:script_hit", function(hit) hit.damage = 0/0 end)
        game.hooks.add("test:script_hit", function(hit) hit.item = "toan" end)
    )");
    const Hit hit = Run();
    EXPECT_EQ(hit.item, "vanilla:bread");
    EXPECT_EQ(hit.damage, 10.0);
    EXPECT_TRUE(Reported("nothing loaded is vanilla:missing, so item can't be set to it"));
    EXPECT_TRUE(Reported("damage was left a number that isn't one"));
    EXPECT_TRUE(Reported("toan is not a value item holds"));
    EXPECT_FALSE(hook.Active()) << "each switched off";
}

TEST_F(ScriptHooks, AHandlerPastItsTimeIsStoppedAndCountsAsAnOverrun) {
    Add("a", R"(
        local first = true
        game.hooks.add("test:script_hit", function(hit)
            hit.damage = 5
            if first then first = false; while true do end end
        end)
    )");
    EXPECT_EQ(Run().damage, 10.0) << "stopped: nothing kept";
    EXPECT_TRUE(Reported("ran past its time as a hook's handler"));
    EXPECT_TRUE(hook.Active()) << "kept: a stop for time is an overrun, not a failure";
    EXPECT_EQ(Run().damage, 5.0);
}

TEST_F(ScriptHooks, APacksHookTimeEachTickIsBounded) {
    script::Limits limits = Limits();
    limits.hook_ms = 1000.0;
    limits.hook_tick_ms = 8.0;
    script::Host busy(limits, [](std::string_view, std::string_view) {});
    ASSERT_TRUE(busy.AddPack("c", "c/scripts/main.luau", R"(
        local calls = 0
        game.hooks.add("test:script_hit", function(hit)
            calls += 1
            if calls == 1 then
                local start = os.clock()
                while os.clock() - start < 0.003 do end
            elseif calls == 2 then
                while true do end
            end
            hit.damage += 1
        end)
    )",
                             "c"));
    EXPECT_EQ(Run().damage, 11.0) << "3 ms of its 8";
    EXPECT_EQ(Run().damage, 10.0) << "stopped where the tick's budget ran out";
    EXPECT_EQ(Run().damage, 10.0) << "skipped: the tick's budget is spent";
    EXPECT_TRUE(Reported("its hook handlers took their 8 ms of a tick, and the rest were skipped until the next"));
    EXPECT_TRUE(busy.Running("c")) << "the budget running out is no overrun";
    busy.Deliver();
    EXPECT_EQ(Run().damage, 11.0) << "a new tick";
}

TEST_F(ScriptHooks, EachPackHasItsOwnHookTime) {
    script::Limits limits = Limits();
    limits.hook_ms = 1000.0;
    limits.hook_tick_ms = 8.0;
    script::Host two(limits, [](std::string_view, std::string_view) {});
    ASSERT_TRUE(two.AddPack("c", "c/scripts/main.luau", R"(game.hooks.add("test:script_hit", function(hit) while true do end end, {priority = 1}))", "c"));
    ASSERT_TRUE(two.AddPack("d", "d/scripts/main.luau", R"(game.hooks.add("test:script_hit", function(hit) hit.damage += 1 end))", "d"));
    EXPECT_EQ(Run().damage, 11.0) << "c's time spent, d's not";
    EXPECT_EQ(Run().damage, 11.0);
}

TEST_F(ScriptHooks, APackHoldsAtMost256HookHandlers) {
    Add("a", R"(
        for i = 1, 256 do assert(game.hooks.add("test:script_hit", function() end)) end
        print(game.hooks.add("test:script_hit", function() end))
    )");
    ASSERT_EQ(printed.size(), 1u);
    EXPECT_EQ(printed[0], "a: nil\ta pack may hold at most 256 hook handlers\tinvalid_argument");
}

TEST_F(ScriptHooks, ARealHookTakesAHandler) {
    Add("a", R"(
        game.hooks.add("vanilla:dungeon.floor_generating", function(floor)
            print(floor.dungeon, floor.floor)
            if floor.dungeon == "vanilla:divine_beast_cave" then floor.seed = 1234 end
        end)
    )");
    dungeon::FloorGenerating floor{.dungeon = 0, .floor = 3, .seed = 77};
    dungeon::FloorGeneratingHook().Run(floor);
    EXPECT_EQ(floor.seed, 1234);
    ASSERT_EQ(printed.size(), 1u);
    EXPECT_EQ(printed[0], "a: vanilla:divine_beast_cave\t3");
}

TEST_F(ScriptHooks, OneBadOutputKeepsNoneOfThem) {
    Add("a", R"(game.hooks.add("test:script_hit", function(hit) hit.item = "vanilla:cheese"; hit.damage = 0/0 end))");
    const Hit hit = Run();
    EXPECT_EQ(hit.item, "vanilla:bread");
    EXPECT_EQ(hit.damage, 10.0);
    EXPECT_TRUE(Reported("damage was left a number that isn't one"));
}

TEST_F(ScriptHooks, AHandlerTheHookRefusedIsGoneFromItsPack) {
    Add("a", R"(
        local token = game.hooks.add("test:script_hit", function(hit) hit.item = "toan" end)
        game.events.subscribe("game.save.loaded", function() print(game.hooks.remove(token)) end)
    )");
    Run();
    host.Post(script::Event::SaveLoaded, {});
    host.Deliver();
    ASSERT_EQ(printed.size(), 1u);
    EXPECT_EQ(printed[0], "a: nil\tgame.hooks.remove takes a token the pack's game.hooks.add returned, not yet removed\tinvalid_argument");
}

TEST_F(ScriptHooks, AHandlerAddedByAHandlerJoinsTheNextRun) {
    Add("a", R"(
        local added = false
        game.hooks.add("test:script_hit", function(hit)
            hit.damage += 1
            if not added then
                added = true
                game.hooks.add("test:script_hit", function(hit) hit.damage *= 2 end)
            end
        end)
    )");
    EXPECT_EQ(Run().damage, 11.0);
    EXPECT_EQ(Run().damage, 22.0);
}

TEST_F(ScriptHooks, ARemovedHandlerHearsNothing) {
    Add("a", R"(
        local token = game.hooks.add("test:script_hit", function(hit) hit.damage = 1 end)
        print(game.hooks.remove(token))
        print(game.hooks.remove(token))
    )");
    EXPECT_EQ(Run().damage, 10.0);
    ASSERT_EQ(printed.size(), 2u);
    EXPECT_EQ(printed[0], "a: true");
    EXPECT_EQ(printed[1], "a: nil\tgame.hooks.remove takes a token the pack's game.hooks.add returned, not yet removed\tinvalid_argument");
    EXPECT_FALSE(hook.Active());
}

TEST_F(ScriptHooks, WhatAHookTakesIsChecked) {
    Add("a", R"(
        print(game.hooks.add("test:nothing", function() end))
        print(game.hooks.add("test:script_event", function() end))
        print(game.hooks.add("test:script_hit", 5))
        print(game.hooks.add("test:script_hit", function() end, {priority = 1001}))
        print(game.hooks.add("test:script_hit", function() end, {priority = 1.5}))
        print(game.hooks.add("test:script_hit", function() end, {prio = 1}))
    )");
    ASSERT_EQ(printed.size(), 6u);
    EXPECT_EQ(printed[0], "a: nil\tgame.hooks.add takes a hook's ID, as tools/datapacks/hooks.json lists them\tinvalid_argument");
    EXPECT_EQ(printed[1], "a: nil\ttest:script_event takes no scripts' handlers: an event scripts only hear (game.events.subscribe)\tinvalid_argument");
    EXPECT_EQ(printed[2], "a: nil\tgame.hooks.add takes a function, called with the hook's fields\tinvalid_argument");
    for (std::size_t i = 3; i < 6; i++) {
        EXPECT_EQ(printed[i], "a: nil\tgame.hooks.add's options are {priority}, a whole number from -1000 to 1000\tinvalid_argument") << i;
    }
    EXPECT_FALSE(hook.Active());
}

TEST_F(ScriptHooks, AHookReachedInsideAScriptSkipsScriptsHandlers) {
    Add("a", R"(game.hooks.add("test:script_hit", function(hit) hit.damage = 1 end))");
    Hit inside;
    on_print = [&] { hook.Run(inside); };
    Add("b", R"(print("running"))");
    EXPECT_EQ(inside.damage, 10.0) << "the VM runs one script at a time";
    on_print = nullptr;
    EXPECT_EQ(Run().damage, 1.0);
}

TEST_F(ScriptHooks, AStoppedHostsHandlersAreGone) {
    {
        script::Host other(Limits(), [](std::string_view, std::string_view) {});
        ASSERT_TRUE(other.AddPack("c", "c/scripts/main.luau", R"(game.hooks.add("test:script_hit", function(hit) hit.damage = 3 end))", "c"));
        EXPECT_EQ(Run().damage, 3.0);
    }
    EXPECT_FALSE(hook.Active());
    EXPECT_EQ(Run().damage, 10.0);
}

TEST_F(ScriptHooks, AnEventsBeforeHandlerChangesItOrCancelsIt) {
    Add("a", R"(
        game.hooks.add("test:script_door", function(door)
            print(door.door, door.program, door.cancelled)
            if door.door == 3 then door.program = 9 else door.cancelled = true end
            door.door = 100 -- an input: left as the game's
        end)
    )");
    Door first;
    door_hook.RunBefore(first);
    EXPECT_EQ(first.program, 9);
    EXPECT_EQ(first.door, 3);
    EXPECT_FALSE(first.cancelled);
    Door second{.door = 4};
    door_hook.RunBefore(second);
    EXPECT_TRUE(second.cancelled);
    EXPECT_EQ(second.program, 7);
    ASSERT_EQ(printed.size(), 2u);
    EXPECT_EQ(printed[0], "a: 3\t7\tfalse");
    // A later handler may undo an earlier one's cancel: the last word wins.
    door_hook.AddBefore([](Door &door) { door.cancelled = false; }, -1, "game");
    Door third{.door = 4};
    door_hook.RunBefore(third);
    EXPECT_FALSE(third.cancelled);
}

TEST_F(ScriptHooks, AnEventThatCantBeCancelledShowsNoCancel) {
    Add("a", R"(
        game.hooks.add("test:script_door_fixed", function(door) print(door.cancelled); door.cancelled = true; door.program = 1 end)
    )");
    Door door;
    fixed_hook.RunBefore(door);
    EXPECT_FALSE(door.cancelled);
    EXPECT_EQ(door.program, 1);
    ASSERT_EQ(printed.size(), 1u);
    EXPECT_EQ(printed[0], "a: nil");
}

TEST_F(ScriptHooks, ACancelLeftAsSomethingElseChangesNothing) {
    Add("a", R"(game.hooks.add("test:script_door", function(door) door.program = 1; door.cancelled = "yes" end))");
    Door door;
    door_hook.RunBefore(door);
    EXPECT_FALSE(door.cancelled);
    EXPECT_EQ(door.program, 7);
    EXPECT_TRUE(Reported("it left cancelled string, not true or false"));
}

TEST_F(ScriptHooks, RealEventsTakeBeforeHandlers) {
    Add("a", R"(
        game.hooks.add("vanilla:world.map_jump", function(jump)
            print(jump.from, jump.to, jump.reason, jump.can_cancel, jump.can_change, jump.cancelled)
            if jump.reason == "world_map" then jump.to = 2 end
        end)
        game.hooks.add("vanilla:combat.monster_killed", function(kill)
            print(kill.source, kill.character, kill.weapon, kill.element, kill.species)
            if kill.overkill < 5 then kill.cancelled = true; kill.hp = 3 end
        end)
    )");
    world::MapJumpRequest jump{.from = 0, .to = 1, .reason = world::JumpReason::WorldMap, .can_cancel = true, .can_change = true};
    world::MapJumpHook().RunBefore(jump);
    EXPECT_EQ(jump.to, 2);
    combat::MonsterKilled kill{.slot = 2, .poison = true, .character = -2, .max_hp = 40, .overkill = 1};
    combat::MonsterKilledHook().RunBefore(kill);
    EXPECT_TRUE(kill.cancelled);
    EXPECT_EQ(kill.hp, 3);
    ASSERT_EQ(printed.size(), 2u);
    EXPECT_EQ(printed[0], "a: 0\t1\tworld_map\ttrue\ttrue\tfalse");
    EXPECT_EQ(printed[1], "a: poison\tnone\tnone\tnone\tnone");
}

TEST_F(ScriptHooks, ADeathTheGameWaitsOnIsNeverCancelled) {
    Add("a", R"(
        game.hooks.add("vanilla:combat.monster_killed", function(kill) print(kill.can_cancel); kill.cancelled = true; kill.hp = 5 end)
    )");
    combat::MonsterKilled boss{.slot = 0, .character = 0, .max_hp = 900, .can_cancel = false};
    EXPECT_TRUE(combat::MonsterKillGoesAhead(boss)) << "the kill goes ahead";
    EXPECT_FALSE(boss.cancelled);
    EXPECT_TRUE(Reported("a cancel of a boss's death, a death that runs a program or a key carrier's is refused"));
    combat::MonsterKilled plain{.slot = 1, .character = 0, .max_hp = 40};
    EXPECT_FALSE(combat::MonsterKillGoesAhead(plain));
    EXPECT_EQ(plain.hp, 5);
    ASSERT_EQ(printed.size(), 2u);
    EXPECT_EQ(printed[0], "a: false");
    EXPECT_EQ(printed[1], "a: true");
}

TEST_F(ScriptHooks, NothingIsSeenAsNone) {
    Add("a", R"(game.hooks.add("test:script_hit", function(hit) print(hit.item); hit.damage = 1 end))");
    const Hit hit = Run(Hit{.item = ""});
    EXPECT_EQ(hit.item, "") << "none left as it was is no change";
    EXPECT_EQ(hit.damage, 1.0);
    ASSERT_EQ(printed.size(), 1u);
    EXPECT_EQ(printed[0], "a: none");
}

TEST_F(ScriptHooks, AHandlerChangesAShopsGoodsAsAList) {
    Add("a", R"(
        game.hooks.add("vanilla:shop.stock", function(stock)
            print(stock.shop, #stock.goods, stock.goods[1].item, stock.goods[1].price)
            stock.goods[1].price = 99
            table.insert(stock.goods, { item = "vanilla:cheese", price = -1 })
        end)
    )");
    shop::ShopStock stock{.shop = "pack:shop", .goods = {{.item = game::ITEM_BREAD, .price = 30}}};
    shop::RunShopStock(stock);
    ASSERT_EQ(stock.goods.size(), 2u);
    EXPECT_EQ(stock.goods[0].item, game::ITEM_BREAD);
    EXPECT_EQ(stock.goods[0].price, 99);
    EXPECT_EQ(stock.goods[1].item, game::ITEM_CHEESE);
    EXPECT_EQ(stock.goods[1].price, -1);
    EXPECT_EQ(printed, (std::vector<std::string>{"a: pack:shop\t1\tvanilla:bread\t30"}));
}

TEST_F(ScriptHooks, WhatAHandlerLeavesInAListIsChecked) {
    Add("a", R"(
        local wrong = {
            function(stock) stock.goods[1].item = "vanilla:missing" end,
            function(stock) stock.goods[1].price = 2.5 end,
            function(stock) stock.goods[1].price = -2 end,
            function(stock) stock.goods[1].price = 32768 end,
            function(stock) stock.goods[1].price = math.huge end,
            function(stock) stock.goods[1].item = 5 end,
            function(stock) stock.goods[1].price = nil end,
            function(stock) stock.goods[1].prcie = 5 end,
            function(stock) stock.goods[1] = { "vanilla:bread", 30 } end,
            function(stock) stock.goods = "everything" end,
            function(stock) stock.goods[1] = nil; stock.goods[3] = { item = "vanilla:bread", price = 1 } end,
            function(stock) for i = 1, 61 do stock.goods[i] = { item = "vanilla:bread", price = 1 } end end,
            function(stock) for i = 1, 1025 do stock.goods[i] = { item = "vanilla:bread", price = 1 } end end,
        }
        for _, handler in wrong do game.hooks.add("vanilla:shop.stock", handler) end
    )");
    shop::ShopStock stock{.shop = "pack:shop", .goods = {{.item = game::ITEM_BREAD, .price = 30}}};
    shop::RunShopStock(stock);
    ASSERT_EQ(stock.goods.size(), 1u);
    EXPECT_EQ(stock.goods[0].price, 30) << "nothing kept";
    EXPECT_TRUE(Reported("goods[1].item: nothing loaded is vanilla:missing"));
    EXPECT_TRUE(Reported("goods[1].price: 2.5 is not a whole number"));
    EXPECT_TRUE(Reported("goods[1].price: -2 is not a whole number"));
    EXPECT_TRUE(Reported("goods[1].price: 32768 is not a whole number"));
    EXPECT_TRUE(Reported("goods[1].price: inf is not a whole number"));
    EXPECT_TRUE(Reported("it left goods[1].item number, not text"));
    EXPECT_TRUE(Reported("it left goods[1].price nil, not a number"));
    EXPECT_TRUE(Reported("it left goods[1] with prcie, which a row doesn't have"));
    EXPECT_TRUE(Reported("it left goods[1] with [1], which a row doesn't have"));
    EXPECT_TRUE(Reported("it left goods string, not a list"));
    EXPECT_TRUE(Reported("it left goods a table that isn't a list"));
    EXPECT_TRUE(Reported("goods has 61 goods, more than a shop's 60"));
    EXPECT_TRUE(Reported("it left goods 1025 rows, more than 1024"));
    EXPECT_FALSE(shop::ShopStockHook().Active()) << "each switched off";
}

TEST_F(ScriptHooks, AListsBoundsAreTakenAndEachHandlerSeesTheLastsList) {
    Add("a", R"(
        game.hooks.add("vanilla:shop.stock", function(stock)
            stock.goods[1].price = 32767
            table.insert(stock.goods, { item = "vanilla:cheese", price = -1 })
        end, { priority = 2 })
        game.hooks.add("vanilla:shop.stock", function(stock)
            print(#stock.goods, stock.goods[1].price, stock.goods[2].item)
            table.remove(stock.goods, 1)
        end, { priority = 1 })
    )");
    shop::ShopStock stock{.shop = "pack:shop", .goods = {{.item = game::ITEM_BREAD, .price = 30}}};
    shop::RunShopStock(stock);
    ASSERT_EQ(stock.goods.size(), 1u);
    EXPECT_EQ(stock.goods[0].item, game::ITEM_CHEESE);
    EXPECT_EQ(stock.goods[0].price, -1);
    EXPECT_EQ(printed, (std::vector<std::string>{"a: 2\t32767\tvanilla:cheese"}));
}

TEST_F(ScriptHooks, AHandlerSeesOnlyTheGoodsTheBoardWouldTake) {
    Add("a", R"(
        game.hooks.add("vanilla:shop.stock", function(stock)
            print(#stock.goods, stock.goods[1].item, stock.goods[1].price)
            stock.goods[1].price = 5
        end)
    )");
    // A number no item has, then a price past the tables': neither the board's, so neither a handler's to answer for.
    shop::ShopStock stock{
        .shop = "pack:shop", .goods = {{.item = 99999, .price = 1}, {.item = game::ITEM_BREAD, .price = 40000}}
    };
    shop::RunShopStock(stock);
    ASSERT_EQ(stock.goods.size(), 1u);
    EXPECT_EQ(stock.goods[0].item, game::ITEM_BREAD);
    EXPECT_EQ(stock.goods[0].price, 5);
    EXPECT_EQ(printed, (std::vector<std::string>{"a: 1\tvanilla:bread\t32767"}));
    EXPECT_FALSE(Reported("switched off"));
}

TEST(ScriptHooksList, AListWithoutItsPartsIsRefusedAsTheHookIsMade) {
    struct Goods {
        int count = 0;
    };

    const auto made = [](hooks::FieldAccess<Goods> list) {
        return hooks::Point<Goods>({.id = "test:list", .kind = hooks::Kind::Value, .input = {{.name = "list", .type = "list"}}, .output = {{.name = "list", .type = "list"}}},
                                   {std::move(list)});
    };
    hooks::FieldAccess<Goods> untyped{
        .field = {.name = "list", .type = "list"}
    };
    untyped.rows = [](const Goods &) { return std::vector<std::vector<hooks::ScriptValue>>{}; };
    untyped.rows_fields = {
        {.name = "item", .type = "string"}
    };
    EXPECT_THROW(made(untyped), std::logic_error) << "no Luau type";
    hooks::FieldAccess<Goods> unchecked = untyped;
    unchecked.rows_type = "{{item: string}}";
    unchecked.set_rows = [](Goods &, const std::vector<std::vector<hooks::ScriptValue>> &) {};
    EXPECT_THROW(made(unchecked), std::logic_error) << "set without checks";
    hooks::FieldAccess<Goods> whole = unchecked;
    whole.wrong_rows = [](const std::vector<std::vector<hooks::ScriptValue>> &) { return std::optional<std::string>(); };
    EXPECT_NO_THROW(made(whole));
}

TEST_F(ScriptHooks, AHandlerMayFillAShopOrEmptyIt) {
    Add("a", R"(
        local full = true
        game.hooks.add("vanilla:shop.stock", function(stock)
            if full then
                for i = 1, 60 do stock.goods[i] = { item = "vanilla:bread", price = i } end
            else
                stock.goods = {}
            end
            full = not full
        end)
    )");
    shop::ShopStock filled{.shop = "pack:shop", .goods = {{.item = game::ITEM_CHEESE, .price = 30}}};
    shop::RunShopStock(filled);
    ASSERT_EQ(filled.goods.size(), 60u);
    EXPECT_EQ(filled.goods[59].price, 60);
    shop::ShopStock emptied{.shop = "pack:shop", .goods = {{.item = game::ITEM_CHEESE, .price = 30}}};
    shop::RunShopStock(emptied);
    EXPECT_TRUE(emptied.goods.empty());
    EXPECT_FALSE(Reported("switched off"));
}

TEST(ScriptHooksGame, ScriptsTakePartInEveryValueHookAndTheCancellableEvents) {
    // The events a script's before handler takes part in; the notices only tell, so scripts hear them as events.
    const std::set<std::string, std::less<>> events = {"vanilla:item.pickup", "vanilla:item.use", "vanilla:dialog.talk",
                                                       "vanilla:world.map_jump", "vanilla:town.event_start", "vanilla:fishing.catch",
                                                       "vanilla:combat.monster_killed", "vanilla:enemy.spawn", "vanilla:georama.place"};
    for (const hooks::Hook *each : hooks::All()) {
        const hooks::Declaration &declared = each->Declared();
        if (!declared.id.starts_with("vanilla:")) {
            continue;
        }
        const bool expected = declared.kind == hooks::Kind::Value || events.contains(declared.id);
        EXPECT_EQ(each->TakesScripts(), expected) << declared.id;
        if (each->TakesScripts()) {
            // What a script sees is the declaration's input, in its order (an output it may change is among them), then cancelled where
            // the event can be cancelled.
            std::vector<std::string> inputs;
            for (const hooks::Field &field : declared.input) {
                inputs.push_back(field.name);
            }
            if (declared.cancellable) {
                inputs.emplace_back("cancelled");
            }
            std::vector<std::string> seen;
            for (const hooks::ScriptField &field : each->ScriptFields()) {
                seen.push_back(field.name);
                // A list (a shop's goods) is a list of tables: {{name: type, ...}}.
                EXPECT_TRUE(field.type == "number" || field.type == "string" || field.type == "boolean" ||
                            (field.type.starts_with("{{") && field.type.ends_with("}}")))
                    << declared.id << "." << field.name;
            }
            EXPECT_EQ(seen, inputs) << declared.id;
        }
    }
}

} // namespace dc::test
