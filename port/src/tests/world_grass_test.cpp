// nlohmann/json before the game headers, whose one-letter macros it cannot stand.
#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <filesystem>
#include <format>
#include <fstream>
#include <string>

#include "platform/datapacks.hpp"
#include "platform/native_config.hpp"
#include "tests/platform_fixture.hpp"
#include "render/path_map.hpp"
#include "world/grass.hpp"

namespace dc::test {

using namespace dc::platform;
namespace grass = dc::world::grass;

namespace {

namespace fs = std::filesystem;

class WorldGrass : public ::testing::Test {
protected:
    fs::path directory = fs::canonical(fs::temp_directory_path()) / std::format("dc_world_grass_{}", ProcessId());
    fs::path data = directory / "data";

    void SetUp() override {
        fs::remove_all(directory);
        fs::create_directories(data);
    }

    void TearDown() override {
        datapacks::Clear();
        grass::Load();
        fs::remove_all(directory);
    }

    void Use(const nlohmann::json &towns, const nlohmann::json &paths = nullptr) const {
        const fs::path file = directory / "datapacks/test/gameplay/visuals/grass.json";
        fs::create_directories(file.parent_path());
        nlohmann::json document = {
            {"schema_version", native_config::kBaseVersion},
            {"kind",           "grass"                    },
            {"towns",          towns                      }
        };
        if (!paths.is_null()) {
            document["paths"] = paths;
        }
        std::ofstream(file) << document.dump();
        std::ofstream(directory / "datapacks/datapacks.json") << R"({"schema_version":1,"load_order":["test"]})";
        datapacks::Load(data, {});
        grass::Load();
    }
};

} // namespace

TEST_F(WorldGrass, WithoutADocumentEveryTownGrowsTheDefault) {
    datapacks::Clear();
    grass::Load();
    for (int town = 0; town < 6; town++) {
        EXPECT_EQ(grass::TownHeight(town), grass::kDefaultHeight) << town;
    }
    EXPECT_EQ(grass::TownHeight(-1), 0.0f);
    EXPECT_EQ(grass::TownHeight(6), 0.0f);
}

TEST_F(WorldGrass, ADocumentSetsTownsAndZeroIsNone) {
    Use(nlohmann::json::array({
        {{"town", "vanilla:matataki"}, {"height", 0.4}},
        {{"town", "muska_lacka"}, {"height", 0.0}}
    }));
    EXPECT_FLOAT_EQ(grass::TownHeight(1), 0.4f);
    EXPECT_EQ(grass::TownHeight(3), 0.0f);
    EXPECT_EQ(grass::TownHeight(0), grass::kDefaultHeight) << "a town left out grows the default";
}

TEST_F(WorldGrass, ADocumentOutOfRangeOrTwiceIsRefusedWhole) {
    Use(nlohmann::json::array({
        {{"town", "vanilla:matataki"}, {"height", 0.4}},
        {{"town", "vanilla:queens"}, {"height", 2.0}}
    }));
    EXPECT_EQ(grass::TownHeight(1), grass::kDefaultHeight);
    Use(nlohmann::json::array({
        {{"town", "vanilla:norune"}, {"height", 0.1}},
        {{"town", "norune"}, {"height", 0.2}}
    }));
    EXPECT_EQ(grass::TownHeight(0), grass::kDefaultHeight);
}

// The pictures that are paths' ground: those listed, by their first level's path; a list with a name twice is refused whole, as a bad document is.
TEST_F(WorldGrass, ADocumentListsPathsPictures) {
    Use(nlohmann::json::array(), nlohmann::json::array({"textures/gedit/e01/e01b01_img-a8548cbda15461d4_23", "textures/gedit/e01/e01b01_img-a8548cbda15461d4_26"}));
    EXPECT_TRUE(dc::render::IsPathPicture("textures/gedit/e01/e01b01_img-a8548cbda15461d4_23"));
    EXPECT_TRUE(dc::render::IsPathPicture("textures/gedit/e01/e01b01_img-a8548cbda15461d4_26"));
    EXPECT_FALSE(dc::render::IsPathPicture("textures/gedit/e01/e01b01_img-a8548cbda15461d4_1"));
    Use(nlohmann::json::array(), nlohmann::json::array({"textures/a", "textures/a"}));
    EXPECT_FALSE(dc::render::IsPathPicture("textures/a"));
}

} // namespace dc::test
