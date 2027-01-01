#include <gtest/gtest.h>

#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "combat/hits.hpp"
#include "combat/hooks.hpp"
#include "dialog/hooks.hpp"
#include "dungeon/hooks.hpp"
#include "dungeon/party.hpp"
#include "economy/wallet.hpp"
#include "enemies/hooks.hpp"
#include "fishing/hooks.hpp"
#include "georama/hooks.hpp"
#include "item/hooks.hpp"
#include "item/host.hpp"
#include "itemdata.hpp"
#include "platform/datapacks.hpp"
#include "platform/mod_report.hpp"
#include "quest/framework.hpp"
#include "script/bridges.hpp"
#include "script/host.hpp"
#include "shop/stock.hpp"
#include "tests/data_fixture.hpp"
#include "town/hooks.hpp"
#include "world/hooks.hpp"

// The script events the hooks give (script/bridges.hpp; docs/SCRIPTING.md, "Events"): a bridge only while a script listens, and the
// payloads as documented.
namespace dc::test {

namespace {

using script::Event;

// The game's host's limits in these tests: a turn long enough for every handler however slow the machine, so a cut one can't stand for
// one that wasn't sent.
script::Limits RoomyLimits() {
    script::Limits limits;
    limits.pack_ms = 60000.0;
    limits.total_ms = 60000.0;
    limits.start_ms = 60000.0;
    return limits;
}

class ScriptEvents : public ::testing::Test {
protected:
    std::vector<std::string> printed;
    script::Host             host{Limits(), [this](std::string_view, std::string_view text) { printed.emplace_back(text); }};

    static script::Limits Limits() { return RoomyLimits(); }

    static void SetUpTestSuite() { item::Load(); }

    void SetUp() override {
        platform::mod_report::Clear();
        host.Watch([this](Event event, bool listened) { script::Bridge(host, event, listened); });
    }

    // The host lets go of its bridges as it's destroyed, its packs' subscriptions with it.
    void TearDown() override { platform::mod_report::Clear(); }

    void Add(std::string_view pack, std::string_view source) {
        ASSERT_TRUE(host.AddPack(pack, std::format("{}/scripts/main.luau", pack), source, pack)) << platform::mod_report::Entries().back().message;
    }

    // Prints the named fields of each payload of an event, one line a payload.
    void Listen(std::string_view event, std::string_view fields) {
        std::string prints;
        for (std::size_t start = 0; start < fields.size();) {
            const std::size_t end = std::min(fields.find(' ', start), fields.size());
            prints += std::format("{}tostring(e.{})", prints.empty() ? "" : ", ", fields.substr(start, end - start));
            start = end + 1;
        }
        Add(std::format("p{}", next_++), std::format("token = game.events.subscribe('{}', function(e) print({}) end)", event, prints));
    }

