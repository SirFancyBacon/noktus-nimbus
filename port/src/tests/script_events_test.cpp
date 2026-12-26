#include <gtest/gtest.h>

#include <format>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "combat/hooks.hpp"
#include "dialog/hooks.hpp"
#include "dungeon/hooks.hpp"
#include "enemies/hooks.hpp"
#include "fishing/hooks.hpp"
#include "item/hooks.hpp"
#include "item/host.hpp"
#include "itemdata.hpp"
#include "platform/mod_report.hpp"
#include "script/bridges.hpp"
#include "script/host.hpp"
#include "town/hooks.hpp"
#include "world/hooks.hpp"

// The script events the hooks give (script/bridges.hpp; docs/SCRIPTING.md, "Events"): a bridge only while a script listens, and the
// payloads as documented.
namespace dc::test {

namespace {

using script::Event;

class ScriptEvents : public ::testing::Test {
protected:
    std::vector<std::string> printed;
    script::Host             host{Limits(), [this](std::string_view, std::string_view text) { printed.emplace_back(text); }};

    static script::Limits Limits() {
        script::Limits limits;
        limits.pack_ms = 60000.0;
        limits.total_ms = 60000.0;
        limits.start_ms = 60000.0;
        return limits;
    }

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
    Listen("game.item_used", "item source action character target weapon place");
    Listen("game.npc.talk", "town villager interior reason");
    Listen("game.dungeon.generated", "dungeon floor side seed rooms boxes atla gate_key");
    Listen("game.fishing.lost", "species place bait cause bait_lost");
    Listen("game.scene.left", "from to event reason");
    Listen("game.town.event_started", "map town interior reason program villager item outcome");
    Listen("game.enemy_spawned", "slot species source dungeon floor side x max_hp story");

    combat::MonsterKilledHook().RunAfter({.slot = 4, .poison = false, .character = 2, .weapon = -1, .element = 1, .species = -1, .max_hp = 30, .overkill = 7});
    item::ItemUseHook().RunAfter({.item = game::ITEM_BREAD, .source = item::UseSource::QuickSlot, .action = item::UseAction::Eat, .character = 0, .weapon = -1, .dungeon = true});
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
    EXPECT_EQ(printed[1], "vanilla:bread\tquick_slot\teat\ttoan\tcharacter\tnone\tdungeon");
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
    };
    ASSERT_EQ(bridged.size(), static_cast<std::size_t>(Event::Count) - 2) << "every event but the runtime's two";
    for (const Bridged &each : bridged) {
        ASSERT_FALSE(each.active()) << script::Events()[static_cast<std::size_t>(each.event)].name;
        script::Bridge(host, each.event, true);
        EXPECT_TRUE(each.active()) << script::Events()[static_cast<std::size_t>(each.event)].name;
        script::Bridge(host, each.event, false);
        EXPECT_FALSE(each.active()) << script::Events()[static_cast<std::size_t>(each.event)].name;
    }
}

} // namespace dc::test
