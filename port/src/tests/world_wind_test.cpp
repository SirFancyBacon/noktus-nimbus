// nlohmann/json before the game headers, whose one-letter macros it cannot stand.
#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <array>
#include <filesystem>
#include <format>
#include <fstream>
#include <string>

#include "dun/gameloop.hpp"
#include "editloop.hpp"
#include "editmapscript.hpp"
#include "main.hpp"
#include "platform/datapacks.hpp"
#include "platform/native_config.hpp"
#include "tests/platform_fixture.hpp"
#include "game/wind.hpp"
#include "world/wind.hpp"

namespace dc::test {

using namespace dc::platform;
namespace wind = dc::world::wind;

namespace {

namespace fs = std::filesystem;

class WorldWind : public ::testing::Test {
protected:
    fs::path directory = fs::canonical(fs::temp_directory_path()) / std::format("dc_world_wind_{}", ProcessId());
    fs::path data = directory / "data";
    int      saved_mode = game::mode;
    int      saved_map = game::NowEditMap;
    int      saved_dungeon = game::selectMapNo;

    void SetUp() override {
        fs::remove_all(directory);
        fs::create_directories(data);
    }

    void TearDown() override {
        game::mode = saved_mode;
        game::NowEditMap = saved_map;
        game::selectMapNo = saved_dungeon;
        datapacks::Clear();
        wind::Load();
        fs::remove_all(directory);
    }

    void Use(const nlohmann::json &document) const {
        const fs::path file = directory / "datapacks/test/gameplay/visuals/wind.json";
        fs::create_directories(file.parent_path());
        std::ofstream(file) << document.dump();
        std::ofstream(directory / "datapacks/datapacks.json") << R"({"schema_version":1,"load_order":["test"]})";
        datapacks::Load(data, {});
        wind::Load();
    }