    int next_ = 0;
};

} // namespace

TEST_F(ScriptEvents, AHooksBridgeIsThereOnlyWhileAScriptListens) {
    ASSERT_FALSE(combat::MonsterKilledHook().Active());
    Add("a", "token = game.events.subscribe('game.enemy_defeated', function() end)");
    EXPECT_TRUE(combat::MonsterKilledHook().Active());
    Add("b", "game.events.subscribe('game.enemy_defeated', function() print('b') end) game.events.subscribe('game.enemy_defeated', function() print('b') end)");
    // One bridge however many listen: a kill is posted once, and each of b's two handlers hears it once.
    combat::MonsterKilledHook().RunAfter({});
    host.Deliver();
    EXPECT_EQ(printed, (std::vector<std::string>{"b", "b"}));
    host.Stop(0);
    EXPECT_FALSE(combat::MonsterKilledHook().Active()) << "the last listener gone, so is the bridge: the hook costs its one check again";
}

TEST_F(ScriptEvents, TwoEventsOfOneHookComeAndGoApart) {
    Add("chest", "chest = game.events.subscribe('game.chest.opened', function(e) print('chest', e.item) end)");
    Add("pickup", "pickup = game.events.subscribe('game.item_picked_up', function(e) print('pickup', e.item, e.source) end)");
    item::ItemPickupHook().RunAfter({.source = item::PickupSource::Floor, .item = game::ITEM_BREAD, .count = 1});
    item::ItemPickupHook().RunAfter({.source = item::PickupSource::Chest, .item = game::ITEM_CHEESE, .count = 1, .dungeon = 0, .floor = 2});
    host.Deliver();
    EXPECT_EQ(printed, (std::vector<std::string>{"chest\tvanilla:cheese", "pickup\tvanilla:bread\tfloor", "pickup\tvanilla:cheese\tchest"}));

    host.Stop(0);
    EXPECT_FALSE(item::ItemPickupHook().Active());
}

TEST_F(ScriptEvents, OneOfTwoEventsOfAHookGoesWithoutTheOther) {
    Add("both", R"(
        local chest = game.events.subscribe("game.chest.opened", function(e) print("chest") end)
        game.events.subscribe("game.item_picked_up", function(e) print("pickup") end)
        game.events.subscribe("game.runtime.started", function() game.events.unsubscribe(chest) end)
    )");
    host.Post(Event::RuntimeStarted);
    host.Deliver();
    item::ItemPickupHook().RunAfter({.source = item::PickupSource::Chest, .item = game::ITEM_CHEESE, .count = 1});
    host.Deliver();
    EXPECT_EQ(printed, (std::vector<std::string>{"pickup"}));
    host.Stop(0);
}

TEST_F(ScriptEvents, AFailedMainScriptLeavesNoBridge) {
    EXPECT_FALSE(host.AddPack("broken", "broken/scripts/main.luau", "game.events.subscribe('game.npc.talk', function() end)\nerror('no')", "broken"));
    EXPECT_FALSE(dialog::TalkHook().Active());
}

TEST_F(ScriptEvents, AnUnsubscribedOrSuspendedPackLetsGoOfItsBridges) {
    Add("a", R"(
        local token = game.events.subscribe("game.item_used", function() end)
        game.events.subscribe("game.runtime.started", function() game.events.unsubscribe(token) end)
    )");
    ASSERT_TRUE(item::ItemUseHook().Active());
    host.Post(Event::RuntimeStarted);
    host.Deliver();
    EXPECT_FALSE(item::ItemUseHook().Active());
}

TEST_F(ScriptEvents, PayloadsAsDocumented) {
    Listen("game.enemy_defeated", "slot species character weapon element cause max_hp overkill frame");
    Listen("game.item_used", "item source action character target weapon place stamina_cost");
    Listen("game.npc.talk", "town villager interior reason");
    Listen("game.dungeon.generated", "dungeon floor side seed rooms boxes atla gate_key");
    Listen("game.fishing.lost", "species place bait cause bait_lost");
    Listen("game.scene.left", "from to event reason");
    Listen("game.town.event_started", "map town interior reason program villager item outcome");
    Listen("game.enemy_spawned", "slot species source dungeon floor side x max_hp story");

    combat::MonsterKilledHook().RunAfter({.slot = 4, .poison = false, .character = 2, .weapon = -1, .element = 1, .species = -1, .max_hp = 30, .overkill = 7});
    item::ItemUseHook().RunAfter({.item = game::ITEM_BREAD, .source = item::UseSource::QuickSlot, .action = item::UseAction::Eat, .character = 0, .weapon = -1, .dungeon = true, .stamina_cost = 12.5f});
    dialog::TalkHook().RunAfter({.town = 0, .interior = true, .villager = 3, .reason = dialog::TalkReason::AutoTalk});
    dungeon::FloorGeneratedHook().RunAfter({.dungeon = 1, .floor = 5, .back = true, .seed = 1234, .rooms = 6, .boxes = 3, .atla = 1, .gate_key = -1});
    fishing::LostHook().RunAfter({.bait = "", .why = fishing::LossCause::Snapped, .bait_lost = true});
    world::MapJumpHook().RunAfter({.from = 0, .to = 200, .event = -1, .reason = world::JumpReason::DungeonGate});
    town::EventStartHook().RunAfter({.map = 1, .interior = false, .reason = town::EventReason::Door, .program = 140, .villager = -1, .item = -1, .outcome = town::EventOutcome::Running});
    enemies::EnemySpawnHook().RunAfter({.dungeon = 0, .floor = 3, .back = false, .source = enemies::SpawnSource::Script, .slot = 2, .species = -1, .event_flag = 197, .x = 10.5f, .max_hp = 80});
    EXPECT_TRUE(printed.empty()) << "delivered at the tick's end";
    host.Deliver();
    ASSERT_EQ(printed.size(), 8u);
    EXPECT_EQ(printed[0], "4\tnone\tgoro\tnone\tice\thit\t30\t7\t0");
    EXPECT_EQ(printed[1], "vanilla:bread\tquick_slot\teat\ttoan\tcharacter\tnone\tdungeon\t12.5");
    EXPECT_EQ(printed[2], "vanilla:norune\t3\ttrue\tauto_talk");
    EXPECT_EQ(printed[3], "vanilla:wise_owl_forest\t5\tback\t1234\t6\t3\t1\tnone");
    EXPECT_EQ(printed[4], "none\tnone\tnone\tsnapped\ttrue");
    EXPECT_EQ(printed[5], "0\t200\t-1\tdungeon_gate");
    EXPECT_EQ(printed[6], "1\tvanilla:matataki\tnone\tdoor\t140\t-1\tnone\trunning");
    EXPECT_EQ(printed[7], "2\tnone\tscript\tvanilla:divine_beast_cave\t3\tfront\t10.5\t80\ttrue");
    host.Stop(0);
}

TEST_F(ScriptEvents, EveryHookEventHasItsBridge) {
    struct Bridged {
        Event                 event;
        std::function<bool()> active;
    };

    const std::vector<Bridged> bridged = {
        {Event::EnemyDefeated,    [] { return combat::MonsterKilledHook().Active(); }  },
        {Event::EnemySpawned,     [] { return enemies::EnemySpawnHook().Active(); }    },
        {Event::ItemPickedUp,     [] { return item::ItemPickupHook().Active(); }       },
        {Event::ChestOpened,      [] { return item::ItemPickupHook().Active(); }       },
        {Event::ItemUsed,         [] { return item::ItemUseHook().Active(); }          },
        {Event::NpcTalk,          [] { return dialog::TalkHook().Active(); }           },
        {Event::TownEventStarted, [] { return town::EventStartHook().Active(); }       },
        {Event::DungeonGenerated, [] { return dungeon::FloorGeneratedHook().Active(); }},
        {Event::FishingCaught,    [] { return fishing::CatchHook().Active(); }         },
        {Event::FishingLost,      [] { return fishing::LostHook().Active(); }          },
        {Event::SceneLeft,        [] { return world::MapJumpHook().Active(); }         },
        {Event::PiecePlaced,      [] { return georama::PlaceHook().Active(); }         },
    };
    // Every event but the runtime's two and the fifty-four the game posts where it does them.
    ASSERT_EQ(bridged.size(), static_cast<std::size_t>(Event::Count) - 2 - 54);
    for (const Bridged &each : bridged) {
        ASSERT_FALSE(each.active()) << script::Events()[static_cast<std::size_t>(each.event)].name;
        script::Bridge(host, each.event, true);
        EXPECT_TRUE(each.active()) << script::Events()[static_cast<std::size_t>(each.event)].name;
        script::Bridge(host, each.event, false);
        EXPECT_FALSE(each.active()) << script::Events()[static_cast<std::size_t>(each.event)].name;
    }
}

// The events the game posts where it does them (script/bridges.hpp's Post functions, which the game's sites call) go to the game's host
// (script::Load), each with its payload and the frame.
TEST(ScriptGameEvents, ThePostFunctionsReachTheGamesHost) {
    namespace fs = std::filesystem;
    const fs::path dir = datafix::TempDir("script_events");
    // Before cleanup, which outlives it: Stop, as cleanup calls it, runs the stopping handlers, which print to it.
    std::vector<std::string> printed;

    // Whatever stops the test, the game's host and the packs go.
    struct Cleanup {
        fs::path dir;

        explicit Cleanup(fs::path made) : dir(std::move(made)) {}

        ~Cleanup() {
            script::Stop();
            platform::datapacks::Clear();
            platform::mod_report::Clear();
            fs::remove_all(dir);
        }

        Cleanup(const Cleanup &) = delete;
        Cleanup &operator=(const Cleanup &) = delete;
    } const cleanup(dir);

    fs::create_directories(dir / "datapacks/watch/scripts");
    fs::create_directories(dir / "data");
    std::ofstream(dir / "datapacks/datapacks.json") << R"({"schema_version": 1, "load_order": ["watch"]})";
    std::ofstream(dir / "datapacks/watch/scripts/main.luau") << R"(
        local function show(name, fields)
            game.events.subscribe(name, function(e)
                local parts = {name}
                for _, field in ipairs(fields) do table.insert(parts, tostring(e[field])) end
                print(table.concat(parts, " "))
            end)
        end
        show("game.scene.entered", {"map", "context", "town", "dungeon"})
        show("game.dungeon.floor_entered", {"dungeon", "floor"})
        show("game.time.day_passed", {"day"})
        show("game.save.loaded", {"slot", "autosave", "character"})
        show("game.time.period_changed", {"map", "town", "previous", "period"})
        show("game.save.written", {"slot", "autosave", "character"})
        show("game.party.joined", {"character", "party_size"})
        show("game.georama.part_obtained", {"town", "part", "stock"})
        show("game.dungeon.floor_reached", {"dungeon", "floor"})
        show("game.player.knocked_out", {"character", "dungeon", "floor"})
        show("game.world.interior_entered", {"town", "interior", "entrance"})
        show("game.world.interior_left", {"town", "interior", "reason"})
        show("game.player.revived", {"character", "item", "source"})
        show("game.weapon.broken", {"weapon", "character", "cause"})
        show("game.story_flag_changed", {"id", "previous", "value"})
        show("game.story_value_changed", {"slot", "previous", "value"})
        show("game.map_flag_changed", {"map_id", "flag_id", "previous", "value"})
        show("game.item_given", {"item", "count", "source"})
        show("game.item_removed", {"item", "count", "source"})
        show("game.shop.closed", {"shop", "keeper"})
        show("game.player.thirst_changed", {"character", "water", "max_water", "state"})
        show("game.dungeon.defeated", {"dungeon", "floor", "money", "money_left"})
        show("game.dungeon.event_ended", {"program", "dungeon", "floor"})
        show("game.weapon.upgraded", {"weapon", "character", "previous_level", "level", "how"})
        show("game.weapon.synthesized", {"weapon", "character", "level"})
        show("game.town.event_ended", {"map", "town", "interior", "program", "result"})
        show("game.dungeon.back_floor", {"dungeon", "floor", "entered"})
        show("game.scene.will_enter", {"map", "mode"})
        show("game.dungeon.floor_cleared", {"dungeon", "floor", "program"})
        show("game.georama.part_completed", {"town", "part"})
        show("game.fishing.exchanged", {"item", "points", "left"})
        show("game.weapon.abs_gained", {"weapon", "character", "previous_abs", "abs", "abs_max", "added", "source"})
        show("game.shop.sold", {"shop", "keeper", "item", "price", "how"})
        show("game.weapon.equipped", {"character", "weapon", "previous", "slot", "source"})
        show("game.world.location_changed", {"context", "map", "town", "dungeon", "interior", "floor", "side", "previous_context", "previous_interior", "previous_floor", "previous_side"})
        show("game.money.changed", {"previous", "money", "change", "source"})
        show("game.georama.piece_removed", {"town", "part", "x", "z", "rotation", "moved"})
        show("game.georama.element_changed", {"town", "part", "slot", "element", "enabled"})
        show("game.georama.atla_collected", {"town", "dungeon", "floor", "kind", "part", "element"})
        show("game.player.hit", {"character", "slot", "species", "source", "hit_kind", "guard", "guard_timing", "damage", "hp", "move", "action", "point", "poise", "stamina"})
        show("game.georama.request_changed", {"town", "part", "met"})
        show("game.shop.purchased", {"shop", "keeper", "item", "price", "how"})
        show("game.weapon.built_up", {"weapon", "previous", "previous_level", "character", "slot"})
        show("game.dungeon.door_opened", {"dungeon", "floor", "door", "key"})
        show("game.dungeon.door_locked", {"dungeon", "floor", "door", "item"})
        show("game.enemy_downed", {"enemy", "slot", "species", "reaction"})
        show("game.enemy_staggered", {"enemy", "slot", "species", "reaction"})
        show("game.enemy_recovered", {"enemy", "slot", "species", "state", "reaction", "how"})
        show("game.session.new_game", {"frame"})
        show("game.quest.stage_changed", {"id", "stage", "previous"})
        show("quests.started", {"id", "stage", "previous"})
        show("game.enemy_hit", {"slot", "species", "character", "weapon", "element", "damage", "hp", "max_hp", "critical", "move", "step", "action", "point", "poise"})
        show("game.party.active_changed", {"previous", "active", "source", "pack"})
    )";
    platform::datapacks::Load(dir / "data", {});
    script::Load([&printed](std::string_view, std::string_view text) { printed.emplace_back(text); }, RoomyLimits());
    ASSERT_TRUE(script::Listens(Event::EnemyHit));

