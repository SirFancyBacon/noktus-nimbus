// nlohmann/json before the game headers, whose one-letter macros it cannot stand.
#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <filesystem>
#include <format>
#include <fstream>
#include <set>
#include <string>
#include <vector>

#include "enemies/floors.hpp"
#include "enemies/species.hpp"
#include "monstorunit.hpp"
#include "platform/datapacks.hpp"
#include "platform/mod_report.hpp"
#include "platform/native_config.hpp"
#include "tests/platform_fixture.hpp"

namespace dc::test {

using namespace dc::platform;

namespace {

namespace fs = std::filesystem;

std::vector<int> Retail(int dungeon, int floor, bool back) {
    const game::BT_ENEMY_FLOOR &lists = (back ? game::BtUraEnemyLayoutList : game::BtEnemyLayoutList)[dungeon][floor];
    std::vector<int>            out;
    for (const game::BT_ENEMY_LAYOUT &entry : lists.monster) {
        if (entry.monster_no == -1) {
            break;
        }
        out.push_back(entry.monster_no);
    }
    return out;
}

std::vector<int> Loaded(int dungeon, int floor, bool back) {
    const std::span<const int> species = enemies::FloorSpecies(dungeon, floor, back);
    return {species.begin(), species.end()};
}

nlohmann::json Patch(const nlohmann::json &rows) {
    return {
        {"schema_version", platform::native_config::kBaseVersion},
        {"kind",           "enemy_floors_patch"                 },
        {"dungeons",       rows                                 }
    };
}

class EnemyFloors : public ::testing::Test {
protected:
    fs::path directory = fs::canonical(fs::temp_directory_path()) / std::format("dc_enemy_floors_{}", ProcessId());
    fs::path data = directory / "data";

    void SetUp() override {
        fs::remove_all(directory);
        fs::create_directories(data);
    }

