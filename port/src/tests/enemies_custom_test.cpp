// A pack's own monster species (enemies/custom.hpp, docs/ENEMIES.md "Custom species"): its entry past retail's, its base's row with its
// own stats, poise and name, on a floor's list, with its base's spheres, and met in the bestiary by its ID.
// nlohmann/json before the game headers, whose one-letter macros it cannot stand.
#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <filesystem>
#include <format>
#include <fstream>
#include <ranges>
#include <string>

#include "combat/monsters.hpp"
#include "combat/poise.hpp"
#include "enemies/custom.hpp"
#include "enemies/floors.hpp"
#include "enemies/species.hpp"
#include "enemies/stats.hpp"
#include "item/framework.hpp"
#include "item/host.hpp"
#include "itemdata.hpp"
#include "journal/bestiary.hpp"
#include "monster_combat.hpp"
#include "monstorunit.hpp"
#include "platform/datapacks.hpp"
#include "platform/mod_report.hpp"
#include "tests/platform_fixture.hpp"

namespace dc::test {

using namespace dc::platform;

namespace {

namespace fs = std::filesystem;

nlohmann::json Knight(const std::string &id = "souls:hollow_knight") {
    return {
        {"schema_version", 2                                                                                      },
        {"kind",           "enemy"                                                                                },
        {"id",             id                                                                                     },
        {"base",           "vanilla:skeleton_soldier"                                                             },
        {"stats",          {{"max_hp", 400}, {"steal_item", "vanilla:bread"}, {"poise", {{"meter", 40}, {"break", "stagger"}}}}},
        {"text",           {{"en_gb", {{"name", "Hollow Knight"}}}, {"fr_fr", {{"name", "Chevalier creux"}}}}    }
    };
}

class EnemyCustom : public ::testing::Test {
protected:
    fs::path directory = fs::canonical(fs::temp_directory_path()) / std::format("dc_enemy_custom_{}", ProcessId());
    fs::path data = directory / "data";

    void SetUp() override {
        fs::remove_all(directory);
        fs::create_directories(data);
    }

    void TearDown() override {
        datapacks::Clear();
        Load();
        journal::bestiary::LoadChunk(nullptr);
        journal::bestiary::LoadCustomChunk(nullptr);
        item::Clear();
        fs::remove_all(directory);
    }

    void Pack(const std::string &pack, const std::string &path, const nlohmann::json &document) const {
        const fs::path file = directory / "datapacks" / pack / "gameplay" / path;
        fs::create_directories(file.parent_path());
        std::ofstream(file) << document.dump();
    }

    // The documents in the game's order (app/gameloop.cpp).
    static void Load() {
        item::Load();
        enemies::LoadCustomSpecies();
        enemies::LoadFloors();
        enemies::LoadSpeciesStats();
    }

