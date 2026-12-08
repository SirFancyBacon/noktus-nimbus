// Generated tree crowns (game/crowns.hpp): a piece's crown cards found by their picture and region, split into stood-in strips of their own,
// and grouped into trees, on a small visual made here.

#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <string>
#include <vector>

#include "crowns.hpp"
#include "render/draw3d.hpp"

namespace {

using dc::game::crowns::Rule;
using dc::game::crowns::SplitCards;

// A triangle at x..x+1, y..y+1 on uvs u..u+0.1 (all three corners there).
void Triangle(dc::render::Draw3DVisual &visual, float x, float y, float u) {
    const auto first = static_cast<std::uint32_t>(visual.vertices.size());
    const std::array<std::array<float, 2>, 3> corners = {{{0, 0}, {1, 0}, {0, 1}}};
    for (const auto &c : corners) {
        gfx::Vertex3D vertex{};
        vertex.position[0] = x + c[0];
        vertex.position[1] = y + c[1];
        vertex.uv[0] = u + 0.1f * c[0];
        vertex.uv[1] = 0.1f * c[1];
        visual.vertices.push_back(vertex);
    }
    visual.indices.insert(visual.indices.end(), {first, first + 1, first + 2});
}

dc::render::Draw3DStrip Strip(int texture, std::uint32_t first, std::uint32_t count) {
    dc::render::Draw3DStrip strip;
    strip.texture = texture;
    strip.first_index = first;
    strip.index_count = count;
    return strip;
}

std::string Picture(int texture) {
    return texture == 5 ? "textures/atlas" : "textures/other";
}

const std::vector<Rule> kRules = {{.picture = "textures/atlas", .region = {0.5f, 0.0f, 1.0f, 0.5f}, .model = "crown.gltf"}};

TEST(Crowns, CardsAreSplitIntoStoodInStripsAndGroupedIntoTrees) {
    dc::render::Draw3DVisual visual;
    Triangle(visual, 0.0f, 0.0f, 0.1f);   // the trunk, on the atlas's other half
    Triangle(visual, 0.0f, 5.0f, 0.6f);   // a crown's card
    Triangle(visual, 0.5f, 5.5f, 0.7f);   // another overlapping it: the same tree
    Triangle(visual, 10.0f, 5.0f, 0.6f);  // a second tree
    Triangle(visual, 3.0f, 0.0f, 0.6f);   // the crown's picture on another texture: not a card
    visual.strips = {Strip(5, 0, 12), Strip(7, 12, 3)};
    visual.mdt_materials = {2, 3};

    const auto trees = SplitCards(visual, kRules, Picture);
    ASSERT_EQ(trees.size(), 2u);
    EXPECT_FLOAT_EQ(trees[0].low[0] + trees[1].low[0], 10.0f) << "one tree from x 0, one from x 10";
    for (const auto &tree : trees) {
        EXPECT_EQ(tree.rule, 0);
        EXPECT_FLOAT_EQ(tree.low[1], 5.0f);
        EXPECT_FLOAT_EQ(tree.high[1], tree.low[0] == 0.0f ? 6.5f : 6.0f);
    }
    ASSERT_EQ(visual.strips.size(), 3u);
    EXPECT_FALSE(visual.strips[0].stood_in);
    EXPECT_EQ(visual.strips[0].index_count, 3u) << "the trunk stays where it was";
    EXPECT_TRUE(visual.strips[1].stood_in);
    EXPECT_EQ(visual.strips[1].first_index, 3u);
    EXPECT_EQ(visual.strips[1].index_count, 9u);
    EXPECT_EQ(visual.strips[1].texture, 5);
    EXPECT_FALSE(visual.strips[2].stood_in);
    EXPECT_EQ(visual.strips[2].first_index, 12u);
    EXPECT_EQ(visual.indices.size(), 15u);
    EXPECT_EQ(visual.mdt_materials, (std::vector<std::int32_t>{2, 2, 3})) << "each strip keeps its material";
}

// One picture holding several crowns: each card is its own region's, and cards that touch are one tree whichever crowns they show (Norune's
// crown over another's under-layer), the crown of the most of its cards.
TEST(Crowns, APictureMayHoldSeveralCrowns) {
    const std::vector<Rule> rules = {{.picture = "textures/atlas", .region = {0.5f, 0.0f, 1.0f, 0.5f}, .model = "big.gltf"},
                                     {.picture = "textures/atlas", .region = {0.0f, 0.5f, 0.25f, 0.75f}, .model = "small.gltf"}};
    dc::render::Draw3DVisual visual;
    Triangle(visual, 0.0f, 5.0f, 0.6f);   // the big crown
    Triangle(visual, 0.5f, 5.0f, 0.0f);   // the small one's, on uvs 0..0.1 by 0..0.1: in neither region
    Triangle(visual, 0.2f, 4.5f, 0.0f);   // another of the small one's
    Triangle(visual, 20.0f, 5.0f, 0.0f);  // a small crown's tree of its own
    visual.strips = {Strip(5, 0, 12)};
    for (auto &vertex : visual.vertices) {
        if (vertex.uv[0] < 0.2f) {
            vertex.uv[1] += 0.55f;        // now within the small crown's region
        }
    }
    const auto trees = SplitCards(visual, rules, Picture);
    ASSERT_EQ(trees.size(), 2u) << "the touching cards one tree, the far one another";
    for (const auto &tree : trees) {
        EXPECT_EQ(tree.rule, 1) << "the small crown's: most of each tree's cards";
    }
    EXPECT_EQ(visual.strips.size(), 1u) << "every card stood in, the strip all cards";
    EXPECT_TRUE(visual.strips[0].stood_in);
}

float Distance(const std::array<float, 3> &a, const std::array<float, 3> &b) {
    return std::sqrt((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]));
}