    script::PostSceneEntered(0, -1);
    script::PostSceneEntered(200, 2);
    script::PostFloorEntered(1, 3);
    script::PostDayPassed(12);
    script::PostPeriodChanged(1, 3, 0);
    script::PostSaveWritten(2, false, 1);
    script::PostPartyJoined(1, 2);
    script::PostPartObtained(1, 2, 1);
    script::PostFloorReached(1, 5);
    script::PostKnockedOut(2, 1, 5);
    script::PostInteriorEntered(1, "mhouse2", 0);
    script::PostInteriorLeft(1, "mhouse2", true);
    script::PostPlayerRevived(3, game::ITEM_REVIVAL_POWDER, false);
    script::PostWeaponBroken(game::ITEM_BREAD, 4, "synthesis");
    script::PostStoryFlagChanged(120, false, true);
    script::PostStoryValueChanged(3, 0, 7);
    script::PostMapFlagChanged(1, 4, true, false);
    script::PostItemGiven(game::ITEM_BREAD, 3, "script");
    script::PostItemRemoved(game::ITEM_BREAD, 1, "quest");
    script::PostShopClosed("vanilla:gaffer", "vanilla:keeper/gaffer");
    script::PostThirstChanged(1, 0.0, 50.0, true);
    script::PostDungeonDefeated(2, 4, 101, 50);
    script::PostDungeonEventEnded(100, 0, 2);
    script::PostWeaponUpgraded(game::ITEM_BREAD, 5, 3, 4, true);
    script::PostWeaponSynthesized(game::ITEM_BREAD, 5, 7);
    script::PostTownEventEnded(1, "i02h01", 128, 7);
    script::PostBackFloor(2, 6, false);
    script::PostSceneWillEnter(202, 3);
    script::PostFloorCleared(2, 6, 41);
    script::PostPartCompleted(1, 3);
    script::PostFishExchanged(game::ITEM_BREAD, 120, 35);
    script::PostAbsGained(game::ITEM_BREAD, 1, 40, 52, 60, false);
    script::PostShopSold("vanilla:gaffer", "", game::ITEM_BREAD, 15, true);
    script::PostWeaponEquipped(3, game::ITEM_BREAD, -1, 4, script::EquipSource::Lost);
    // A place posts only when it differs from the last.
    script::ForgetLocation();
    script::LocationTown(1);
    script::LocationTown(1);
    script::LocationInterior(1, "i02h01");
    script::LocationInterior(1, "");
    script::LocationFloor(201, 2, 3);
    script::LocationSide(true);
    script::LocationSide(true);
    script::LocationFloor(201, 2, 4);
    // The wallet: the same money isn't a change; the game's 16 bits wrap as it stores them.
    game::CUserStatus purse{};
    purse.money = 100;
    economy::SetMoney(&purse, 100, economy::MoneySource::Quest);
    economy::SetMoney(&purse, 250, economy::MoneySource::ShopSale);
    economy::SetMoney(&purse, 250 - 1000, economy::MoneySource::Debug);
    EXPECT_EQ(purse.money, 64786);
    {
        // A quest host's earn inside a script's economy call is the script's.
        const economy::ScriptCallScope scope;
        economy::SetMoney(&purse, 300, economy::MoneySource::Quest);
    }
    economy::SetMoney(&purse, 150, economy::MoneySource::Defeat);
    script::PostPieceRemoved(1, 7, 120.5, -40.0, 2, true);
    script::PostElementChanged(5, 3, 2, 44, false);
    script::PostAtlaCollected(1, 4, 0x2A);
    script::PostAtlaCollected(0, 2, 9);
    // A hit's description, a monster's attack keyed by its action and point; none, an undescribed hit.
    const combat::hits::Hit bite{.attacker = combat::hits::Attacker::Monster, .who = 3, .move = combat::hits::Move::Attack, .action = 12, .point = "dcol0", .poise = 20.0f, .stamina = 25.5f};
    script::PostPlayerHit(1, 3, -1, 1, 3, 1, 2, 2, 45, &bite);
    // A request is told as it turns, not as a load or another town brings it.
    {
        int requests[24] = {};
        georama::ForgetRequests();
        georama::RequestsChecked(1, requests);
        requests[3] = 1;
        georama::RequestsChecked(1, requests);
        georama::RequestsChecked(1, requests);
        georama::ForgetRequests();
        requests[3] = 0;
        georama::RequestsChecked(1, requests);
        requests[5] = 1;
        georama::RequestsChecked(0, requests);
        georama::RequestsChecked(0, requests);
        requests[5] = 0;
        georama::RequestsChecked(0, requests);
    }
    script::PostShopPurchased("vanilla:gaffer", "vanilla:keeper/gaffer", game::ITEM_BREAD, 30, false);
    // Outside a shop's visit a purchase posts nothing (a quest's shop of goods alone).
    shop::Bought(game::ITEM_BREAD, 45, false);
    // A sale there tells no shop's sale either, but the item still leaves the player's hands (game.item_removed, sold).
    shop::Sold(game::ITEM_BREAD, 15, false);
    script::PostShopPurchased("vanilla:gaffer", "", game::ITEM_BREAD, 90, true);
    script::PostWeaponBuiltUp(game::ITEM_BREAD, game::ITEM_BREAD, 3, 2, 2);
    script::PostDoorOpened(1, 3, "north", game::ITEM_BREAD);
    script::PostDoorLocked(1, 3, "east", -1);
    script::PostEnemyState(33, 1, -1, "downed", "down");
    script::PostEnemyState(33, 1, -1, "staggered", "stagger");
    script::PostEnemyRecovered(33, 1, -1, "staggered", "stagger", "killed");
    script::PostSaveLoaded(3, false, 2);
    script::PostNewGame();
    script::PostQuestStage("test:hunt", "hunting", "start", "start");
    script::PostQuestStage("test:hunt", "done", "hunting", "start");
    script::PostQuestStage("test:hunt", "done", "done", "start");
    const combat::hits::Hit finisher{.attacker = combat::hits::Attacker::Character, .who = 4, .move = combat::hits::Move::Finisher, .step = 3, .action = 39, .point = "dcol1", .poise = 40.0f};
    script::PostEnemyHit(3, -1, 4, -1, 2, 25, -5, 60, true, &finisher);
    dungeon::SwitchMade(0, 2, false);
    dungeon::SwitchMade(2, 1, true);
    dungeon::SwitchMade(1, 1, false);
    script::PostActiveChanged(1, 5, "script", "watch");
    script::Deliver();
    EXPECT_EQ(printed, (std::vector<std::string>{
                           "game.scene.entered 0 town vanilla:norune none",
                           "game.scene.entered 200 dungeon none vanilla:shipwreck",
                           "game.dungeon.floor_entered vanilla:wise_owl_forest 3",
                           "game.time.day_passed 12",
                           "game.time.period_changed 1 vanilla:matataki morning day",
                           "game.save.written 2 false 1",
                           "game.party.joined xiao 2",
                           "game.georama.part_obtained vanilla:matataki 2 1",
                           "game.dungeon.floor_reached vanilla:wise_owl_forest 5",
                           "game.player.knocked_out goro vanilla:wise_owl_forest 5",
                           "game.world.interior_entered vanilla:matataki mhouse2 0",
                           "game.world.interior_left vanilla:matataki mhouse2 map_jump",
                           "game.player.revived ruby none menu", // no item tables in this test: an item reads none
                           "game.weapon.broken none ungaga synthesis",
                           "game.story_flag_changed 120 false true",
                           "game.story_value_changed 3 0 7",
                           "game.map_flag_changed 1 4 true false",
                           "game.item_given none 3 script",
                           "game.item_removed none 1 quest",
                           "game.shop.closed vanilla:gaffer vanilla:keeper/gaffer",
                           "game.player.thirst_changed xiao 0 50 empty",
                           "game.dungeon.defeated vanilla:shipwreck 4 101 50",
                           "game.dungeon.event_ended 100 vanilla:divine_beast_cave 2",
                           "game.weapon.upgraded none osmond 3 4 powder",
                           "game.weapon.synthesized none osmond 7",
                           "game.town.event_ended 1 vanilla:matataki i02h01 128 outside",
                           "game.dungeon.back_floor vanilla:shipwreck 6 false",
                           "game.scene.will_enter 202 dungeon",
                           "game.dungeon.floor_cleared vanilla:shipwreck 6 41",
                           "game.georama.part_completed vanilla:matataki 3",
                           "game.fishing.exchanged none 120 35",
                           "game.weapon.abs_gained none xiao 40 52 60 12 kill",
                           "game.shop.sold vanilla:gaffer none none 15 deal",
                           "game.weapon.equipped ruby none none 4 lost",
                           "game.world.location_changed town 1 vanilla:matataki none none 0 none none none 0 none",
                           "game.world.location_changed interior 1 vanilla:matataki none i02h01 0 none town none 0 none",
                           "game.world.location_changed town 1 vanilla:matataki none none 0 none interior i02h01 0 none",
                           "game.world.location_changed dungeon 201 none vanilla:shipwreck none 3 front town none 0 none",
                           "game.world.location_changed dungeon 201 none vanilla:shipwreck none 3 back dungeon none 3 front",
                           "game.world.location_changed dungeon 201 none vanilla:shipwreck none 4 front dungeon none 3 back",
                           "game.money.changed 100 250 150 shop_sale",
                           "game.money.changed 250 64786 64536 debug",
                           "game.money.changed 64786 300 -64486 script",
                           "game.money.changed 300 150 -150 defeat",
                           "game.georama.piece_removed vanilla:matataki 7 120.5 -40 2 true",
                           "game.georama.element_changed vanilla:dark_heaven_castle 3 2 44 false",
                           "game.georama.atla_collected vanilla:matataki vanilla:wise_owl_forest 4 element -1 2",
                           "game.georama.atla_collected vanilla:norune vanilla:divine_beast_cave 2 part 9 -1",
                           "game.player.hit xiao 3 none shot flinch guarded perfect 2 45 attack 12 dcol0 20 25.5",
                           "game.georama.request_changed vanilla:matataki 3 true",
                           "game.georama.request_changed vanilla:norune 5 false",
                           "game.shop.purchased vanilla:gaffer vanilla:keeper/gaffer none 30 single",
                           "game.item_removed none 1 sold",
                           "game.shop.purchased vanilla:gaffer none none 90 deal",
                           "game.weapon.built_up none none 3 goro 2",
                           "game.dungeon.door_opened vanilla:wise_owl_forest 3 north none",
                           "game.dungeon.door_locked vanilla:wise_owl_forest 3 east none",
                           "game.enemy_downed 33 1 none down",
                           "game.enemy_staggered 33 1 none stagger",
                           "game.enemy_recovered 33 1 none staggered stagger killed",
                           "game.save.loaded 3 false 2",
                           "game.session.new_game 0",
                           "game.quest.stage_changed test:hunt hunting start",
                           "quests.started test:hunt hunting start",
                           "game.quest.stage_changed test:hunt done hunting",
                           "game.enemy_hit 3 none ungaga none thunder 25 0 60 true finisher 3 39 dcol1 40",
                           "game.party.active_changed toan goro player none",
                           "game.party.active_changed goro xiao knocked_out none",
                           "game.party.active_changed xiao osmond script watch",
                       }))
        << "a stage set to the one it was at is no change";
}

