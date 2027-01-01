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

#include "combat/actions.hpp"
#include "combat/hooks.hpp"
#include "combat/monsters.hpp"
#include "combat/poise.hpp"
#include "dialog/hooks.hpp"
#include "dungeon/hooks.hpp"
#include "dungeon/loot.hpp"
#include "dungeon/rules.hpp"
#include "enemies/custom.hpp"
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
#include "data/pack_models.hpp"
#include "localize/localize.hpp"
#include "platform/config.hpp"
#include "platform/mod_report.hpp"
#include "platform/pack_settings.hpp"
#include "qol/features.hpp"
#include "quest/documents.hpp"
#include "quest/framework.hpp"
#include "shop.hpp"
#include "shop/hooks.hpp"
#include "save/character_settings.hpp"
#include "shop/stock.hpp"
#include "sound/published.hpp"
#include "sound/soundtrack.hpp"
#include "tags/tags.hpp"
#include "tests/platform_fixture.hpp"
#include "ui/node/scene_document.hpp"
#include "world/grass.hpp"
#include "world/legs.hpp"
#include "world/vegetation.hpp"
#include "world/wind.hpp"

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
            << R"({"schema_version": 1, "load_order": ["full", "qol", "enhanced_fishing", "improved_weapon_ui", "legacy", "forms", "bare", "examples"]})";
    }

    void TearDown() override {
        datapacks::Clear();
        LoadAll();
        ConfigSetCharacterHook(nullptr); // as CharacterSettingsStart left them
        ConfigSetCharacterKeys({});
        quest::Clear();
        fs::remove_all(directory);
    }

    // Every framework's documents, in the order the game reads them as it starts (app/gameloop.cpp).
    static void LoadAll() {
        localize::LocalizeReloadLanguage(); // the packs' strings join the game's own
        item::Load();
        fishing::Load();
        enemies::LoadCustomSpecies();
        tags::Load();
        dungeon::LoadRules();
        dungeon::LoadLoot();
        shop::LoadStock();
        enemies::LoadFloors();
        enemies::LoadSpeciesStats();
        combat::LoadRules();
        world::wind::Load();
        world::grass::Load();
        world::legs::Load();
        world::vegetation::Load();
        sound::LoadPackMusic();
        georama::Load();
        qol::Load();
        quest::LoadDocuments();
        ui::node::LoadUiDocuments();
        combat::LoadActions();
        combat::monsters::LoadMonsters();
        hooks::LoadRules();
        save::CharacterSettingsStart(); // the settings the packs hold, checked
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
        "gameplay/georama/atla.json",    "gameplay/georama/parts.json",     "gameplay/combat/actions.json",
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
    // A custom species: its entry past retail's, its base's row with its own stats, poise and name, on the floor the patch adds it to.
    const int grave_knight = enemies::SpeciesEntry("chronicle:grave_knight");
    ASSERT_EQ(grave_knight, enemies::kVanillaSpecies);
    EXPECT_TRUE(std::ranges::contains(species(0, 2), grave_knight)) << "a floor's edit adds a custom species";
    EXPECT_EQ(enemies::SpeciesBase(grave_knight), enemies::SpeciesEntry("vanilla:skeleton_soldier"));
    EXPECT_EQ(enemies::SpeciesRow(grave_knight)->max_hp, 260);
    EXPECT_EQ(enemies::SpeciesRow(grave_knight)->attachment_weight[4], 200) << "its holy";
    EXPECT_EQ(enemies::SpeciesRow(grave_knight)->steal_item, ITEM_BREAD);
    ASSERT_NE(combat::SpeciesPoise(grave_knight), nullptr);
    EXPECT_FLOAT_EQ(combat::SpeciesPoise(grave_knight)->meter, 45.0f);
    EXPECT_EQ(enemies::CustomSpeciesName(grave_knight, "de_de"), "Grabritter");
    // An elite: of the skeleton soldier, a tenth of its spawns, loaded after the list on a floor listing it.
    const int captain = enemies::SpeciesEntry("chronicle:skeleton_captain");
    const std::vector<enemies::Elite> skeleton_elites = enemies::ElitesOf(enemies::SpeciesEntry("vanilla:skeleton_soldier"));
    ASSERT_EQ(skeleton_elites.size(), 1u);
    EXPECT_EQ(skeleton_elites[0].entry, captain);
    EXPECT_EQ(skeleton_elites[0].chance, 10);
    EXPECT_EQ(enemies::FloorKinds(0, 1, false).back(), captain) << "the floor the patch lists the skeleton on";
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
    EXPECT_FLOAT_EQ(combat::CurrentRules().perfect_guard, 0.2f);
    // The actions' events: Toan's combo with poise and stamina, his finisher armoured, his skill invincible at its start.
    const auto events_of = [](int action) {
        std::vector<const combat::Event *> found;
        for (const combat::Event &event : combat::Events(combat::Character::Toan)) {
            if (event.action == action) {
                found.push_back(&event);
            }
        }
        return found;
    };
    const auto has = [](const std::vector<const combat::Event *> &events, combat::Event::Type type) {
        return std::ranges::find(events, type, &combat::Event::type) != events.end();
    };
    const std::vector<const combat::Event *> finisher = events_of(40);
    ASSERT_TRUE(has(finisher, combat::Event::Type::Attack));
    EXPECT_FLOAT_EQ((*std::ranges::find(finisher, combat::Event::Type::Attack, &combat::Event::type))->poise, 12.0f);
    EXPECT_FLOAT_EQ((*std::ranges::find(finisher, combat::Event::Type::Attack, &combat::Event::type))->stamina, 5.0f);
    ASSERT_TRUE(has(finisher, combat::Event::Type::Armor));
    EXPECT_FLOAT_EQ((*std::ranges::find(finisher, combat::Event::Type::Armor, &combat::Event::type))->armor, 40.0f);
    EXPECT_TRUE(has(events_of(24), combat::Event::Type::Invincible));
    // A monster's attack's poise and stamina.
    const combat::monsters::Species *bat_spheres = combat::monsters::Find(enemies::SpeciesEntry("vanilla:cave_bat"));
    ASSERT_TRUE(bat_spheres != nullptr && bat_spheres->attacks && bat_spheres->attacks->size() == 2u);
    EXPECT_FLOAT_EQ((*bat_spheres->attacks)[1].poise, 8.0f);
    EXPECT_FLOAT_EQ((*bat_spheres->attacks)[1].stamina, 25.0f);
    // The weapons' scales and an item's stamina cost: a patch's, and a custom weapon's own over its base's.
    EXPECT_EQ(item::ScalesOf(ITEM_WEAPON_DAGGER), (item::WeaponScales{.poise = 1.5f, .stamina = 1.2f, .guard_cost = 0.8f}));
    ASSERT_NE(item::Find("blades:frost_dagger"), nullptr);
    EXPECT_EQ(item::ScalesOf(item::Find("blades:frost_dagger")->number), (item::WeaponScales{.poise = 1.5f, .stamina = 1.2f, .guard_cost = 0.5f}));
    EXPECT_FLOAT_EQ(item::QuickUseStaminaCost(ITEM_BREAD), 10.0f);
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
    // The combat rules: a finisher's poise doubled, an armoured hit taken without a reaction, a held guard's cost half again (on
    // what the hit and the weapon gave it), a perfect guard that costs none and deals poise back, a finisher that costs 40, and a slower refill while guarding.
    EXPECT_FLOAT_EQ(combat::RunEnemyPoise({.character = 0, .move = combat::hits::Move::Finisher, .damage = 12.0f}), 24.0f);
    EXPECT_FLOAT_EQ(combat::RunEnemyPoise({.character = 0, .move = combat::hits::Move::Combo, .damage = 6.0f}), 6.0f);
    const combat::PlayerHitAnswer armored = combat::RunPlayerHit({.slot = 0, .kind = 2, .incoming = 9, .armor = 40.0f, .damage = 9});
    EXPECT_FALSE(armored.react);
    EXPECT_FALSE(armored.refill);
    EXPECT_EQ(armored.immunity, 30);
    const combat::PlayerHitAnswer held =
        combat::RunPlayerHit({.slot = 0, .kind = 2, .guarded = true, .timing = combat::GuardTiming::Held, .stamina_cost = 20.0f});
    EXPECT_FLOAT_EQ(held.stamina_cost, 30.0f);
    EXPECT_FALSE(held.refill);
    const combat::PlayerHitAnswer perfect =
        combat::RunPlayerHit({.slot = 0, .kind = 2, .guarded = true, .timing = combat::GuardTiming::Perfect, .stamina_cost = 15.0f});
    EXPECT_FLOAT_EQ(perfect.stamina_cost, 0.0f);
    EXPECT_FLOAT_EQ(perfect.attacker_poise, 50.0f);
    EXPECT_FLOAT_EQ(combat::RunStaminaCost({.move = combat::hits::Move::Finisher, .cost = true, .amount = 25.0f}), 40.0f);
    EXPECT_FLOAT_EQ(combat::RunStaminaCost({.move = combat::hits::Move::Finisher, .cost = false, .amount = 20.0f}), 20.0f) << "what it needs, untouched";
    EXPECT_FLOAT_EQ(combat::RunStaminaRegen({.guarding = true, .gain = 1.0f}), 0.25f);
    EXPECT_FLOAT_EQ(combat::RunStaminaRegen({.gain = 1.0f}), 1.0f);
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

    // Tags of monster species, as `species` and as `monster`: one kind.
    for (const char *tag : {"chronicle:undead", "forms:undead"}) {
        const std::vector<std::string> *undead = tags::Members(tag, tags::Of::Monster);
        ASSERT_NE(undead, nullptr) << tag;
        EXPECT_EQ(*undead, std::vector<std::string>{"vanilla:skeleton_soldier"}) << tag;
    }
    // The shops: the game's stock, a patch adding to a keeper's and making a pack's own shop.
    const shop::Stock *stall = shop::Find("chronicle:stall");
    ASSERT_NE(stall, nullptr) << "a pack's shop, made by a patch";
    const std::vector<shop::Good> stall_goods = shop::OnSale(*stall);
    ASSERT_EQ(stall_goods.size(), 2u);
    EXPECT_EQ(stall_goods[0].item, ITEM_ANTIDOTE_DRINK);
    EXPECT_EQ(stall_goods[1].item, ITEM_HOLY_WATER);
    // The visuals: grass, wind and legs as the game's own documents give them.
    EXPECT_FLOAT_EQ(world::grass::TownHeight(1), 0.3f) << "Matataki's grass";
    EXPECT_FLOAT_EQ(world::wind::Town(2).strength, 1.3f) << "Queens' wind";
    const std::vector<game::foot_ik::LegNames> *dran_legs = world::legs::ForMonster(enemies::SpeciesEntry("vanilla:dran"));
    ASSERT_NE(dran_legs, nullptr);
    EXPECT_EQ(dran_legs->size(), 4u);
    // UI scenes and a theme from packs: the Improved Weapon UI's, the examples' board in its theme.
    EXPECT_NE(ui::node::FindScene("improved_weapon_ui:weapon_card"), nullptr);
    EXPECT_NE(ui::node::FindScene("example:board"), nullptr);
    // A pack's setting, written at its field before the reader sees the document (a number: the lamp's price, its default 60 over
    // the document's 40), a setting it holds, and the mod API its scripts' names are in.
    const item::Def *lamp = item::Find("forms:lamp");
    ASSERT_NE(lamp, nullptr);
    ASSERT_TRUE(shop::ItemPrices(lamp->number).has_value());
    EXPECT_EQ(shop::ItemPrices(lamp->number)->buy, 60);
    EXPECT_EQ(localize::LocalizeText("pack.forms.setting.lamp_price", ""), "Lamp Price") << "its text, from the pack's lang/";
    save::ApplyCharacterSettings("{}"); // a character in play, over whom holds are laid
    const nlohmann::json in_play = nlohmann::json::parse(ConfigCharacterValuesInPlay());
    EXPECT_EQ(in_play.value("packs.qol.party_pool", true), false) << "qol's switch, held off by forms over its default";
    EXPECT_EQ(ConfigHeldBy("packs.qol.party_pool"), "Mod API 1: pictures, models and more forms");
    save::ClearCharacterSettings();
    EXPECT_EQ(datapacks::CompatOf("forms"), "moonfactory") << "read (only scripts' names take it)";
    // Files at the game's paths: a texture's picture and its normal map, each with its KTX2 compressed for the GPU, found at a
    // copy's path in both forms.
    for (const char *path : {"textures/dun/mpd_pack/d02b01_img-742cadcf4bb73150_0.png", "textures/dun/mpd_pack/d02b01_img-742cadcf4bb73150_0.ktx2",
                             "textures/dun/mpd_pack/d02b01_img-742cadcf4bb73150_0_n.ktx2"}) {
        EXPECT_EQ(datapacks::Find(path).size(), 1u) << path;
    }
    // A vegetation rule's model, read as the crowns read it: a level "lod0" to draw.
    data::pack_models::Identity stub;
    stub.file = "props/stub/model.gltf";
    const std::shared_ptr<const data::pack_models::Model> stub_model = data::pack_models::Find(stub, {});
    ASSERT_NE(stub_model, nullptr);
    EXPECT_TRUE(std::ranges::any_of(stub_model->nodes, [](const auto &node) { return node.name == "lod0"; }));
    // Sound's tables at the game's paths: the effects' and the sequences' volumes.
    const std::optional<std::vector<sound::EffectVolume>> effects = sound::EffectVolumes("sound/tbl/setbl.txt");
    ASSERT_TRUE(effects.has_value());
    ASSERT_EQ(effects->size(), 2u);
    EXPECT_EQ((*effects)[0].volume, 100);
    const std::optional<std::vector<sound::SequenceVolume>> sequences = sound::SequenceVolumes("sound/tbl/sqtbl.txt");
    ASSERT_TRUE(sequences.has_value());
    ASSERT_EQ(sequences->size(), 2u);
    EXPECT_EQ((*sequences)[1].volume, 127);
}

} // namespace

} // namespace dc::test