    void TearDown() override {
        datapacks::Clear();
        enemies::LoadFloors();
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
        datapacks::Load(data, {});
        enemies::LoadFloors();
    }
};

TEST(EnemySpecies, EveryEntryHasItsOwnIdAndTheIdNamesItBack) {
    std::set<std::string> seen;
    for (int entry = 0; std::cmp_less(entry, std::size(game::MonstorTable)); entry++) {
        const std::string id = enemies::SpeciesId(entry);
        EXPECT_TRUE(id.starts_with("vanilla:")) << entry;
        EXPECT_TRUE(seen.insert(id).second) << id << " twice";
        EXPECT_EQ(enemies::SpeciesEntry(id), entry) << id;
    }
    EXPECT_EQ(enemies::SpeciesId(52), "vanilla:cave_bat");
    EXPECT_EQ(enemies::SpeciesId(134), "vanilla:cave_bat_enhanced");
    EXPECT_EQ(enemies::SpeciesId(-1), "");
    EXPECT_EQ(enemies::SpeciesId(167), "");
    EXPECT_EQ(enemies::SpeciesEntry("cave_bat"), -1);
    EXPECT_EQ(enemies::SpeciesEntry("vanilla:nobody"), -1);
}

TEST_F(EnemyFloors, TheCompiledListsAreRetails) {
    Order("");
    for (int dungeon = 0; dungeon < 7; dungeon++) {
        ASSERT_GT(enemies::FloorCount(dungeon), 0);
        for (int floor = 0; floor < enemies::FloorCount(dungeon); floor++) {
            EXPECT_EQ(Loaded(dungeon, floor, false), Retail(dungeon, floor, false)) << dungeon << " floor " << floor;
            EXPECT_EQ(Loaded(dungeon, floor, true), Retail(dungeon, floor, true)) << dungeon << " back floor " << floor;
        }
    }
    EXPECT_EQ(Loaded(0, 14, false), std::vector<int>{78}) << "Dran on the cave's last floor";
    EXPECT_TRUE(Loaded(0, 7, false).empty()) << "a story floor lays out none";
    EXPECT_TRUE(Loaded(0, 99, false).empty());
    EXPECT_TRUE(Loaded(7, 0, false).empty());
}

TEST_F(EnemyFloors, TheExportLoadsBackAsCompiled) {
    ASSERT_TRUE(enemies::ExportFloors(directory / "datapacks/exported"));
    Order(R"("exported")");
    for (int dungeon = 0; dungeon < 7; dungeon++) {
        for (int floor = 0; floor < enemies::FloorCount(dungeon); floor++) {
            EXPECT_EQ(Loaded(dungeon, floor, false), Retail(dungeon, floor, false)) << dungeon << " floor " << floor;
            EXPECT_EQ(Loaded(dungeon, floor, true), Retail(dungeon, floor, true)) << dungeon << " back floor " << floor;
        }
    }
}

TEST_F(EnemyFloors, TheTrackedDocumentIsTheExport) {
    ASSERT_TRUE(enemies::ExportFloors(directory / "exported"));
    const fs::path tracked = fs::path(__FILE__).parent_path().parent_path().parent_path() / "gameplay/enemies/floors.json";
    EXPECT_EQ(nlohmann::json::parse(std::ifstream(tracked)), nlohmann::json::parse(std::ifstream(directory / "exported/gameplay/enemies/floors.json")));
}

TEST_F(EnemyFloors, APatchReplacesTheFloorsItNamesAndPacksCombine) {
    Pack("bats", "enemies/floors.patch.json",
         Patch({
             {{"dungeon", 0}, {"floors", {{"1", {"vanilla:cave_bat"}}, {"3", {"vanilla:werewolf", "vanilla:cave_bat"}}}}}
    }));
    Pack("back", "enemies/floors.patch.json",
         Patch({
             {{"dungeon", 0}, {"floors", {{"3", {"vanilla:dasher"}}}}, {"back_floors", {{"8", nlohmann::json::array()}}}}
    }));
    Order(R"("bats","back")");
    EXPECT_EQ(Loaded(0, 0, false), std::vector<int>{52});
    EXPECT_EQ(Loaded(0, 2, false), std::vector<int>{3}) << "the later pack's list wins";
    EXPECT_EQ(Loaded(0, 1, false), Retail(0, 1, false)) << "a floor no patch names is as it was";
    EXPECT_TRUE(Loaded(0, 7, true).empty());
    EXPECT_EQ(Loaded(1, 0, false), Retail(1, 0, false));
}

// Packs that add to the same floor all keep theirs: a list may be added to and taken from instead of replaced, and a
// species already on the floor isn't added twice.
TEST_F(EnemyFloors, PacksAddingToOneFloorBothKeepTheirs) {
    Pack("wolves", "enemies/floors.patch.json",
         Patch({
             {{"dungeon", 0}, {"floors", {{"1", {{"add", {"vanilla:werewolf", "vanilla:cave_bat"}}}}}}}
    }));
    Pack("statues", "enemies/floors.patch.json",
         Patch({
             {{"dungeon", 0}, {"floors", {{"1", {{"remove", {"vanilla:dasher"}}, {"add", {"vanilla:statue"}}}}}}}
    }));
    Order(R"("wolves","statues")");
    EXPECT_EQ(Loaded(0, 0, false), (std::vector<int>{enemies::SpeciesEntry("vanilla:cave_bat"), enemies::SpeciesEntry("vanilla:skeleton_soldier"),
                                                     enemies::SpeciesEntry("vanilla:werewolf"), enemies::SpeciesEntry("vanilla:statue")}));
    EXPECT_EQ(Loaded(0, 1, false), Retail(0, 1, false));
}

// Replacing a floor's list another pack added to is a conflict; adding to one another pack replaced builds on it and
// isn't. A refused patch notes nothing.
TEST_F(EnemyFloors, ReplacingWhatAnotherPackChangedIsAConflict) {
    Pack("adds", "enemies/floors.patch.json", Patch({
                                                  {{"dungeon", 0}, {"floors", {{"1", {{"add", {"vanilla:werewolf"}}}}, {"2", {"vanilla:cave_bat"}}}}}
    }));
    Pack("bad", "enemies/floors.patch.json", Patch({
                                                 {{"dungeon", 0}, {"floors", {{"3", {"vanilla:cave_bat"}}}}},
                                                 {{"dungeon", 9}}
    }));
    Pack("replaces", "enemies/floors.patch.json",
         Patch({
             {{"dungeon", 0}, {"floors", {{"1", {"vanilla:statue"}}, {"2", {{"add", {"vanilla:dasher"}}}}, {"3", {"vanilla:dasher"}}}}}
    }));
    platform::mod_report::Clear();
    Order(R"("adds","bad","replaces")");
    std::vector<std::string> parts;
    for (const platform::mod_report::Entry &entry : platform::mod_report::Entries()) {
        if (entry.kind == platform::mod_report::Kind::Conflict) {
            parts.push_back(entry.part);
        }
    }
    EXPECT_EQ(parts, std::vector<std::string>{"vanilla:divine_beast_cave floors floor 1"});
}

// A whole list of more than nine is refused even when some of its species aren't loaded, as a full document's is; an
// add that takes a floor past nine refuses its patch, leaving what the packs before it made.
TEST_F(EnemyFloors, AListTooLongIsRefusedHoweverItIsGiven) {
    Pack("first", "enemies/floors.patch.json",
         Patch({
             {{"dungeon", 0}, {"floors", {{"1", {{"add", {"vanilla:werewolf"}}}}}}}
    }));
    Pack("ten", "enemies/floors.patch.json",
         Patch({
             {{"dungeon", 1},
              {"floors",
               {{"1", {"vanilla:cave_bat", "vanilla:dasher", "vanilla:statue", "vanilla:werewolf", "vanilla:flifli", "vanilla:hornet", "vanilla:halloween", "vanilla:gunny", "vanilla:gyon", "nobody:ghost"}}}}}
    }));
    Pack("crowd", "enemies/floors.patch.json",
         Patch({
             {{"dungeon", 0},
              {"floors",
               {{"1", {{"add", {"vanilla:statue", "vanilla:flifli", "vanilla:hornet", "vanilla:halloween", "vanilla:gunny", "vanilla:gyon"}}}}}}}
    }));
    Order(R"("first","ten","crowd")");
    EXPECT_EQ(Loaded(1, 0, false), Retail(1, 0, false));
    std::vector<int> first = Retail(0, 0, false);
    first.push_back(enemies::SpeciesEntry("vanilla:werewolf"));
    EXPECT_EQ(Loaded(0, 0, false), first) << "ten on the floor refuses the later patch, keeping the first's";
}

TEST_F(EnemyFloors, AnUnknownSpeciesIsLeftOutAndABadPatchIsRefusedWhole) {
    Pack("ghost", "enemies/floors.patch.json",
         Patch({
             {{"dungeon", 1}, {"floors", {{"2", {"vanilla:cave_bat", "nobody:ghost"}}}}}
    }));
    Pack("crowded", "enemies/floors.patch.json",
         Patch({
             {{"dungeon", 2}, {"floors", {{"1", {"vanilla:cave_bat"}}}}},
             {{"dungeon", 3},
              {"floors",
               {{"1", {"vanilla:cave_bat", "vanilla:dasher", "vanilla:statue", "vanilla:werewolf", "vanilla:flifli", "vanilla:hornet",
                       "vanilla:halloween", "vanilla:gunny", "vanilla:gyon", "vanilla:mummy"}}}}}
    }));
    Pack("deep", "enemies/floors.patch.json",
         Patch({
             {{"dungeon", 4}, {"floors", {{"16", {"vanilla:cave_bat"}}}}}
    }));
    Order(R"("ghost","crowded","deep")");
    EXPECT_EQ(Loaded(1, 1, false), std::vector<int>{52});
    EXPECT_EQ(Loaded(2, 0, false), Retail(2, 0, false)) << "ten species on a floor refuses the patch whole";
    EXPECT_EQ(Loaded(3, 0, false), Retail(3, 0, false));
    EXPECT_EQ(Loaded(4, 14, false), Retail(4, 14, false)) << "a floor past the dungeon's";
}

} // namespace

} // namespace dc::test
