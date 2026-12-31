// nlohmann/json before the game headers, whose one-letter macros it cannot stand.
#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <string>

#include "combat/poise.hpp"
#include "enemies/species.hpp"
#include "enemies/stats.hpp"
#include "item/framework.hpp"
#include "item/host.hpp"
#include "itemdata.hpp"
#include "monstorunit.hpp"
#include "platform/datapacks.hpp"
#include "platform/mod_report.hpp"
#include "platform/native_config.hpp"
#include "tests/platform_fixture.hpp"

namespace dc::test {

using namespace dc::platform;

namespace {

namespace fs = std::filesystem;

constexpr int kSpecies = 167;

nlohmann::json Patch(const nlohmann::json &species) {
    return {
        {"schema_version", platform::native_config::kBaseVersion},
        {"kind",           "enemy_species_patch"                },
        {"species",        species                              }
    };
}

class EnemyStats : public ::testing::Test {
protected:
    fs::path                                 directory = fs::canonical(fs::temp_directory_path()) / std::format("dc_enemy_stats_{}", ProcessId());
    fs::path                                 data = directory / "data";
    std::array<game::MONSTOR_MODEL, kSpecies> compiled{};

    void SetUp() override {
        fs::remove_all(directory);
        fs::create_directories(data);
        Order("");
        std::copy(std::begin(game::MonstorTable), std::end(game::MonstorTable), compiled.begin());
    }

    void TearDown() override {
        datapacks::Clear();
        item::Load();
        enemies::LoadSpeciesStats();
        item::Clear();
        fs::remove_all(directory);
    }

    void Pack(const std::string &pack, const std::string &path, const nlohmann::json &document) const {
        const fs::path file = directory / "datapacks" / pack / "gameplay" / path;
        fs::create_directories(file.parent_path());
        std::ofstream(file) << document.dump();
    }

    void Order(const std::string &packs) const {
        fs::create_directories(directory / "datapacks");
        std::ofstream(directory / "datapacks/datapacks.json") << R"({"schema_version":1,"load_order":[)" + packs + "]}";
        mod_report::Clear();
        datapacks::Load(data, {});
        item::Load();
        enemies::LoadSpeciesStats();
    }