    void Order(const std::string &packs) const {
        fs::create_directories(directory / "datapacks");
        std::ofstream(directory / "datapacks/datapacks.json") << R"({"schema_version":1,"load_order":[)" + packs + "]}";
        mod_report::Clear();
        datapacks::Load(data, {});
        Load();
    }
};

} // namespace

TEST_F(EnemyCustom, ACustomSpeciesIsItsBasesRowWithItsOwnStatsPoiseAndName) {
    Order("");
    EXPECT_EQ(enemies::SpeciesCount(), enemies::kVanillaSpecies);
    EXPECT_EQ(enemies::SpeciesEntry("souls:hollow_knight"), -1);
    Pack("souls", "enemies/custom/souls.hollow_knight.json", Knight());
    Order(R"("souls")");
    ASSERT_EQ(enemies::SpeciesCount(), enemies::kVanillaSpecies + 1);
    const int entry = enemies::SpeciesEntry("souls:hollow_knight");
    ASSERT_EQ(entry, enemies::kVanillaSpecies) << "the first past retail's";
    EXPECT_EQ(enemies::SpeciesId(entry), "souls:hollow_knight");
    const int skeleton = enemies::SpeciesEntry("vanilla:skeleton_soldier");
    EXPECT_EQ(enemies::SpeciesBase(entry), skeleton);
    EXPECT_EQ(enemies::SpeciesBase(skeleton), skeleton);
    const game::MONSTOR_MODEL *row = enemies::SpeciesRow(entry);
    ASSERT_NE(row, nullptr);
    const game::MONSTOR_MODEL &base = game::MonstorTable[skeleton];
    EXPECT_EQ(row->max_hp, 400);
    EXPECT_EQ(row->steal_item, game::ITEM_BREAD);
    EXPECT_EQ(row->defense, base.defense) << "a stat it leaves out is its base's";
    EXPECT_STREQ(row->model_name[0], base.model_name[0]) << "its base's model";
    EXPECT_STREQ(row->script_name, base.script_name) << "and script";
    EXPECT_EQ(row->kind, base.kind);
    EXPECT_TRUE(enemies::IsCustomName(row->name_no));
    EXPECT_FALSE(enemies::IsCustomName(base.name_no));
    ASSERT_NE(combat::SpeciesPoise(entry), nullptr);
    EXPECT_FLOAT_EQ(combat::SpeciesPoise(entry)->meter, 40.0f);
    EXPECT_EQ(combat::SpeciesPoise(entry)->on_break, combat::Break::Stagger);
    EXPECT_EQ(combat::SpeciesPoise(skeleton), nullptr) << "its base keeps its own";
    EXPECT_EQ(enemies::CustomSpeciesName(entry, "fr_fr"), "Chevalier creux");
    EXPECT_EQ(enemies::CustomSpeciesName(entry, "de_de"), "Hollow Knight") << "en_gb where a language gives none";
    EXPECT_NE(enemies::CustomSpeciesMessage(3000 + row->name_no), nullptr) << "the lock-on window's message";
    EXPECT_EQ(enemies::CustomSpeciesMessage(3000 + base.name_no), nullptr) << "retail's own stay the disc's";
    EXPECT_EQ(enemies::CustomSpeciesMessage(3000 + row->name_no + 1), nullptr);
    EXPECT_TRUE(mod_report::Entries().empty()) << mod_report::Entries().front().message;

    // A character the game's font lacks is said, the species kept.
    Pack("souls", "enemies/custom/souls.hollow_knight.json", [] {
        nlohmann::json knight = Knight();
        knight["text"]["en_gb"]["name"] = "Hollow_Knight";
        return knight;
    }());
    Order(R"("souls")");
    EXPECT_GE(enemies::SpeciesEntry("souls:hollow_knight"), 0);
    EXPECT_TRUE(std::ranges::any_of(mod_report::Entries(), [](const mod_report::Entry &entry) { return entry.message.contains("can't draw"); }));
}

TEST_F(EnemyCustom, ItsStatsFollowItsBasesPatchesAndAPoiseItLeavesOutIsItsBases) {
    Pack("souls", "enemies/custom/souls.hollow_knight.json", [] {
        nlohmann::json knight = Knight();
        knight["stats"].erase("poise");
        return knight;
    }());
    Pack("souls", "enemies/species.patch.json",
         {{"schema_version", 2}, {"kind", "enemy_species_patch"}, {"species", {{"vanilla:skeleton_soldier", {{"defense", 77}, {"poise", {{"meter", 25}}}}}}}});
    Order(R"("souls")");
    const int entry = enemies::SpeciesEntry("souls:hollow_knight");
    ASSERT_GE(entry, 0);
    EXPECT_EQ(enemies::SpeciesRow(entry)->defense, 77) << "its base's as patched";
    EXPECT_EQ(enemies::SpeciesRow(entry)->max_hp, 400) << "with its own over it";
    ASSERT_NE(combat::SpeciesPoise(entry), nullptr);
    EXPECT_FLOAT_EQ(combat::SpeciesPoise(entry)->meter, 25.0f);
}

TEST_F(EnemyCustom, ItsOwnPoiseReplacesItsBasesWhole) {
    Pack("souls", "enemies/custom/souls.hollow_knight.json", Knight());
    Pack("souls", "enemies/species.patch.json",
         {{"schema_version", 2}, {"kind", "enemy_species_patch"}, {"species", {{"vanilla:skeleton_soldier", {{"poise", {{"meter", 25}, {"immunity", 120}}}}}}}});
    Order(R"("souls")");
    const int entry = enemies::SpeciesEntry("souls:hollow_knight");
    ASSERT_NE(combat::SpeciesPoise(entry), nullptr);
    EXPECT_FLOAT_EQ(combat::SpeciesPoise(entry)->meter, 40.0f);
    EXPECT_NE(combat::SpeciesPoise(entry)->immunity, 120) << "nothing of its base's poise";
    // Named as itself before the stats are read, as after.
    enemies::LoadCustomSpecies();
    EXPECT_TRUE(enemies::IsCustomName(enemies::SpeciesRow(enemies::SpeciesEntry("souls:hollow_knight"))->name_no));
}

TEST_F(EnemyCustom, ADocumentThatCannotStandIsLeftOutAndTold) {
    const auto with = [](const char *key, nlohmann::json value) {
        nlohmann::json knight = Knight("bad:knight");
        knight[key] = std::move(value);
        return knight;
    };
    Pack("bad", "enemies/custom/bad.knight.json", with("base", "vanilla:dark_genie"));
    Order(R"("bad")");
    EXPECT_EQ(enemies::SpeciesEntry("bad:knight"), -1) << "a boss stands in for none";
    Pack("bad", "enemies/custom/bad.knight.json", with("stats", {{"max_hp", 0}}));
    Order(R"("bad")");
    EXPECT_EQ(enemies::SpeciesEntry("bad:knight"), -1) << "a stat out of range";
    Pack("bad", "enemies/custom/bad.knight.json", with("stats", {{"family", "mimic"}}));
    Order(R"("bad")");
    EXPECT_EQ(enemies::SpeciesEntry("bad:knight"), -1) << "only the mimics are of the mimic family";
    Pack("bad", "enemies/custom/bad.knight.json", with("base", "souls:hollow_knight"));
    Order(R"("bad")");
    EXPECT_EQ(enemies::SpeciesEntry("bad:knight"), -1) << "a base is a retail species";
    Pack("bad", "enemies/custom/bad.knight.json", with("text", {{"fr_fr", {{"name", "Chevalier des tombes"}}}}));
    Order(R"("bad")");
    EXPECT_EQ(enemies::SpeciesEntry("bad:knight"), -1) << "a name of 20 characters the lock-on window wouldn't show";
    Pack("bad", "enemies/custom/bad.knight.json", with("stats", {{"poise", {{"flinch", "never"}}}}));
    Order(R"("bad")");
    EXPECT_EQ(enemies::SpeciesEntry("bad:knight"), -1) << "a poise without its meter";
    Pack("bad", "enemies/custom/bad.knight.json", with("model", "models/none.glb"));
    Order(R"("bad")");
    EXPECT_EQ(enemies::SpeciesEntry("bad:knight"), -1) << "a model no pack holds";
    fs::remove(directory / "datapacks/bad/gameplay/enemies/custom/bad.knight.json");
    Pack("bad", "enemies/custom/bad.other.json", Knight("bad:knight"));
    Order(R"("bad")");
    EXPECT_EQ(enemies::SpeciesEntry("bad:knight"), -1) << "a file not named for its ID";
    EXPECT_FALSE(mod_report::Entries().empty());
}

TEST_F(EnemyCustom, AFloorListsItAndItHasItsBasesSpheres) {
    Pack("souls", "enemies/custom/souls.hollow_knight.json", Knight());
    Pack("souls", "enemies/floors.patch.json",
         {{"schema_version", 2}, {"kind", "enemy_floors_patch"}, {"dungeons", {{{"dungeon", "vanilla:divine_beast_cave"}, {"floors", {{"1", {{"add", {"souls:hollow_knight"}}}}}}}}}});
    Order(R"("souls")");
    const int  entry = enemies::SpeciesEntry("souls:hollow_knight");
    const auto species = enemies::FloorSpecies(0, 0, false);
    EXPECT_TRUE(std::ranges::contains(species, entry)) << "a floor's list names it by its ID";

    // The base's spheres, which a document naming the custom species replaces for it alone.
    ASSERT_TRUE(combat::monsters::LoadMonstersText(R"({"schema_version": 2, "kind": "combat_monsters", "monsters": {
        "vanilla:skeleton_soldier": {"guard": [{"action": 20, "from": 0, "to": 12}]}}})"));
    ASSERT_NE(combat::monsters::Find(entry), nullptr);
    EXPECT_EQ(combat::monsters::Find(entry), combat::monsters::Find(enemies::SpeciesEntry("vanilla:skeleton_soldier")));
    ASSERT_TRUE(combat::monsters::LoadMonstersText(R"({"schema_version": 2, "kind": "combat_monsters", "monsters": {
        "vanilla:skeleton_soldier": {"guard": [{"action": 20, "from": 0, "to": 12}]},
        "souls:hollow_knight": {"guard": [{"action": 21, "from": 0, "to": 6}]}}})"));
    ASSERT_NE(combat::monsters::Find(entry), nullptr);
    EXPECT_NE(combat::monsters::Find(entry), combat::monsters::Find(enemies::SpeciesEntry("vanilla:skeleton_soldier")));
    combat::monsters::LoadMonstersText(R"({"schema_version": 2, "kind": "combat_monsters", "monsters": {}})");
}

