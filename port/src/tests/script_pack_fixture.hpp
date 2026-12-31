#pragma once

#include <filesystem>
#include <format>
#include <fstream>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "combat/control.hpp"
#include "combat/hooks.hpp"
#include "dialog/hooks.hpp"
#include "dungeon/hooks.hpp"
#include "economy/hooks.hpp"
#include "enemies/hooks.hpp"
#include "enemies/species.hpp"
#include "fishing/framework.hpp"
#include "fishing/hooks.hpp"
#include "fishing/host.hpp"
#include "georama/hooks.hpp"
#include "item/hooks.hpp"
#include "item/host.hpp"
#include "itemdata.hpp"
#include "platform/datapacks.hpp"
#include "platform/mod_report.hpp"
#include "quest/documents.hpp"
#include "quest/framework.hpp"
#include "script/bridges.hpp"
#include "script/host.hpp"
#include "script/state.hpp"
#include "shop/hooks.hpp"
#include "shop/stock.hpp"
#include "tags/tags.hpp"
#include "tests/data_fixture.hpp"
#include "tests/stub_game.hpp"
#include "town/hooks.hpp"
#include "ui/notices.hpp"
#include "dialog/script_choice.hpp"
#include "ui/script_hud.hpp"
#include "world/hooks.hpp"

// A pack's scripts run as the game runs them, headless (script_fixtures_test.cpp, script_stress_test.cpp): the pack copied into a datapacks
// folder of its own, its documents read and its scripts started on a save being played; and every hook and event a script takes part in
// fired once, about things the packs attach scripts to.
namespace dc::test {

class ScriptPackRun {
public:
    // A turn long enough for every handler however slow the machine: a cut one would be an error, not what's tested.
    static script::Limits Roomy() {
        script::Limits roomy;
        roomy.pack_ms = 60000.0;
        roomy.total_ms = 60000.0;
        roomy.start_ms = 60000.0;
        roomy.hook_ms = 60000.0;
        roomy.hook_tick_ms = 60000.0;
        return roomy;
    }

    // The pack at pack, copied in as folder and loaded alone, its scripts started with limits; what they print is kept in printed.
    ScriptPackRun(const char *name, const std::filesystem::path &pack, const std::string &folder, script::Limits limits)
        : undo_(datafix::TempDir(name)) {
        const std::filesystem::path &dir = undo_.dir;
        namespace fs = std::filesystem;
        fs::create_directories(dir / "datapacks");
        fs::create_directories(dir / "data");
        fs::copy(pack, dir / "datapacks" / folder, fs::copy_options::recursive);
        std::ofstream(dir / "datapacks/datapacks.json") << std::format(R"({{"schema_version": 1, "load_order": ["{}"]}})", folder);
        // Everything reported from here on is the pack's, its documents' readers included.
        platform::mod_report::Clear();
        platform::datapacks::Load(dir / "data", {});
        item::Load();
        tags::Load();
        fishing::Load();
        shop::LoadStock();
        quest::Clear();
        quest::LoadDocuments();
        quest::RegisterDocuments();

        // A save being played, the player walking freely: every call can be made.
        game.party = 2;
        game.bag_room = 10;
        game.lives[0] = {.hp = 40, .max_hp = 80, .water = 20.0, .max_water = 30.0};
        game.lives[1] = {.hp = 30, .max_hp = 60, .water = 20.0, .max_water = 30.0};
        game.stamina = 50.0;
        quest::SetGame(&game);
        // A live monster on the floor, in place 1, whose model has a fall, a get-up and a hit reaction (combat/control.hpp).
        combat::UseMotionKeys("e17a", {{.name = "idle", .start = 0, .end = 30}, {.name = "damage_1", .start = 30, .end = 40},
                                       {.name = "damage_2", .start = 40, .end = 70}, {.name = "get_up", .start = 70, .end = 90}});
        combat::MonsterStarted(1, enemies::SpeciesEntry("vanilla:wednesday"), "e17a");
        game.monsters[1] = {.hp = 20, .max_hp = 20, .defense = 2, .reward_exp = 3, .reward_money = 5, .drop_item = -1, .x = 40.0f, .y = 0.0f, .z = 60.0f};
        script::LoadStateChunk(nullptr);
        script::Load([this](std::string_view, std::string_view text) { printed.emplace_back(text); }, limits);
    }