    static bool Same(const game::MONSTOR_MODEL &a, const game::MONSTOR_MODEL &b) { return std::memcmp(&a, &b, sizeof(a)) == 0; }
};

TEST_F(EnemyStats, TheExportReadBackIsTheTableAsCompiled) {
    ASSERT_TRUE(enemies::ExportSpeciesStats(directory / "export"));
    nlohmann::json document;
    std::ifstream(directory / "export/gameplay/enemies/species.json") >> document;
    ASSERT_EQ(document["species"].size(), static_cast<std::size_t>(kSpecies));
    // Every item the table names is written by its ID: none lost to null.
    for (int entry = 0; entry < kSpecies; entry++) {
        const nlohmann::json &row = document["species"][std::string(enemies::SpeciesId(entry))];
        EXPECT_EQ(row["steal_item"].is_null(), compiled[entry].steal_item < 0) << enemies::SpeciesId(entry) << " " << compiled[entry].steal_item;
        EXPECT_EQ(row["rare_item"].is_null(), compiled[entry].rare_item < 0) << enemies::SpeciesId(entry) << " " << compiled[entry].rare_item;
    }
    // A pack's whole document of them changes nothing, byte for byte.
    Pack("whole", "enemies/species.json", document);
    Order(R"("whole")");
    EXPECT_TRUE(mod_report::Entries().empty());
    for (int entry = 0; entry < kSpecies; entry++) {
        EXPECT_TRUE(Same(game::MonstorTable[entry], compiled[entry])) << enemies::SpeciesId(entry);
    }
}

TEST_F(EnemyStats, TheTrackedDocumentIsTheExport) {
    ASSERT_TRUE(enemies::ExportSpeciesStats(directory / "exported"));
    const fs::path tracked = fs::path(__FILE__).parent_path().parent_path().parent_path() / "gameplay/enemies/species.json";
    EXPECT_EQ(nlohmann::json::parse(std::ifstream(tracked)), nlohmann::json::parse(std::ifstream(directory / "exported/gameplay/enemies/species.json")));
}

TEST_F(EnemyStats, APatchChangesOnlyWhatItNames) {
    const int bat = enemies::SpeciesEntry("vanilla:cave_bat");
    ASSERT_GE(bat, 0);
    Pack("tough", "enemies/species.patch.json",
         Patch({{"vanilla:cave_bat", {{"max_hp", 999}, {"steal_item", "vanilla:bread"}, {"element_damage", {{"fire", 50}}}, {"family", "beast"}}}}));
    Order(R"("tough")");
    const game::MONSTOR_MODEL &now = game::MonstorTable[bat];
    EXPECT_EQ(now.max_hp, 999);
    EXPECT_EQ(now.steal_item, game::ITEM_BREAD);
    EXPECT_EQ(now.attachment_weight[0], 50);
    EXPECT_EQ(compiled[bat].attachment_kind, 6) << "a sky species, so the patch's beast is a change";
    EXPECT_EQ(now.attachment_kind, 5);
    // The other elements, the rest of its stats, its model and script, and every other species: as compiled.
    for (int i = 1; i < 5; i++) {
        EXPECT_EQ(now.attachment_weight[i], compiled[bat].attachment_weight[i]);
    }
    EXPECT_EQ(now.defense, compiled[bat].defense);
    EXPECT_EQ(std::string(now.script_name), std::string(compiled[bat].script_name));
    for (int entry = 0; entry < kSpecies; entry++) {
        if (entry != bat) {
            EXPECT_TRUE(Same(game::MonstorTable[entry], compiled[entry])) << enemies::SpeciesId(entry);
        }
    }
}

TEST_F(EnemyStats, APatchNamingAnUnknownItemOrSpeciesIsRefusedWhole) {
    const int bat = enemies::SpeciesEntry("vanilla:cave_bat");
    Pack("bad", "enemies/species.patch.json", Patch({{"vanilla:cave_bat", {{"max_hp", 999}, {"rare_item", "vanilla:no_such_item"}}}}));
    Order(R"("bad")");
    EXPECT_TRUE(Same(game::MonstorTable[bat], compiled[bat]));
    EXPECT_FALSE(mod_report::Entries().empty());

    Pack("bad", "enemies/species.patch.json", Patch({{"vanilla:cave_bat", {{"max_hp", 999}}}, {"vanilla:cave_bats", {{"max_hp", 5}}}}));
    Order(R"("bad")");
    EXPECT_TRUE(Same(game::MonstorTable[bat], compiled[bat]));

    Pack("bad", "enemies/species.patch.json", Patch({{"vanilla:cave_bat", {{"money_chance", 101}}}}));
    Order(R"("bad")");
    EXPECT_TRUE(Same(game::MonstorTable[bat], compiled[bat]));

    // A stolen item can't be the empty item, which only a rare drop takes; nor a value past the range, however large.
    Pack("bad", "enemies/species.patch.json", Patch({{"vanilla:cave_bat", {{"max_hp", 999}, {"steal_item", 0}}}}));
    Order(R"("bad")");
    EXPECT_TRUE(Same(game::MonstorTable[bat], compiled[bat]));
    Pack("bad", "enemies/species.patch.json", Patch({{"vanilla:cave_bat", {{"element_damage", {{"fire", 18446744073709551000ull}}}}}}));
    Order(R"("bad")");
    EXPECT_TRUE(Same(game::MonstorTable[bat], compiled[bat]));
}

TEST_F(EnemyStats, OnlyTheMimicsAreOfTheMimicFamily) {
    const int dasher = enemies::SpeciesEntry("vanilla:dasher");
    const int mimic = enemies::SpeciesEntry("vanilla:mimic_divine_beast_cave");
    ASSERT_GE(mimic, 0);
    ASSERT_EQ(compiled[mimic].attachment_kind, 8);
    // Into it, which would hide a dasher in no chest at all, or out of it, which would leave a mimic out of its chest: refused whole.
    Pack("bad", "enemies/species.patch.json", Patch({{"vanilla:dasher", {{"max_hp", 999}, {"family", "mimic"}}}}));
    Order(R"("bad")");
    EXPECT_TRUE(Same(game::MonstorTable[dasher], compiled[dasher]));
    Pack("bad", "enemies/species.patch.json", Patch({{"vanilla:mimic_divine_beast_cave", {{"family", "beast"}}}}));
    Order(R"("bad")");
    EXPECT_TRUE(Same(game::MonstorTable[mimic], compiled[mimic]));
    // A mimic naming its own family is fine.
    Pack("bad", "enemies/species.patch.json", Patch({{"vanilla:mimic_divine_beast_cave", {{"family", "mimic"}, {"exp", 77}}}}));
    Order(R"("bad")");
    EXPECT_EQ(game::MonstorTable[mimic].exp, 77);
}

TEST_F(EnemyStats, AWholeDocumentMissingASpeciesIsRefused) {
    ASSERT_TRUE(enemies::ExportSpeciesStats(directory / "export"));
    nlohmann::json document;
    std::ifstream(directory / "export/gameplay/enemies/species.json") >> document;
    document["species"]["vanilla:cave_bat"]["max_hp"] = 5;
    document["species"].erase("vanilla:dasher");
    Pack("short", "enemies/species.json", document);
    Order(R"("short")");
    const int bat = enemies::SpeciesEntry("vanilla:cave_bat");
    EXPECT_TRUE(Same(game::MonstorTable[bat], compiled[bat])) << "the table as compiled, not half the document";
    EXPECT_FALSE(mod_report::Entries().empty());
}

TEST_F(EnemyStats, TwoPacksSettingOneStatAreAConflictTheLaterWinning) {
    const int bat = enemies::SpeciesEntry("vanilla:cave_bat");
    Pack("first", "enemies/species.patch.json", Patch({{"vanilla:cave_bat", {{"max_hp", 100}, {"exp", 9}}}}));
    Pack("second", "enemies/species.patch.json", Patch({{"vanilla:cave_bat", {{"max_hp", 200}}}}));
    // The later in the load order wins: second's patch is applied last.
    Order(R"("first", "second")");
    EXPECT_EQ(game::MonstorTable[bat].max_hp, 200);
    EXPECT_EQ(game::MonstorTable[bat].exp, 9);
    const auto &entries = mod_report::Entries();
    EXPECT_TRUE(std::ranges::any_of(entries, [](const mod_report::Entry &entry) { return entry.part == "vanilla:cave_bat max_hp"; }));
}

TEST_F(EnemyStats, PacksSettingDifferentElementsOfOneSpeciesKeepBothWithoutAConflict) {
    const int bat = enemies::SpeciesEntry("vanilla:cave_bat");
    Pack("first", "enemies/species.patch.json", Patch({{"vanilla:cave_bat", {{"element_damage", {{"fire", 50}}}}}}));
    Pack("second", "enemies/species.patch.json", Patch({{"vanilla:cave_bat", {{"element_damage", {{"wind", 40}}}}}}));
    Order(R"("first", "second")");
    EXPECT_EQ(game::MonstorTable[bat].attachment_weight[0], 50);
    EXPECT_EQ(game::MonstorTable[bat].attachment_weight[3], 40);
    EXPECT_TRUE(mod_report::Entries().empty());

    // The same element is one.
    Pack("second", "enemies/species.patch.json", Patch({{"vanilla:cave_bat", {{"element_damage", {{"fire", 60}}}}}}));
    Order(R"("first", "second")");
    EXPECT_EQ(game::MonstorTable[bat].attachment_weight[0], 60);
    EXPECT_TRUE(std::ranges::any_of(mod_report::Entries(), [](const mod_report::Entry &entry) { return entry.part == "vanilla:cave_bat element_damage fire"; }));
}

TEST_F(EnemyStats, ARefusedPatchSetsNothingALaterPackConflictsWith) {
    const int bat = enemies::SpeciesEntry("vanilla:cave_bat");
    Pack("broken", "enemies/species.patch.json", Patch({{"vanilla:cave_bat", {{"max_hp", 100}, {"exp", -1}}}}));
    Pack("good", "enemies/species.patch.json", Patch({{"vanilla:cave_bat", {{"max_hp", 200}}}}));
    Order(R"("broken", "good")");
    EXPECT_EQ(game::MonstorTable[bat].max_hp, 200);
    EXPECT_FALSE(std::ranges::any_of(mod_report::Entries(), [](const mod_report::Entry &entry) { return entry.kind == mod_report::Kind::Conflict; }));
}

// A species' poise (combat/poise.hpp): none as compiled; a patch gives it, field by field over what earlier packs gave, null takes it away.
TEST_F(EnemyStats, APatchGivesASpeciesPoise) {
    const int bat = enemies::SpeciesEntry("vanilla:cave_bat");
    EXPECT_EQ(combat::SpeciesPoise(bat), nullptr) << "none as compiled";
    Pack("first", "enemies/species.patch.json",
         Patch({{"vanilla:cave_bat", {{"poise", {{"meter", 30}, {"flinch", "heavy"}, {"down", {{"ground", 4}, {"still", 20}, {"upright", 9}}}}}}}}));
    Pack("second", "enemies/species.patch.json", Patch({{"vanilla:cave_bat", {{"poise", {{"break", "stagger"}, {"immunity", 12}}}}}}));
    Order(R"("first", "second")");
    const combat::PoiseSettings *poise = combat::SpeciesPoise(bat);
    ASSERT_NE(poise, nullptr);
    EXPECT_FLOAT_EQ(poise->meter, 30.0f);
    EXPECT_EQ(poise->flinch, combat::Flinch::Heavy);
    EXPECT_EQ(poise->on_break, combat::Break::Stagger) << "the later pack's field, the earlier's kept";
    EXPECT_EQ(poise->immunity, 12);
    ASSERT_TRUE(poise->down);
    EXPECT_EQ(poise->down->still, 20);
    EXPECT_TRUE(mod_report::Entries().empty()) << "different fields: no conflict";
    EXPECT_TRUE(Same(game::MonstorTable[bat], compiled[bat])) << "its stats untouched";

    Pack("second", "enemies/species.patch.json", Patch({{"vanilla:cave_bat", {{"poise", nullptr}}}}));
    Order(R"("first", "second")");
    EXPECT_EQ(combat::SpeciesPoise(bat), nullptr) << "null takes it away";
}

TEST_F(EnemyStats, APoiseThatCantBeUsedIsRefusedWhole) {
    const int bat = enemies::SpeciesEntry("vanilla:cave_bat");
    const auto refused = [&](const nlohmann::json &poise) {
        Pack("bad", "enemies/species.patch.json", Patch({{"vanilla:cave_bat", {{"max_hp", 999}, {"poise", poise}}}}));
        Order(R"("bad")");
        return combat::SpeciesPoise(bat) == nullptr && Same(game::MonstorTable[bat], compiled[bat]);
    };
    EXPECT_TRUE(refused({{"flinch", "heavy"}})) << "no meter";
    EXPECT_TRUE(refused({{"meter", 0}}));
    EXPECT_TRUE(refused({{"meter", 30}, {"flinch", "sometimes"}}));
    EXPECT_TRUE(refused({{"meter", 30}, {"down", {{"ground", 4}}}})) << "a down lacking its frames";
    EXPECT_TRUE(refused(nlohmann::json::object()));
    EXPECT_FALSE(refused({{"meter", 30}}));
}

} // namespace

} // namespace dc::test
