#include <gtest/gtest.h>

#include <cstdint>
#include <vector>

#include "render/path_map.hpp"

namespace dc::test {

namespace {

// A dirt patch: a square of dirt 64 texels across in a 128 picture, clear round it, a darker rut across its middle.
std::vector<std::uint8_t> Patch() {
    std::vector<std::uint8_t> rgba(128 * 128 * 4, 0);
    for (int y = 0; y < 128; y++) {
        for (int x = 0; x < 128; x++) {
            std::uint8_t *texel = &rgba[(static_cast<std::size_t>(y) * 128 + x) * 4];
            const bool    dirt = x >= 32 && x < 96 && y >= 32 && y < 96;
            const std::uint8_t shade = y >= 62 && y < 66 ? 90 : 170;
            texel[0] = shade;
            texel[1] = static_cast<std::uint8_t>(shade * 0.85);
            texel[2] = static_cast<std::uint8_t>(shade * 0.6);
            texel[3] = dirt ? 255 : 0;
        }
    }
    return rgba;
}

std::uint8_t At(const dc::render::PathMap &map, int x, int y, int channel) { return map.levels[0][(static_cast<std::size_t>(y) * map.width + x) * 4 + channel]; }

} // namespace

TEST(RenderPathMap, EdgeDistanceIsHalfOnTheEdgeAndGrowsInwards) {
    const auto map = dc::render::MakePathMap(Patch(), 128, 128);
    ASSERT_EQ(map.width, 128u);
    ASSERT_EQ(map.levels.size(), 8u); // 128 down to 1
    EXPECT_NEAR(At(map, 32, 50, 1), 128, 12);  // the dirt's first texel, half a texel in
    EXPECT_NEAR(At(map, 31, 50, 1), 128, 12);  // the clear one beside it, half a texel out
    EXPECT_EQ(At(map, 64, 50, 1), 255);        // past a tenth of the picture in (18 texels)
    EXPECT_EQ(At(map, 5, 5, 1), 0);            // as far out
    EXPECT_LT(At(map, 40, 50, 1), At(map, 44, 50, 1));
}

TEST(RenderPathMap, TheEarthRisesFromItsEdgeAndTheRutLiesLower) {
    const auto map = dc::render::MakePathMap(Patch(), 128, 128);
    EXPECT_NEAR(At(map, 10, 10, 0), 115, 2); // the bank's foot outside (kPathFloor)
    EXPECT_LT(At(map, 32, 50, 0), 130);      // at the edge, about the foot
    EXPECT_GT(At(map, 50, 45, 0), 220);      // risen to its top inside
    EXPECT_LT(At(map, 70, 64, 0), At(map, 70, 45, 0)); // the dark rut lower than the dirt beside it
}

TEST(RenderPathMap, LevelsAverageTheOneAbove) {
    const auto map = dc::render::MakePathMap(Patch(), 128, 128);
    ASSERT_EQ(map.levels[1].size(), 64u * 64u * 4u);
    const auto &above = map.levels[0];
    const int   sum = above[(10 * 128 + 20) * 4] + above[(10 * 128 + 21) * 4] + above[(11 * 128 + 20) * 4] + above[(11 * 128 + 21) * 4];
    EXPECT_EQ(map.levels[1][(5 * 64 + 10) * 4], (sum + 2) / 4);
    EXPECT_EQ(map.levels.back().size(), 4u);
}

TEST(RenderPathMap, AnEmptyPictureMakesNoMap) {
    EXPECT_TRUE(dc::render::MakePathMap({}, 0, 0).levels.empty());
}

} // namespace dc::test