    ScriptPackRun(const ScriptPackRun &) = delete;
    ScriptPackRun &operator=(const ScriptPackRun &) = delete;

    // What the scripts print, and the save being played: before undo_, so they outlive its Stop (the stopping handlers print).
    std::vector<std::string> printed;
    StubGame                 game;

private:
    // The folder and every global the run sets, undone as it goes: whole before the constructor's body, so a throw there (a pack
    // that can't be copied or read) undoes them too.
    struct Undo {
        std::filesystem::path dir;

        explicit Undo(std::filesystem::path made) : dir(std::move(made)) {}

        ~Undo() {
            script::Stop();
            script::CloseStores();
            script::CloseProfiles();
            quest::SetGame(nullptr);
            quest::Clear();
            combat::ReleaseAll();
            combat::ForgetMotionKeys();
            platform::datapacks::Clear();
            item::Load();
            tags::Load();
            fishing::Load();
            shop::LoadStock();
            ui::notices::Notices().Clear();
            ui::script_hud::Clear();
            dialog::script_choice::Clear();
            platform::mod_report::Clear();
            // A destructor mustn't throw: a folder that can't go (a file held open) is left.
            std::error_code ignored;
            std::filesystem::remove_all(dir, ignored);
        }

        Undo(const Undo &) = delete;
        Undo &operator=(const Undo &) = delete;
    };