TEST_F(EnemyCustom, TheBestiaryKeepsItByItsIDAcrossPacks) {
    Pack("souls", "enemies/custom/souls.hollow_knight.json", Knight());
    Order(R"("souls")");
    const int entry = enemies::SpeciesEntry("souls:hollow_knight");
    journal::bestiary::LoadChunk(nullptr);
    journal::bestiary::LoadCustomChunk(nullptr);
    journal::bestiary::NoteFloorKind(2, entry);
    journal::bestiary::NoteDefeated(2);
    journal::bestiary::NoteDefeated(2);
    EXPECT_TRUE(journal::bestiary::Of(entry).seen);
    EXPECT_EQ(journal::bestiary::Of(entry).defeated, 2);
    EXPECT_FALSE(journal::bestiary::SaveChunk()) << "no retail species met";
    const std::optional<save::ExtensionChunk> chunk = journal::bestiary::CustomSaveChunk();
    ASSERT_TRUE(chunk);

    // Its pack off, the record waits under its ID; a second custom species before it in ID order moves its entry, and the record
    // follows the ID.
    Order("");
    journal::bestiary::LoadCustomChunk(&*chunk);
    EXPECT_EQ(journal::bestiary::CustomSaveChunk()->payload, chunk->payload) << "kept for its pack's return";
    Pack("souls", "enemies/custom/souls.abyss_walker.json", [] {
        nlohmann::json walker = Knight("souls:abyss_walker");
        walker["text"] = {{"en_gb", {{"name", "Abyss Walker"}}}};
        return walker;
    }());
    Order(R"("souls")");
    journal::bestiary::LoadCustomChunk(&*chunk);
    const int moved = enemies::SpeciesEntry("souls:hollow_knight");
    EXPECT_EQ(moved, enemies::kVanillaSpecies + 1);
    EXPECT_EQ(journal::bestiary::Of(moved).defeated, 2);
    EXPECT_FALSE(journal::bestiary::Of(enemies::SpeciesEntry("souls:abyss_walker")).seen);

    save::ExtensionChunk cut = *chunk;
    cut.payload.pop_back();
    journal::bestiary::LoadCustomChunk(&cut);
    EXPECT_FALSE(journal::bestiary::Of(moved).seen) << "a chunk cut short is read as none met";
}