namespace {

// An event's declared payload (script::EventInfo::payload, "{name: type, ...}") as "name:type" entries.
std::set<std::string> Declared(std::string_view payload) {
    std::set<std::string> fields;
    std::string_view      body = payload.substr(1, payload.size() - 2);
    for (std::size_t start = 0; start < body.size();) {
        const std::size_t end = std::min(body.find(", ", start), body.size());
        std::string       field(body.substr(start, end - start));
        field.erase(field.find(' '), 1); // "name: type" to "name:type"
        fields.insert(std::move(field));
        start = end + 2;
    }
    return fields;
}

} // namespace

// A pack written for MoonFactory (its manifest's "compat") names three events by their meaning there: its game.weapon.built_up is a
// synthesis, its game.shop.purchased and game.floor.cleared events the game doesn't send yet. Every other name, and every other pack's,
// as the game's.
TEST(ScriptGameEvents, APackWrittenForMoonFactoryHearsItsOwnMeanings) {
    namespace fs = std::filesystem;
    const fs::path           dir = datafix::TempDir("script_compat");
    std::vector<std::string> printed;

    struct Cleanup {
        fs::path dir;

        explicit Cleanup(fs::path made) : dir(std::move(made)) {}

        ~Cleanup() {
            script::Stop();
            platform::datapacks::Clear();
            platform::mod_report::Clear();
            fs::remove_all(dir);
        }

        Cleanup(const Cleanup &) = delete;
        Cleanup &operator=(const Cleanup &) = delete;
    } const cleanup(dir);

    fs::create_directories(dir / "data");
    for (const char *pack : {"theirs", "ours"}) {
        fs::create_directories(dir / "datapacks" / pack / "scripts");
        std::ofstream(dir / "datapacks" / pack / "scripts/main.luau") << R"(
            for _, name in ipairs({"game.weapon.built_up", "game.weapon.synthesized", "game.shop.purchased", "game.weapon.upgraded"}) do
                game.events.subscribe(name, function(e) print(name .. " " .. tostring(e.level or e.previous_level or e.price)) end)
            end
            local asked = game.api.supports("game.shop.purchased")
            print("supports game.shop.purchased " .. tostring(asked.supported) .. " " .. asked.reason)
            local listed = "absent"
            for _, entry in game.api.list() do
                if entry.path == "game.shop.purchased" then listed = "listed" end
                if entry.path == "game.weapon.built_up" then print("built_up means " .. entry.summary) end
            end
            print("game.shop.purchased " .. listed)
        )";
    }
    std::ofstream(dir / "datapacks/theirs/modpack.json") << R"({"schema_version": 2, "kind": "datapack", "id": "theirs", "compat": "moonfactory"})";
    std::ofstream(dir / "datapacks/ours/modpack.json") << R"({"schema_version": 2, "kind": "datapack", "id": "ours"})";
    std::ofstream(dir / "datapacks/datapacks.json") << R"({"schema_version": 1, "load_order": ["theirs", "ours"]})";
    platform::datapacks::Load(dir / "data", {});
    EXPECT_EQ(platform::datapacks::CompatOf("theirs"), "moonfactory");
    EXPECT_EQ(platform::datapacks::CompatOf("ours"), "");
    script::Load([&printed](std::string_view pack, std::string_view text) { printed.push_back(std::format("{}: {}", pack, text)); }, RoomyLimits());

    script::PostWeaponSynthesized(game::ITEM_BREAD, 0, 7);
    script::PostWeaponBuiltUp(game::ITEM_BREAD, game::ITEM_BREAD, 4, 0, 1);
    script::PostShopPurchased("vanilla:gaffer", "", game::ITEM_BREAD, 30, false);
    script::PostWeaponUpgraded(game::ITEM_BREAD, 0, 2, 3, false);
    script::Deliver();
    std::ranges::sort(printed);
    EXPECT_EQ(printed, (std::vector<std::string>{
                           "ours: built_up means A weapon was built up into its next form in the weapon menu.",
                           "ours: game.shop.purchased 30",
                           "ours: game.shop.purchased listed",
                           "ours: game.weapon.built_up 4",
                           "ours: game.weapon.synthesized 7",
                           "ours: game.weapon.upgraded 3",
                           "ours: supports game.shop.purchased true ",
                           "theirs: built_up means A weapon was turned into a Synthesis Sphere.",
                           "theirs: game.shop.purchased absent",
                           "theirs: game.weapon.built_up 7",
                           "theirs: game.weapon.synthesized 7",
                           "theirs: game.weapon.upgraded 3",
                           "theirs: supports game.shop.purchased false not sent by this game yet (this pack's MoonFactory meaning)",
                       }));
}

