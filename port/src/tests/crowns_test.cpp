// Generated tree crowns (game/crowns.hpp): a piece's crown cards found by their picture and region, split into stood-in strips of their own,
// and grouped into trees, on a small visual made here.

#include <gtest/gtest.h>

#include <array>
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
