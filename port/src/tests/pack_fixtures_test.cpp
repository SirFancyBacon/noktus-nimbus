#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <filesystem>
#include <format>
#include <fstream>
#include <set>
#include <span>
#include <sstream>
#include <string>
#include <vector>

#include "combat/hooks.hpp"
#include "combat/poise.hpp"
#include "dialog/hooks.hpp"
#include "dungeon/hooks.hpp"
#include "dungeon/loot.hpp"
#include "dungeon/rules.hpp"
#include "enemies/floors.hpp"
#include "enemies/species.hpp"
#include "enemies/stats.hpp"
#include "fishing/framework.hpp"
#include "fishing/host.hpp"
#include "georama/tables.hpp"
#include "hooks/hooks.hpp"
#include "item/framework.hpp"
#include "item/hooks.hpp"
#include "item/host.hpp"
#include "itemdata.hpp"
#include "monstorunit.hpp"
#include "platform/datapacks.hpp"
#include "platform/mod_report.hpp"
#include "qol/features.hpp"
#include "quest/documents.hpp"
#include "quest/framework.hpp"
#include "shop.hpp"
#include "shop/hooks.hpp"
#include "shop/stock.hpp"
#include "sound/soundtrack.hpp"
#include "tags/tags.hpp"
#include "tests/platform_fixture.hpp"

namespace dc::test {

using namespace dc::game;
using namespace dc::platform;

namespace {

namespace fs = std::filesystem;

// The packs of the mod API's version 1 (port/src/tests/packs_v1, README.md there): every kind of document in the forms
// version 1 promises, as packs made for 1.0 hold them. Every later build must still load them, unchanged, with nothing
// refused or reported: a change to a reader that breaks a 1.0 pack fails here.
class PacksV1 : public ::testing::Test {
protected:
    fs::path directory = fs::canonical(fs::temp_directory_path()) / std::format("dc_packs_v1_{}", ProcessId());
    fs::path data = directory / "data";

    void SetUp() override {
        fs::remove_all(directory);
        fs::create_directories(data);
        fs::copy(fs::path(__FILE__).parent_path() / "packs_v1", directory / "datapacks", fs::copy_options::recursive);
        std::ofstream(directory / "datapacks/datapacks.json")
            << R"({"schema_version": 1, "load_order": ["full", "qol", "enhanced_fishing", "legacy", "forms", "bare", "examples"]})";
    }

    void TearDown() override {
        datapacks::Clear();
        LoadAll();
        quest::Clear();
        fs::remove_all(directory);
    }