    static nlohmann::json Document(const nlohmann::json &towns, const nlohmann::json &dungeons) {
        return {
            {"schema_version", native_config::kBaseVersion},
            {"kind",           "wind"                     },
            {"towns",          towns                      },
            {"dungeons",       dungeons                   }
        };
    }
};

} // namespace

TEST(WorldWindPush, UntunedInTheOpenIsTheGamesOwn) {
    game::CWind game;
    std::array<float, 3> direction = {0.3f, 0.0f, 0.1f};
    game.SetDir(direction.data());
    game.SetVelocity(0.4f);
    game.gust = 0.62f;
    float retail[4];
    game.GetWindNoise(retail);
    const auto push = wind::Push({game.dir[0], game.dir[1], game.dir[2]}, game.velocity, game.gust, 1.0f, 1.0f, 1.0f);
    for (int axis = 0; axis < 3; axis++) {
        EXPECT_NEAR(push[static_cast<std::size_t>(axis)], retail[axis], 1e-6f) << axis;
    }
}

TEST(WorldWindPush, CoverLeavesATenthAndSteadyIgnoresTheGust) {
    const auto open = wind::Push({1.0f, 0.0f, 0.0f}, 0.4f, 1.0f, 1.0f, 1.0f, 1.0f);
    const auto covered = wind::Push({1.0f, 0.0f, 0.0f}, 0.4f, 1.0f, 1.0f, 1.0f, 0.0f);
    EXPECT_NEAR(covered[0], open[0] * wind::kLeastShare, 1e-6f);
    const auto still = wind::Push({2.0f, 0.0f, 0.0f}, 0.4f, 0.0f, 0.0f, 1.0f, 1.0f);
    EXPECT_NEAR(still[0], 0.4f, 1e-6f) << "no gusts: full speed whatever the gust, the direction's length aside";
    const auto stronger = wind::Push({1.0f, 0.0f, 0.0f}, 0.4f, 0.5f, 1.0f, 2.0f, 1.0f);
    EXPECT_NEAR(stronger[0], 0.4f, 1e-6f);
    const auto nowhere = wind::Push({0.0f, 0.0f, 0.0f}, 0.4f, 1.0f, 1.0f, 1.0f, 1.0f);
    EXPECT_EQ(nowhere[0], 0.0f);
}

TEST_F(WorldWind, WithoutADocumentTownsBlowAsTheGameAndDungeonsNot) {
    datapacks::Clear();
    wind::Load();
    EXPECT_EQ(wind::Town(0).strength, 1.0f);
    EXPECT_EQ(wind::Town(0).gusts, 1.0f);
    for (int dungeon = 0; dungeon < 7; dungeon++) {
        EXPECT_EQ(wind::Dungeon(dungeon).speed, 0.0f) << dungeon;
    }
    EXPECT_EQ(wind::Dungeon(99).speed, 0.0f);
}

TEST_F(WorldWind, ADocumentTunesItsPlaces) {
    Use(Document(nlohmann::json::array({
                     {{"town", "vanilla:queens"}, {"strength", 1.5}, {"gusts", 0.5}}
    }),
                 nlohmann::json::array({{{"dungeon", "vanilla:wise_owl_forest"}, {"speed", 0.25}, {"direction", {0.0, 0.0, 2.0}}}})));
    EXPECT_EQ(wind::Town(2).strength, 1.5f);
    EXPECT_EQ(wind::Town(2).gusts, 0.5f);
    EXPECT_EQ(wind::Town(0).strength, 1.0f) << "a town left out blows as the game does";
    EXPECT_EQ(wind::Dungeon(1).speed, 0.25f);
    EXPECT_EQ(wind::Dungeon(1).direction[2], 2.0f);
    EXPECT_EQ(wind::Dungeon(0).speed, 0.0f) << "a dungeon left out has none";
}

TEST_F(WorldWind, ADocumentOutOfRangeIsRefusedWhole) {
    Use(Document(nlohmann::json::array({
                     {{"town", "vanilla:norune"}, {"strength", 2.0}}
    }),
                 nlohmann::json::array({{{"dungeon", "vanilla:moon_sea"}, {"speed", 0.2}, {"gusts", 1.5}}})));
    EXPECT_EQ(wind::Town(0).strength, 1.0f);
    EXPECT_EQ(wind::Dungeon(4).speed, 0.0f);
    Use(Document(nlohmann::json::array(), nlohmann::json::array({{{"dungeon", "vanilla:moon_sea"}, {"speed", 0.2}, {"direction", {0.0, 0.0, 0.0}}}})));
    EXPECT_EQ(wind::Dungeon(4).speed, 0.0f) << "a direction that points nowhere";
    Use(Document(nlohmann::json::array({{{"town", "vanilla:norune"}}, {{"town", "norune"}}}), nlohmann::json::array()));
    EXPECT_EQ(wind::Town(0).strength, 1.0f) << "a town twice";
}

TEST_F(WorldWind, ClothTakesTheTownsTunedWindAndInADungeonTheDocuments) {
    Use(Document(nlohmann::json::array({
                     {{"town", "vanilla:norune"}, {"strength", 2.0}, {"gusts", 0.0}}
    }),
                 nlohmann::json::array({{{"dungeon", "vanilla:wise_owl_forest"}, {"speed", 0.25}, {"direction", {1.0, 0.0, 0.0}}, {"gusts", 0.0}}})));
    const float anchor[3] = {0.0f, 0.0f, 0.0f};
    float       out[4];

    // Without Noktus every place is open.
    game::mode = game::GAME_MODE_EDIT;
    game::NowEditMap = 0;
    std::array<float, 3> direction = {0.0f, 0.0f, 1.0f};
    game::EdWind.SetDir(direction.data());
    game::EdWind.SetVelocity(0.4f);
    game::EdWind.gust = 0.3f;
    wind::ClothPush(&game::EdWind, anchor, out);
    EXPECT_NEAR(out[2], 0.8f, 1e-6f) << "twice the game's, steady";
    EXPECT_EQ(out[3], 0.0f);

    game::NowEditMap = 12; // a scene's map: the game's own
    wind::ClothPush(&game::EdWind, anchor, out);
    EXPECT_NEAR(out[2], 0.4f * 0.3f, 1e-6f);

    game::CWind title;
    title.SetDir(direction.data());
    title.SetVelocity(1.0f);
    title.gust = 0.5f;
    wind::ClothPush(&title, anchor, out);
    EXPECT_NEAR(out[2], 0.5f, 1e-6f) << "another wind as the game blows it";

    game::mode = game::GAME_MODE_DUNGEON;
    game::selectMapNo = 1;
    wind::ClothPush(nullptr, anchor, out);
    EXPECT_NEAR(out[0], 0.25f, 1e-6f);
    game::selectMapNo = 0;
    wind::ClothPush(nullptr, anchor, out);
    EXPECT_EQ(out[0], 0.0f) << "the cave has none";

    game::mode = game::GAME_MODE_EDIT;
    wind::ClothPush(nullptr, anchor, out);
    EXPECT_EQ(out[0], 0.0f) << "indoors the game gives none, and none is added";
}

// Paused, the wind's gusts hold (Noktus's Wind::held): a town's pause and its menus, a dungeon's pause and its battle menu; walking or
// playing, they blow on.
TEST_F(WorldWind, TheWindHoldsWhileTheGameIsPaused) {
    const int saved_town_mode = game::GameMode;
    const int saved_pause = game::EdPauseFlag;
    const int saved_task = game::gameTask;
    const int saved_battle = game::BtGameModeFlag;
    game::mode = game::GAME_MODE_EDIT;
    game::EdPauseFlag = 0;
    game::GameMode = game::ED_MODE_WALK;
    EXPECT_FALSE(wind::Held());
    game::EdPauseFlag = 1;
    EXPECT_TRUE(wind::Held()) << "the town's pause";
    game::EdPauseFlag = 0;
    game::GameMode = game::ED_MODE_RETURN_MENU_WALK;
    EXPECT_TRUE(wind::Held()) << "its pause menu";
    game::mode = game::GAME_MODE_DUNGEON;
    game::gameTask = game::GAME_TASK_PLAY;
    game::BtGameModeFlag = game::BT_GAME_MODE_PLAY;
    EXPECT_FALSE(wind::Held());
    game::gameTask = game::GAME_TASK_PAUSE;
    EXPECT_TRUE(wind::Held()) << "the dungeon's pause";
    game::gameTask = game::GAME_TASK_PLAY;
    game::BtGameModeFlag = game::BT_GAME_MODE_BATTLE_MENU;
    EXPECT_TRUE(wind::Held()) << "its battle menu";
    game::GameMode = saved_town_mode;
    game::EdPauseFlag = saved_pause;
    game::gameTask = saved_task;
    game::BtGameModeFlag = saved_battle;
}

} // namespace dc::test