TEST_F(EnemyCustom, AnEliteLoadsWithItsSpeciesAndStandsInForSomeOfItsSpawns) {
    const auto elite = [](const std::string &id, const char *of, int chance) {
        nlohmann::json captain = Knight(id);
        captain["elite_of"] = of;
        captain["chance"] = chance;
        return captain;
    };
    Pack("souls", "enemies/custom/souls.captain.json", elite("souls:captain", "vanilla:skeleton_soldier", 25));
    Pack("souls", "enemies/custom/souls.general.json", elite("souls:general", "vanilla:skeleton_soldier", 5));
    Pack("souls", "enemies/custom/souls.lost.json", elite("souls:lost", "other:nobody", 50));
    Pack("souls", "enemies/custom/souls.usurper.json", elite("souls:usurper", "vanilla:dark_genie", 50));
    Pack("souls", "enemies/floors.patch.json",
         {{"schema_version", 2}, {"kind", "enemy_floors_patch"}, {"dungeons", {{{"dungeon", "vanilla:divine_beast_cave"}, {"floors", {{"1", {"vanilla:skeleton_soldier", "vanilla:cave_bat"}}}}}}}});
    Order(R"("souls")");
    const int skeleton = enemies::SpeciesEntry("vanilla:skeleton_soldier");
    const int captain = enemies::SpeciesEntry("souls:captain");
    const int general = enemies::SpeciesEntry("souls:general");
    const std::vector<enemies::Elite> elites = enemies::ElitesOf(skeleton);
    ASSERT_EQ(elites.size(), 2u) << "in ID order";
    EXPECT_EQ(elites[0].entry, captain);
    EXPECT_EQ(elites[0].chance, 25);
    EXPECT_EQ(elites[1].entry, general);
    EXPECT_TRUE(enemies::ElitesOf(enemies::SpeciesEntry("vanilla:cave_bat")).empty());
    EXPECT_GE(enemies::SpeciesEntry("souls:lost"), 0) << "an elite of nothing loaded is an ordinary species";
    EXPECT_TRUE(std::ranges::any_of(mod_report::Entries(), [](const mod_report::Entry &entry) { return entry.message.contains("other:nobody"); }));
    EXPECT_TRUE(enemies::ElitesOf(enemies::SpeciesEntry("vanilla:dark_genie")).empty()) << "a boss's floor script places it: no elite";
    EXPECT_GE(enemies::SpeciesEntry("souls:usurper"), 0) << "an ordinary species";
    const std::vector<int> kinds = enemies::FloorKinds(0, 0, false);
    EXPECT_EQ(kinds, (std::vector<int>{skeleton, enemies::SpeciesEntry("vanilla:cave_bat"), captain, general})) << "the list, then its elites";
    EXPECT_EQ(enemies::FloorSpecies(0, 0, false).size(), 2u) << "the list itself unchanged";

    // As the floor loaded them: spawns drawn among the list's two kinds, a skeleton's an elite by chance, a cave bat's never.
    for (int slot = 0; slot < 4; slot++) {
        game::MonsterCombatNoteKind(slot, kinds[static_cast<std::size_t>(slot)]);
    }
    game::MonsterCombatSetDrawnKinds(2);
    EXPECT_EQ(game::MonsterCombatDrawnKinds(4), 2);
    std::srand(7);
    int counts[4] = {};
    for (int i = 0; i < 4000; i++) {
        counts[game::MonsterCombatEliteKind(0, 4)]++;
    }
    EXPECT_NEAR(counts[2], 1000, 150) << "the captain a quarter of the time";
    EXPECT_NEAR(counts[3], 200, 80) << "the general a twentieth";
    EXPECT_EQ(counts[0] + counts[2] + counts[3], 4000);
    // No elite loaded for the kind: itself, and no number drawn, so the game's draws go on as retail's.
    std::srand(7);
    const int first = std::rand();
    std::srand(7);
    EXPECT_EQ(game::MonsterCombatEliteKind(1, 4), 1) << "a cave bat has no elite";
    EXPECT_EQ(game::MonsterCombatEliteKind(0, 2), 0) << "an elite the floor didn't load stands in for nothing";
    EXPECT_EQ(std::rand(), first) << "neither drew a number";
    game::MonsterCombatSetDrawnKinds(-1);
    EXPECT_EQ(game::MonsterCombatDrawnKinds(4), 4);
    for (int slot = 0; slot < 4; slot++) {
        game::MonsterCombatNoteKind(slot, -1);
    }
}

TEST(EnemyCustomIds, ARuleMayNameAnotherPacksSpecies) {
    EXPECT_TRUE(enemies::CouldBeCustomSpecies("souls:hollow_knight"));
    EXPECT_FALSE(enemies::CouldBeCustomSpecies("vanilla:hollow_knight"));
    EXPECT_FALSE(enemies::CouldBeCustomSpecies("Hollow Knight"));
}

} // namespace dc::test