// The one table (roadmap/MOD_API_LUAU.md, "The one table"): every event's payload, as a script sees it, has exactly the fields and the
// Luau types its declaration says, which the declarations modders check against and the API's index are generated from. Every event is
// sent once here, the hooks' through their bridges and the rest from their sites' Post functions.
TEST(ScriptGameEvents, EveryPayloadIsItsDeclaration) {
    namespace fs = std::filesystem;
    const fs::path dir = datafix::TempDir("script_payloads");
    // Before cleanup, which outlives it: Stop, as cleanup calls it, runs the stopping handlers, which print to it.
    std::vector<std::string> printed;

    struct Cleanup {
        fs::path dir;

        explicit Cleanup(fs::path made) : dir(std::move(made)) {}

        ~Cleanup() {
            script::Stop();
            platform::datapacks::Clear();
            platform::mod_report::Clear();
            fs::remove_all(dir);
        }

        Cleanup(const Cleanup &) = delete;
        Cleanup &operator=(const Cleanup &) = delete;
    } const cleanup(dir);

    std::string names;
    for (const script::EventInfo &event : script::Events()) {
        names += std::format("{}'{}'", names.empty() ? "" : ", ", event.name);
    }
    fs::create_directories(dir / "datapacks/watch/scripts");
    fs::create_directories(dir / "data");
    std::ofstream(dir / "datapacks/datapacks.json") << R"({"schema_version": 1, "load_order": ["watch"]})";
    std::ofstream(dir / "datapacks/watch/scripts/main.luau") << std::format(R"(
        for _, name in {{{}}} do
            game.events.subscribe(name, function(e)
                local fields = {{}}
                for key, value in e do table.insert(fields, key .. ":" .. type(value)) end
                table.sort(fields)
                print(name .. " " .. table.concat(fields, " "))
            end)
        end
    )",
                                                                            names);
    platform::datapacks::Load(dir / "data", {});
    script::Load([&printed](std::string_view, std::string_view text) { printed.emplace_back(text); }, RoomyLimits());

    combat::MonsterKilledHook().RunAfter({.slot = 1, .character = 0, .weapon = -1, .species = -1});
    enemies::EnemySpawnHook().RunAfter({.dungeon = 0, .source = enemies::SpawnSource::Floor, .species = -1});
    item::ItemPickupHook().RunAfter({.source = item::PickupSource::Chest});
    item::ItemUseHook().RunAfter({.item = -1, .character = 0, .weapon = -1});
    dialog::TalkHook().RunAfter({.town = 0});
    town::EventStartHook().RunAfter({.map = 0, .villager = -1, .item = -1});
    dungeon::FloorGeneratedHook().RunAfter({.dungeon = 0, .gate_key = -1});
    fishing::CatchHook().RunAfter({});
    fishing::LostHook().RunAfter({});
    world::MapJumpHook().RunAfter({.from = 0, .to = 1});
    georama::PlaceHook().RunAfter({.town = 1, .part = 2});
    script::PostSceneEntered(0, -1);
    script::PostFloorEntered(0, 1);
    script::PostDayPassed(2);
    script::PostPeriodChanged(0, 0, 1);
    script::PostSaveLoaded(1, false, 1);
    script::PostNewGame();
    script::PostQuestStage("test:q", "next", "start", "start");
    script::PostEnemyHit(1, -1, 0, -1, 0, 5, 10, 20, false, nullptr);
    script::PostActiveChanged(0, 1, "player", "");
    script::PostChoiceMade("road", 2, false, "pack");
    script::PostSaveWritten(0, true, 1);
    script::PostPartyJoined(2, 3);
    script::PostPartObtained(0, 4, 5);
    script::PostFloorReached(1, 4);
    script::PostKnockedOut(0, 1, 4);
    script::PostInteriorEntered(0, "nhouse1", 1);
    script::PostInteriorLeft(0, "nhouse1", false);
    script::PostPlayerRevived(0, game::ITEM_REVIVAL_POWDER, true);
    script::PostWeaponBroken(game::ITEM_BREAD, 0, "wear");
    script::PostStoryFlagChanged(120, false, true);
    script::PostStoryValueChanged(3, 0, 7);
    script::PostMapFlagChanged(1, 4, true, false);
    script::PostItemGiven(game::ITEM_BREAD, 2, "quest");
    script::PostItemRemoved(game::ITEM_BREAD, 1, "town_event");
    script::PostShopClosed("vanilla:gaffer", "");
    script::PostThirstChanged(0, 5.5, 60.0, false);
    script::PostDungeonDefeated(1, 3, 500, 250);
    script::PostDungeonEventEnded(100, 1, 3);
    script::PostWeaponUpgraded(game::ITEM_BREAD, 0, 1, 2, false);
    script::PostWeaponSynthesized(game::ITEM_BREAD, 0, 5);
    script::PostTownEventEnded(0, "", 3, 1);
    script::PostBackFloor(1, 3, true);
    script::PostSceneWillEnter(1, 2);
    script::PostFloorCleared(1, 3, 40);
    script::PostPartCompleted(0, 4);
    script::PostFishExchanged(game::ITEM_BREAD, 10, 5);
    script::PostAbsGained(game::ITEM_BREAD, 0, 1, 3, 10, true);
    script::PostShopSold("vanilla:gaffer", "vanilla:keeper/gaffer", game::ITEM_BREAD, 5, false);
    script::PostWeaponEquipped(0, game::ITEM_BREAD, game::ITEM_BREAD, 1, script::EquipSource::Menu);
    script::ForgetLocation();
    script::LocationTown(0);
    script::PostMoneyChanged(10, 25, "pickup");
    script::PostPieceRemoved(0, 3, 10.0, 20.0, 0, false);
    script::PostElementChanged(0, 3, 0, 41, true);
    script::PostAtlaCollected(0, 1, 3);
    script::PostPlayerHit(0, 0, -1, 0, 2, 0, 0, 12, 30, nullptr);
    script::PostRequestChanged(0, 4, true);
    script::PostShopPurchased("vanilla:gaffer", "vanilla:keeper/gaffer", game::ITEM_BREAD, 5, false);
    script::PostWeaponBuiltUp(game::ITEM_BREAD, game::ITEM_BREAD, 0, 0, 1);
    script::PostDoorOpened(1, 3, "south", game::ITEM_BREAD);
    script::PostDoorLocked(1, 3, "west", game::ITEM_BREAD);
    script::PostEnemyState(17, 1, -1, "downed", "down");
    script::PostEnemyState(17, 1, -1, "staggered", "stagger");
    script::PostEnemyRecovered(17, 1, -1, "downed", "down", "finished");
    script::Deliver();
    script::Stop();

    std::map<std::string, std::set<std::string>, std::less<>> seen;
    for (const std::string &line : printed) {
        std::set<std::string> fields;
        const std::size_t     space = line.find(' ');
        for (std::size_t start = space == std::string::npos ? line.size() : space + 1; start < line.size();) {
            const std::size_t end = std::min(line.find(' ', start), line.size());
            fields.insert(line.substr(start, end - start));
            start = end + 1;
        }
        seen[line.substr(0, space)] = std::move(fields);
    }
    for (const script::EventInfo &event : script::Events()) {
        const auto found = seen.find(event.name);
        ASSERT_NE(found, seen.end()) << event.name << " wasn't sent";
        EXPECT_EQ(found->second, Declared(event.payload)) << event.name << ": its payload isn't its declaration, " << event.payload;
    }
}

} // namespace dc::test