    // Every framework's documents, in the order the game reads them as it starts (app/gameloop.cpp).
    static void LoadAll() {
        item::Load();
        fishing::Load();
        tags::Load();
        dungeon::LoadRules();
        dungeon::LoadLoot();
        shop::LoadStock();
        enemies::LoadFloors();
        enemies::LoadSpeciesStats();
        combat::LoadRules();
        georama::Load();
        qol::Load();
        sound::LoadPackMusic();
        quest::LoadDocuments();
        hooks::LoadRules();
    }
};

TEST_F(PacksV1, EveryVersionOneDocumentLoadsWithNothingRefusedOrReported) {
    mod_report::Clear();
    testing::internal::CaptureStderr();
    datapacks::Load(data, {});
    LoadAll();
    const std::string told = testing::internal::GetCapturedStderr();

    // Nothing in the report but the conflicts these packs make by design: later packs' full documents over earlier ones'.
    const std::set<std::string> expected = {
        "gameplay/dungeon/rules.json",   "gameplay/fishing/fish.json",      "gameplay/fishing/places.json",
        "gameplay/items/items.json",     "gameplay/items/attachments.json", "gameplay/items/dungeon_keys.json",
        "gameplay/georama/atla.json",    "gameplay/georama/parts.json",
    };
    std::set<std::string> conflicts;
    for (const mod_report::Entry &entry : mod_report::Entries()) {
        if (entry.kind == mod_report::Kind::Conflict) {
            conflicts.insert(entry.part);
        } else {
            ADD_FAILURE() << entry.source << ": " << entry.message;
        }
    }
    EXPECT_EQ(conflicts, expected);
    // Nor in the log, where a few readers say what isn't in the report: only the conflicts, and the examples' build-up
    // patch removing a link of the game's own chart.
    std::istringstream lines(told);
    for (std::string line; std::getline(lines, line);) {
        // Every reader's own prefix that a pack's file can bring a line under.
        if (line.starts_with("config:") || line.starts_with("datapacks:") || line.starts_with("items:") || line.starts_with("standard motions:")) {
            EXPECT_TRUE(line.contains(": used instead of ") || line.contains("what gameplay/items/weapons.json set")) << line;
        }
    }

    // What the packs say is what the game holds: a value of each form.
    EXPECT_EQ(GetItemData(ITEM_REPAIR_POWDER)->stack_kind, 0) << "qol's patch, its row by id";
    EXPECT_EQ(PriceList[ITEM_CHEESE - ITEM_ATTACH_START].buy_price, 77) << "a pack without a manifest";
    // A tag: its IDs, and the game's fish tag in its place, after them.
    const std::vector<std::string> *snacks = tags::Members("chronicle:snacks", tags::Of::Item);
    ASSERT_NE(snacks, nullptr);
    ASSERT_GE(snacks->size(), 3u);
    EXPECT_EQ((*snacks)[0], "vanilla:bread");
    EXPECT_EQ((*snacks)[1], "vanilla:cheese");
    EXPECT_TRUE(item::Find((*snacks)[2]) != nullptr && item::Find((*snacks)[2])->Has<item::Fish>());
    const item::Def *glow_worm = item::Find("chronicle:glow_worm");
    ASSERT_NE(glow_worm, nullptr);
    const auto list = [](int dungeon, int side, int floor) {
        const auto &lists = dungeon::Loot(dungeon).chests[side];
        const auto  found = std::ranges::find(lists, floor, &dungeon::ChestList::floor);
        return found != lists.end() ? found->items : std::vector<int>{};
    };
    const std::vector<int> moon_sea_back = list(4, 1, dungeon::kLowerFloors);
    EXPECT_TRUE(std::ranges::contains(moon_sea_back, glow_worm->number)) << "an edit by floor adds";
    EXPECT_EQ(list(4, 1, 5), std::vector<int>{ITEM_POTATO_CAKE}) << "a floor's own list";
    EXPECT_EQ(list(3, 0, dungeon::kLowerFloors), (std::vector<int>{ITEM_BREAD, ITEM_CHEESE})) << "a dungeon by its number";
    EXPECT_EQ(dungeon::TurnedDown(4, ITEM_BREAD), 25) << "a dungeon by its bare name";
    EXPECT_FALSE(std::ranges::contains(list(1, 0, dungeon::kUpperFloors), ITEM_CHEESE)) << "a remove alone";
    EXPECT_EQ(dungeon::Loot(1).clown[0].upper[1], std::vector<int>{ITEM_CHEESE}) << "the clown's second half";
    EXPECT_FALSE(std::ranges::contains(dungeon::Loot(1).clown[0].upper[0], ITEM_BREAD)) << "an offer's edit takes away";
    EXPECT_EQ(std::ranges::count(dungeon::Loot(1).clown[0].upper[0], ITEM_CHEESE), 2) << "and adds, beside the one it had";
    EXPECT_EQ(dungeon::Loot(1).clown[0].lower[0], std::vector<int>{ITEM_BREAD});
    EXPECT_EQ(dungeon::Loot(1).clown[0].lower[1].back(), ITEM_CHEESE) << "an edit of the first half's other offer";
    // Item rows named by one key land on their own items: every row as the pack gives it.
    const fs::path packs = fs::path(__FILE__).parent_path() / "packs_v1";
    const nlohmann::json items = nlohmann::json::parse(std::ifstream(packs / "legacy/gameplay/items/items.json"));
    for (const nlohmann::json &row : items["items"]) {
        const ITEM_DATA *data = GetItemData(row["item_no"].get<int>());
        ASSERT_NE(data, nullptr);
        EXPECT_EQ(data->sort_key, row["sort_key"].get<int>()) << row.dump();
        EXPECT_EQ(data->vol, row["vol"].get<int>()) << row.dump();
    }
    // The examples' patch, which comes after, changes one of them: that row as patched.
    const nlohmann::json attachments = nlohmann::json::parse(std::ifstream(packs / "legacy/gameplay/items/attachments.json"));
    const nlohmann::json patched = nlohmann::json::parse(std::ifstream(packs / "examples/gameplay/items/attachments.patch.json"));
    for (nlohmann::json row : attachments["attachments"]) {
        const item::Def *def = item::Find(row["id"].get<std::string>());
        ASSERT_NE(def, nullptr) << row.dump();
        for (const nlohmann::json &change : patched["attachments"]) {
            if (change.value("item_no", -1) == def->number) {
                row.update(change);
            }
        }
        const ATTACH_DATA *data = GetAttachData(def->number);
        ASSERT_NE(data, nullptr) << row.dump();
        EXPECT_EQ(data->attack, row["attack"].get<int>()) << row.dump();
        EXPECT_EQ(std::vector<int>(std::begin(data->elem), std::end(data->elem)), row["elem"].get<std::vector<int>>()) << row.dump();
    }
    const auto species = [](int dungeon, int floor) {
        const std::span<const int> on = enemies::FloorSpecies(dungeon, floor, false);
        return std::vector<int>(on.begin(), on.end());
    };
    EXPECT_TRUE(std::ranges::contains(species(0, 2), enemies::SpeciesEntry("vanilla:halloween"))) << "a floor's edit adds";
    EXPECT_FALSE(std::ranges::contains(species(0, 2), enemies::SpeciesEntry("vanilla:dasher"))) << "and takes away";
    EXPECT_EQ(species(2, 0), (std::vector<int>{enemies::SpeciesEntry("vanilla:cave_bat"), enemies::SpeciesEntry("vanilla:statue")}))
        << "a dungeon by its number";
    // Species' stats: a patch's fields, an element's among the rest, and an item taken away.
    const game::MONSTOR_MODEL &dasher = game::MonstorTable[enemies::SpeciesEntry("vanilla:dasher")];
    EXPECT_EQ(dasher.max_hp, 120);
    EXPECT_EQ(dasher.defense, 6);
    const game::MONSTOR_MODEL &bat = game::MonstorTable[enemies::SpeciesEntry("vanilla:cave_bat")];
    EXPECT_EQ(bat.steal_item, ITEM_BREAD) << "an item by its ID";
    EXPECT_EQ(bat.attachment_weight[3], 40) << "one element of the five";
    EXPECT_EQ(game::MonstorTable[enemies::SpeciesEntry("vanilla:master_jacket")].rare_item, -1) << "null, no rare item";
    // Species' poise and the combat rules.
    ASSERT_NE(combat::SpeciesPoise(enemies::SpeciesEntry("vanilla:dasher")), nullptr);
    EXPECT_FLOAT_EQ(combat::SpeciesPoise(enemies::SpeciesEntry("vanilla:dasher"))->meter, 15.0f) << "a meter alone";
    const combat::PoiseSettings *skeleton_poise = combat::SpeciesPoise(enemies::SpeciesEntry("vanilla:skeleton_soldier"));
    ASSERT_NE(skeleton_poise, nullptr);
    ASSERT_TRUE(skeleton_poise->down);
    EXPECT_EQ(skeleton_poise->down->upright, 9);
    const combat::PoiseSettings *utan = combat::SpeciesPoise(enemies::SpeciesEntry("vanilla:master_utan"));
    ASSERT_NE(utan, nullptr);
    EXPECT_EQ(utan->flinch, combat::Flinch::Never);
    EXPECT_EQ(utan->on_break, combat::Break::Stagger);
    EXPECT_FLOAT_EQ(*utan->damage_bonus, 1.3f);
    EXPECT_FLOAT_EQ(combat::CurrentRules().heavy_poise, 20.0f);
    EXPECT_FLOAT_EQ(combat::CurrentRules().regen_rate, 13.0f) << "left out: its default";
    // Hook rules: one on the damage, one setting a skeleton's drop to bread with half its money, one pinning a floor's seed, one
    // taking large boxes' traps off, one on a shop's prices, one on what snacks heal, one giving the undead's guarded hits chip damage,
    // one on a villager's line.
    EXPECT_TRUE(combat::MonsterDamageHook().Active());
    combat::EnemyDrops drops{.species = enemies::SpeciesEntry("vanilla:skeleton_soldier"), .drop = combat::DropKind::Money, .money = 40};
    combat::RunEnemyDrops(drops);
    EXPECT_EQ(drops.item, ITEM_BREAD) << "a rule sets an item by its ID";
    EXPECT_EQ(drops.money, 20);
    EXPECT_TRUE(dungeon::FloorGeneratingHook().Active()) << "a rule pinning a floor's seed";
    dungeon::ChestFill chest{.large = true, .item = ITEM_WEAPON_DAGGER, .trap = 3};
    dungeon::RunChestFill(chest);
    EXPECT_EQ(chest.trap, 0) << "a rule taking the traps off large boxes";
    EXPECT_TRUE(shop::ShopPriceHook().Active()) << "a rule on a shop's prices";
    EXPECT_EQ(item::RunItemUseAmount({.item = ITEM_BREAD, .effect = item::UseEffect::Heal, .most = 100, .amount = 30}), 45) << "a rule on what snacks heal";
    EXPECT_EQ(item::RunItemUseAmount({.item = ITEM_BREAD, .effect = item::UseEffect::Water, .most = 100, .amount = 30}), 30);
    const int skeleton = enemies::SpeciesEntry("vanilla:skeleton_soldier");
    EXPECT_EQ(combat::RunPlayerDamage({.slot = 0, .species = skeleton, .source = combat::PlayerHitSource::Blow, .kind = 3, .guarded = true, .incoming = 9}), 2)
        << "a rule giving a guarded hit chip damage";
    EXPECT_EQ(combat::RunPlayerDamage({.slot = 0, .species = skeleton, .source = combat::PlayerHitSource::Blow, .kind = 3, .incoming = 9, .damage = 9}), 9)
        << "an open hit stays the game's";
    // A rule giving a Norune villager a later line once Xiao is in the party (a party of one in the tests: the game's line).
    EXPECT_TRUE(dialog::TalkLineHook().Active()) << "a rule on a villager's line";

    // What the packs add: custom items, weapons and attachments, with pack pictures and models; a species; quests.
    for (const char *id : {"chronicle:glow_worm", "blades:frost_dagger", "gems:ice_shard", "forms:lamp", "forms:ice_blade", "forms:ice_gem"}) {
        EXPECT_NE(item::Find(id), nullptr) << id;
    }
    EXPECT_NE(fishing::FindSpecies("chronicle:moon_trout"), nullptr);
    std::set<std::string> quests;
    for (const auto &[key, text] : quest::DocumentStrings()) {
        quests.insert(key.substr(0, key.find('.', std::string_view("quest.").size())));
    }
    for (const char *quest : {"quest.chronicle:bait_shop", "quest.rutys_rods", "quest.forms:watcher", "quest.carls_slingshot"}) {
        EXPECT_TRUE(quests.contains(quest)) << quest;
    }
}

} // namespace

} // namespace dc::test