// A ring of corners round a point, as a trunk's or branch's cross-section.
void Ring(std::vector<std::array<float, 3>> &corners, float x, float y, float z, float radius) {
    for (int k = 0; k < 6; k++) {
        const float angle = 6.2831853f * static_cast<float>(k) / 6.0f;
        corners.push_back({x + radius * std::cos(angle), y, z + radius * std::sin(angle)});
    }
}

// A trunk 10 tall, 1 thick, and a branch off it ending higher, beside it: two tips, the branch's first, each its own way and thickness.
TEST(Crowns, ATreesTipsAreItsTrunksAndBranchesEnds) {
    std::vector<std::array<float, 3>> corners;
    Ring(corners, 0.0f, 0.0f, 0.0f, 1.0f);
    Ring(corners, 0.0f, 5.0f, 0.0f, 0.9f);
    Ring(corners, 0.0f, 10.0f, 0.0f, 0.8f);
    Ring(corners, 1.5f, 7.0f, 0.0f, 0.5f);
    Ring(corners, 5.0f, 11.0f, 0.0f, 0.4f);
    const auto tips = dc::game::crowns::Tips(corners);
    ASSERT_EQ(tips.size(), 2u);
    EXPECT_NEAR(tips[0].at[1], 11.0f, 1e-4f) << "the branch's end, the highest";
    EXPECT_GT(tips[0].at[0], 4.0f);
    EXPECT_GT(tips[0].toward[0], 0.3f) << "growing out the way the branch leans";
    EXPECT_NEAR(tips[1].at[1], 10.0f, 1e-4f) << "the trunk's top";
    EXPECT_GT(tips[1].toward[1], 0.9f) << "growing up";
    EXPECT_GT(tips[1].thickness, tips[0].thickness) << "the trunk thicker than the branch";
    EXPECT_TRUE(dc::game::crowns::Tips(std::vector<std::array<float, 3>>(3, {0, 0, 0})).empty()) << "too few corners";
}

// Limbs from a tip into each lobe, branching: the nearer lobe's limb from the tip, the farther one's forking from the end of that limb (it's
// nearer than the tip), thinner.
TEST(Crowns, LimbsBranchFromTheTipsIntoTheLobes) {
    const std::vector<dc::game::crowns::Tip>    tips = {{.at = {0, 10, 0}, .toward = {0, 1, 0}, .thickness = 1.0f}};
    const std::vector<std::array<float, 4>>     lobes = {{4, 16, 0, 2}, {-3, 15, 2, 2}};
    const auto limbs = dc::game::crowns::GrowLimbs(tips, lobes, 6, 7);
    ASSERT_EQ(limbs.positions.size(), 2u * 8u * 7u);
    EXPECT_EQ(limbs.indices.size(), 2u * 7u * 6u * 6u);
    EXPECT_EQ(limbs.normals.size(), limbs.positions.size());
    EXPECT_EQ(limbs.uvs.size(), limbs.positions.size());
    EXPECT_EQ(limbs.occlusion.size(), limbs.positions.size());
    const auto ring_middle = [&](std::size_t limb, std::size_t ring) {
        std::array<float, 3> middle{};
        for (std::size_t k = 0; k < 6; k++) {
            const auto &p = limbs.positions[(limb * 8u + ring) * 7u + k];
            middle = {middle[0] + p[0] / 6.0f, middle[1] + p[1] / 6.0f, middle[2] + p[2] / 6.0f};
        }
        return middle;
    };
    // The first: round the tip, a little inside it, nearly as thick; most of the way (0.8) to the nearer lobe's middle.
    for (std::size_t k = 0; k < 7; k++) {
        EXPECT_NEAR(std::hypot(limbs.positions[k][0], limbs.positions[k][2]), 0.9f, 0.05f) << "nearly the tip's thickness";
    }
    EXPECT_NEAR(ring_middle(0, 0)[1], 9.1f, 0.05f);
    const auto first_end = ring_middle(0, 7);
    EXPECT_NEAR(first_end[0], -2.4f, 0.05f);
    EXPECT_NEAR(first_end[1], 14.0f, 0.05f);
    EXPECT_NEAR(first_end[2], 1.6f, 0.05f);
    // The second forks from the first's end, most of the way to the farther lobe's middle, thinner.
    EXPECT_LT(Distance(ring_middle(1, 0), first_end), 0.5f);
    const auto second_end = ring_middle(1, 7);
    EXPECT_NEAR(second_end[0], 2.72f, 0.05f);
    EXPECT_NEAR(second_end[1], 15.6f, 0.05f);
    const auto &rim = limbs.positions[8u * 7u];
    EXPECT_LT(Distance(rim, ring_middle(1, 0)), 0.5f) << "thinner than the trunk's limb";
    EXPECT_TRUE(dc::game::crowns::GrowLimbs({}, lobes, 6, 7).positions.empty());
}

TEST(Crowns, APieceWithoutCardsIsLeftAsItIs) {
    dc::render::Draw3DVisual visual;
    Triangle(visual, 0.0f, 0.0f, 0.1f);
    visual.strips = {Strip(5, 0, 3)};
    EXPECT_TRUE(SplitCards(visual, kRules, Picture).empty());
    ASSERT_EQ(visual.strips.size(), 1u);
    EXPECT_FALSE(visual.strips[0].stood_in);
    EXPECT_TRUE(SplitCards(visual, {}, Picture).empty()) << "no rules";
}

} // namespace
