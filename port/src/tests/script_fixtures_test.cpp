#include <gtest/gtest.h>

#include <filesystem>
#include <format>
#include <fstream>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "combat/hooks.hpp"
#include "dialog/hooks.hpp"
#include "dungeon/hooks.hpp"
#include "enemies/hooks.hpp"
#include "enemies/species.hpp"
#include "fishing/framework.hpp"
#include "fishing/hooks.hpp"
#include "fishing/host.hpp"
#include "hooks/hooks.hpp"
#include "item/hooks.hpp"
#include "item/host.hpp"
#include "itemdata.hpp"
#include "platform/datapacks.hpp"
#include "platform/mod_report.hpp"
#include "quest/framework.hpp"
#include "script/api.hpp"
#include "script/attach.hpp"
#include "script/bridges.hpp"
#include "script/host.hpp"
#include "script/state.hpp"
#include "shop/hooks.hpp"
#include "tags/tags.hpp"
#include "tests/data_fixture.hpp"
#include "tests/stub_game.hpp"
#include "town/hooks.hpp"
#include "world/hooks.hpp"

// The mod API's version 1 scripts (port/src/tests/packs_v1/scripted, README.md there): a pack made for 1.0 that uses every call, event,
// hook and attached script's handler, run as the game runs it, headless. Every later build must run it with nothing reported, and every
// name the game declares must be one a fixture pack uses, so the fixtures grow with the API and a name 1.0 promised never goes.
namespace dc::test {

namespace {

namespace fs = std::filesystem;
namespace mod_report = platform::mod_report;

// The names a pack can use, as the fixture prints them reached.
std::set<std::string> Declared() {
    std::set<std::string> names;
    for (const script::Call &call : script::Calls()) {
        names.insert(std::format("call {}.{}", call.domain, call.name));
    }
    for (const script::EventInfo &event : script::Events()) {
        names.insert(std::format("event {}", event.name));
        if (!event.alias.empty()) {
            names.insert(std::format("event {}", event.alias));
        }
    }
    for (const hooks::Hook *hook : hooks::All()) {
        if (hook->Declared().id.starts_with("vanilla:") && hook->TakesScripts()) {
            names.insert(std::format("hook {}", hook->Declared().id));
        }
    }
    for (const script::AttachHandler &handler : script::AttachHandlers()) {
        names.insert(std::format("attached {} {}", script::OfWord(handler.of), handler.name));
    }
    return names;
}

} // namespace

TEST(ScriptFixtures, TheVersionOnePackUsesEveryNameWithNothingReported) {
    const fs::path dir = datafix::TempDir("script_fixtures");
    // Before cleanup, which outlives it: Stop, as cleanup calls it, runs the stopping handlers, which print to it.
    std::vector<std::string> printed;
    StubGame                 game;

    struct Cleanup {
        fs::path dir;

        explicit Cleanup(fs::path made) : dir(std::move(made)) {}

        ~Cleanup() {
            script::Stop();
            script::CloseStores();
            quest::SetGame(nullptr);
            platform::datapacks::Clear();
            item::Load();
            tags::Load();
            fishing::Load();
            mod_report::Clear();
            fs::remove_all(dir);
        }

        Cleanup(const Cleanup &) = delete;
        Cleanup &operator=(const Cleanup &) = delete;
    } const cleanup(dir);

    fs::create_directories(dir / "datapacks");
    fs::create_directories(dir / "data");
    fs::copy(fs::path(__FILE__).parent_path() / "packs_v1/scripted", dir / "datapacks/scripted", fs::copy_options::recursive);
    std::ofstream(dir / "datapacks/datapacks.json") << R"({"schema_version": 1, "load_order": ["scripted"]})";
    // Everything reported from here on is the pack's, its documents' readers included.
    mod_report::Clear();
    platform::datapacks::Load(dir / "data", {});
    item::Load();
    tags::Load();
    fishing::Load();

    // A save being played, the player walking freely: every call can be made.
    game.party = 2;
    game.bag_room = 10;
    game.lives[0] = {.hp = 40, .max_hp = 80, .water = 20.0, .max_water = 30.0};
    game.lives[1] = {.hp = 30, .max_hp = 60, .water = 20.0, .max_water = 30.0};
    quest::SetGame(&game);
    script::LoadStateChunk(nullptr);

    // A turn long enough for every handler however slow the machine: a cut one would be an error, not what's tested.
    script::Limits roomy;
    roomy.pack_ms = 60000.0;
    roomy.total_ms = 60000.0;
    roomy.start_ms = 60000.0;
    roomy.hook_ms = 60000.0;
    roomy.hook_tick_ms = 60000.0;
    script::Load([&printed](std::string_view, std::string_view text) { printed.emplace_back(text); }, roomy);

    const int skeleton = enemies::SpeciesEntry("vanilla:skeleton_soldier");
    ASSERT_GE(skeleton, 0);
    const fishing::Species *fish = fishing::FindSpecies("vanilla:fish_0");
    ASSERT_NE(fish, nullptr);

    // The first tick: runtime.started, whose handler makes every call and then waits a tick.
    script::Deliver();
    script::Deliver();

    // Every hook a script takes part in.
    combat::MonsterDamage damage{.species = skeleton, .hp = 10, .max_hp = 20, .damage = 4.0f};
    combat::MonsterDamageHook().Run(damage);
    combat::PlayerDamage hurt{.hp = 30, .max_hp = 80, .damage = 5};
    combat::PlayerDamageHook().Run(hurt);
    combat::EnemyDrops drops{.species = skeleton};
    combat::EnemyDropsHook().Run(drops);
    dialog::TalkLine line{.town = 0, .villager = 1};
    dialog::TalkLineHook().Run(line);
    dungeon::ChestFill chest{.dungeon = 1, .floor = 2};
    dungeon::ChestFillHook().Run(chest);
    dungeon::FloorGenerating generating{.dungeon = 1, .floor = 2, .seed = 99};
    dungeon::FloorGeneratingHook().Run(generating);
    item::ItemUseAmount amount{.item = game::ITEM_BREAD, .now = 10, .most = 80, .amount = 30};
    item::ItemUseAmountHook().Run(amount);
    shop::ShopPrice price{.item = game::ITEM_BREAD, .price = 30};
    shop::ShopPriceHook().Run(price);

    // Every event, before (the hooks' handlers) and after (what scripts hear), and the attached scripts' things in them.
    combat::MonsterKilled kill{.slot = 1, .character = 0, .weapon = -1, .species = skeleton, .max_hp = 20};
    combat::MonsterKilledHook().RunBefore(kill);
    combat::MonsterKilledHook().RunAfter(kill);
    enemies::EnemySpawn spawn{.dungeon = 1, .floor = 2, .source = enemies::SpawnSource::Floor, .species = skeleton, .event_flag = -1, .max_hp = 20};
    enemies::EnemySpawnHook().RunBefore(spawn);
    enemies::EnemySpawnHook().RunAfter(spawn);
    item::ItemPickup pickup{.source = item::PickupSource::Chest, .item = game::ITEM_BREAD};
    item::ItemPickupHook().RunBefore(pickup);
    item::ItemPickupHook().RunAfter(pickup);
    item::ItemUse use{.item = game::ITEM_BREAD, .character = 0, .weapon = -1};
    item::ItemUseHook().RunBefore(use);
    item::ItemUseHook().RunAfter(use);
    dialog::Talk talk{.town = 0, .villager = 1};
    dialog::TalkHook().RunBefore(talk);
    dialog::TalkHook().RunAfter(talk);
    town::EventStart start{.map = 0, .program = 3, .villager = -1, .item = -1};
    town::EventStartHook().RunBefore(start);
    town::EventStartHook().RunAfter(start);
    world::MapJumpRequest jump{.from = 0, .to = 1};
    world::MapJumpHook().RunBefore(jump);
    world::MapJumpHook().RunAfter(jump);
    fishing::FishCatch caught{.species = fish, .size = 120};
    fishing::CatchHook().RunBefore(caught);
    fishing::CatchHook().RunAfter(caught);
    fishing::LostHook().RunAfter({.species = fish});
    dungeon::FloorGeneratedHook().RunAfter({.dungeon = 1, .floor = 2, .gate_key = -1});
    script::PostSceneEntered(0, -1);
    script::PostSceneEntered(200, 1);
    script::PostFloorEntered(1, 2);
    script::PostDayPassed(2);
    script::PostSaveLoaded(1, false);
    script::PostNewGame();
    script::PostQuestStage("v1_scripted:quest", "next", "start", "start");
    script::PostEnemyHit(1, skeleton, 0, -1, 0, 5, 10, 20, false);
    script::Deliver();
    script::Stop();

    for (const mod_report::Entry &entry : mod_report::Entries()) {
        ADD_FAILURE() << entry.source << ": " << entry.message;
    }
    std::set<std::string> reached;
    for (const std::string &text : printed) {
        if (!text.starts_with("reached ")) {
            continue;
        }
        std::string what = text.substr(8);
        if (what.starts_with("attached ")) {
            // "attached <kind> <handler> <thing>...": the thing's ID and what follows aren't the name.
            const std::size_t kind_end = what.find(' ', 9);
            const std::size_t handler_end = what.find(' ', kind_end + 1);
            what = what.substr(0, handler_end);
        }
        reached.insert(std::move(what));
    }
    for (const std::string &name : Declared()) {
        EXPECT_TRUE(reached.contains(name)) << name << ": no fixture pack uses it (port/src/tests/packs_v1/README.md)";
    }
    // The other way: every name 1.0 gave is still there and reached (a handler dropped from its kind would otherwise just never run).
    std::ifstream names(fs::path(__FILE__).parent_path() / "packs_v1/scripted.names");
    ASSERT_TRUE(names.good());
    int frozen = 0;
    for (std::string name; std::getline(names, name);) {
        if (name.empty() || name.starts_with('#')) {
            continue;
        }
        frozen++;
        EXPECT_TRUE(reached.contains(name)) << name << ": 1.0 gave it, and it's gone or no longer reached";
    }
    EXPECT_GT(frozen, 0);
    EXPECT_TRUE(reached.contains("waited")) << "the calls' handler went on after its wait";
}

} // namespace dc::test