    Undo undo_;
};

// Every hook a script takes part in, every event before (the hooks' handlers) and after (what scripts hear), and the posts made from
// the game's own code, about species, bread and fish, for the things the packs attach scripts to.
inline void FireEveryHookAndEvent(int species, const fishing::Species *fish) {
    combat::MonsterDamage damage{.species = species, .hp = 10, .max_hp = 20, .damage = 4.0f};
    combat::MonsterDamageHook().Run(damage);
    combat::EnemyPoise poise{.species = species, .slot = 1, .move = combat::hits::Move::Combo, .step = 1, .poise = 30.0f, .max_poise = 30.0f, .damage = 10.0f};
    combat::EnemyPoiseHook().Run(poise);
    combat::StaminaCost stamina{.character = 0, .action = 37, .move = combat::hits::Move::Combo, .step = 2, .gauge = 60.0f, .cost = true, .amount = 25.0f};
    combat::StaminaCostHook().Run(stamina);
    combat::StaminaRegen regen{.character = 0, .speed = 30, .gauge = 60.0f, .gain = 1.0f};
    combat::StaminaRegenHook().Run(regen);
    combat::PlayerDamage hurt{.hp = 30, .max_hp = 80, .slot = 1, .species = species, .damage = 5};
    combat::PlayerDamageHook().Run(hurt);
    combat::EnemyDrops drops{.species = species};
    combat::EnemyDropsHook().Run(drops);
    dialog::TalkLine line{.town = 0, .villager = 1};
    dialog::TalkLineHook().Run(line);
    dungeon::ChestFill chest{.dungeon = 1, .floor = 2};
    dungeon::ChestFillHook().Run(chest);
    dungeon::FloorGenerating generating{.dungeon = 1, .floor = 2, .seed = 99};
    dungeon::FloorGeneratingHook().Run(generating);
    dungeon::RunFloorLimit({.dungeon = 1, .floor = 2, .limit = -1, .fixed = false});
    dungeon::ThirstDrain thirst{.character = 0, .dungeon = 1, .floor = 2, .weapon = game::ITEM_WEAPON_DAGGER, .drain = 0.0036f};
    dungeon::ThirstDrainHook().Run(thirst);
    economy::MoneyGain gain{.amount = 40, .source = economy::MoneySource::Pickup};
    economy::GainHook().Run(gain);
    economy::MoneySpend spend{.amount = 40, .source = economy::MoneySource::Stolen, .held = 200};
    economy::SpendHook().Run(spend);
    item::ItemUseAmount amount{.item = game::ITEM_BREAD, .now = 10, .most = 80, .amount = 30};
    item::ItemUseAmountHook().Run(amount);
    item::BuildUpAllowed build_up{.weapon = game::ITEM_WEAPON_DAGGER, .into = game::ITEM_WEAPON_BASELARD, .character = 0, .level = 3};
    item::BuildUpAllowedHook().Run(build_up);
    shop::ShopPrice price{.item = game::ITEM_BREAD, .price = 30};
    shop::ShopPriceHook().Run(price);
    shop::ShopStock stock{.shop = "vanilla:norune_shop", .goods = {{.item = game::ITEM_BREAD, .price = 30}}};
    shop::RunShopStock(stock);

    combat::MonsterKilled kill{.slot = 1, .character = 0, .weapon = -1, .species = species, .max_hp = 20};
    combat::MonsterKilledHook().RunBefore(kill);
    combat::MonsterKilledHook().RunAfter(kill);
    enemies::EnemySpawn spawn{.dungeon = 1, .floor = 2, .source = enemies::SpawnSource::Floor, .species = species, .event_flag = -1, .max_hp = 20};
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
    town::EventStart start{.map = 0, .program = 3, .villager = 1, .item = -1};
    town::EventStartHook().RunBefore(start);
    town::EventStartHook().RunAfter(start);
    georama::PartPlace place{.town = 0, .part = 3, .x = 40.0f, .z = 20.0f, .placed = 0, .stock = 1};
    georama::PlaceHook().RunBefore(place);
    georama::PlaceHook().RunAfter(place);
    georama::PartAllowedAsk allowed{.town = 0, .part = 3, .x = 40.0f, .z = 20.0f};
    georama::PartAllowedHook().Run(allowed);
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
    script::PostPeriodChanged(1, 3, 0);
    script::PostSaveWritten(1, false, 1);
    script::PostPartyJoined(1, 2);
    script::PostPartObtained(0, 3, 1);
    script::PostFloorReached(1, 3);
    script::PostKnockedOut(0, 1, 3);
    script::PostInteriorEntered(0, "nhouse1", 0);
    script::PostInteriorLeft(0, "nhouse1", false);
    script::PostPlayerRevived(0, game::ITEM_REVIVAL_POWDER, true);
    script::PostWeaponBroken(game::ITEM_BREAD, 0, "wear");
    script::PostStoryFlagChanged(1, false, true);
    script::PostStoryValueChanged(1, 0, 1);
    script::PostMapFlagChanged(0, 1, false, true);
    script::PostItemGiven(game::ITEM_BREAD, 1, "quest");
    script::PostItemRemoved(game::ITEM_BREAD, 1, "quest");
    script::PostShopClosed("vanilla:gaffer", "");
    script::PostThirstChanged(0, 5.0, 60.0, false);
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
    script::PostDoorOpened(1, 3, "north", game::ITEM_BREAD);
    script::PostDoorLocked(1, 3, "north", -1);
    script::PostEnemyState(17, 1, species, "downed", "down");
    script::PostEnemyState(17, 1, species, "staggered", "stagger");
    script::PostEnemyRecovered(17, 1, species, "downed", "down", "finished");
    script::PostSaveLoaded(1, false, 1);
    script::PostNewGame();
    script::PostQuestStage("v1_scripted:quest", "next", "start", "start");
    script::PostEnemyHit(1, species, 0, -1, 0, 5, 10, 20, false, nullptr);
    script::PostActiveChanged(0, 1, "player", "");
    script::PostChoiceMade("fixture", 1, false, "");
}

} // namespace dc::test
