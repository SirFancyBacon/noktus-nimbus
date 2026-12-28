#include <gtest/gtest.h>

#include <cstdint>
#include <cstring>
#include <vector>

#include "render/texture_registry.hpp"
#include "text/digit_sheets.hpp"

namespace dc::test {

using namespace dc::render;
using namespace dc::text;

namespace {

constexpr std::uint8_t kClear[4] = {0, 0, 0, 0};
constexpr std::uint8_t kRing[4] = {10, 20, 90, 255};
constexpr std::uint8_t kFill[4] = {230, 220, 180, 255};
constexpr std::uint8_t kBackdrop[4] = {40, 60, 80, 255};

PortDecodedTexture Sheet(unsigned width, unsigned height) {
    PortDecodedTexture texture;
    texture.width = width;
    texture.height = height;
    texture.format = gfx::TextureFormat::Rgba8;
    texture.levels.emplace_back(static_cast<std::size_t>(width) * height * 4, 0);
    return texture;
}

void Put(PortDecodedTexture &texture, int x, int y, const std::uint8_t (&rgba)[4]) {
    std::memcpy(&texture.levels[0][(static_cast<std::size_t>(y) * texture.width + x) * 4], rgba, 4);
}

const std::uint8_t *At(const PortDecodedTexture &texture, int x, int y) {
    const unsigned width = texture.width * texture.scale;
    return &texture.levels[0][(static_cast<std::size_t>(y) * width + x) * 4];
}

// A painted digit as the sheets have one: a block of fill, x0..x1 by y0..y1 of the cell at (cx, cy), ringed a texel wide.
void PaintedDigit(PortDecodedTexture &texture, int cx, int cy, int x0, int y0, int x1, int y1, const std::uint8_t (&fill)[4],
                  const std::uint8_t (&ring)[4] = kRing) {
    for (int y = y0 - 1; y <= y1 + 1; y++) {
        for (int x = x0 - 1; x <= x1 + 1; x++) {
            const bool inside = x >= x0 && x <= x1 && y >= y0 && y <= y1;
            Put(texture, cx + x, cy + y, inside ? fill : ring);
        }
    }
}

} // namespace

TEST(DigitSheets, EverySetIsInsideItsSheetAndNoCellsOverlap) {
    for (const digits::Sheet &sheet : digits::Sheets()) {
        std::vector<int> owner(static_cast<std::size_t>(sheet.width) * sheet.height, -1);
        int              index = 0;
        for (const digits::Set &set : sheet.sets) {
            ASSERT_FALSE(set.glyphs.empty()) << sheet.name;
            const int right = set.x + static_cast<int>(set.glyphs.size()) * set.width;
            EXPECT_LE(right, sheet.width) << sheet.name << " set " << index;
            EXPECT_LE(set.y + set.height, sheet.height) << sheet.name << " set " << index;
            for (int y = set.y; y < set.y + set.height && y < sheet.height; y++) {
                for (int x = set.x; x < right && x < sheet.width; x++) {
                    int &cell = owner[static_cast<std::size_t>(y) * sheet.width + x];
                    EXPECT_EQ(cell, -1) << sheet.name << " sets " << cell << " and " << index << " at " << x << "," << y;
                    cell = index;
                }
            }
            index++;
        }
    }
}

TEST(DigitSheets, FindsASheetByItsNameAndSizeOnly) {
    EXPECT_NE(digits::Find("stayframe", 640, 224), nullptr);
    EXPECT_NE(digits::Find("perbrd", 512, 256), nullptr);
    EXPECT_NE(digits::Find("wepstatus", 384, 512), nullptr);
    EXPECT_EQ(digits::Find("status", 128, 128), nullptr); // another texture of that name
    EXPECT_EQ(digits::Find("charaface", 512, 256), nullptr);
}

TEST(DigitSheets, DetailFollowsTheScreen) {
    EXPECT_EQ(digits::DetailFor(1.6f), 4u);
    EXPECT_EQ(digits::DetailFor(3.0f), 4u);
    EXPECT_EQ(digits::DetailFor(4.5f), 8u);
}

TEST(DigitSheets, TheFontIsThere) {
    EXPECT_TRUE(digits::Ready());
}

TEST(DigitSheets, LeavesOtherTexturesAndPacksPicturesAlone) {
    PortDecodedTexture other = Sheet(640, 224);
    EXPECT_FALSE(digits::Prepare("frame", other));
    EXPECT_EQ(other.scale, 1u);

    PortDecodedTexture packs = Sheet(640, 224);
    PaintedDigit(packs, 0, 212, 3, 2, 8, 9, kFill);
    packs.from_pack = true;
    const std::vector<std::uint8_t> before = packs.levels[0];
    EXPECT_FALSE(digits::Prepare("stayframe", packs));
    EXPECT_EQ(packs.scale, 1u);
    EXPECT_EQ(packs.levels[0], before);
}

TEST(DigitSheets, ASheetWithoutDigitsIsLeft) {
    PortDecodedTexture texture = Sheet(640, 224);
    EXPECT_FALSE(digits::Paint(*digits::Find("stayframe", 640, 224), texture, 4));
    EXPECT_EQ(texture.scale, 1u);
}

TEST(DigitSheets, PaintsTheGlyphInThePaintedOnesBoxInItsColours) {
    PortDecodedTexture texture = Sheet(640, 224);
    for (int y = 0; y < 224; y++) {
        for (int x = 0; x < 640; x++) {
            Put(texture, x, y, y < 100 ? kBackdrop : kClear);
        }
    }
    // The cream menu set's 8 (cell 8 at y 212): fill from 3,2 to 8,9. Its 3's cell holds only a dark mark, no fill.
    PaintedDigit(texture, 8 * 12, 212, 3, 2, 8, 9, kFill);
    Put(texture, 3 * 12 + 5, 212 + 5, kBackdrop);
    ASSERT_TRUE(digits::Paint(*digits::Find("stayframe", 640, 224), texture, 4));
    EXPECT_EQ(texture.scale, 4u);
    ASSERT_EQ(texture.levels[0].size(), static_cast<std::size_t>(640 * 4) * 224 * 4 * 4);

    // Outside the sets the sheet is as it was, each texel a block.
    const std::uint8_t *backdrop = At(texture, 50 * 4 + 1, 30 * 4 + 2);
    EXPECT_EQ(std::memcmp(backdrop, kBackdrop, 4), 0);

    // In the cell: the 8's fill colour on its strokes, the ring's colour round it, and clear beyond, the box filled top to bottom.
    int fill_pixels = 0;
    int ring_pixels = 0;
    int top = 1 << 20;
    int bottom = -1;
    for (int y = 0; y < 12 * 4; y++) {
        for (int x = 0; x < 12 * 4; x++) {
            const std::uint8_t *p = At(texture, 8 * 12 * 4 + x, 212 * 4 + y);
            if (p[3] == 255 && std::abs(p[0] - kFill[0]) < 4 && std::abs(p[2] - kFill[2]) < 4) {
                fill_pixels++;
                top = std::min(top, y);
                bottom = std::max(bottom, y);
            } else if (p[3] == 255 && std::abs(p[0] - kRing[0]) < 4 && std::abs(p[2] - kRing[2]) < 4) {
                ring_pixels++;
            }
        }
    }
    EXPECT_GT(fill_pixels, 100);
    EXPECT_GT(ring_pixels, 50);
    EXPECT_NEAR(top, 2 * 4, 1); // its edge rows blend with the ring
    EXPECT_NEAR(bottom, 10 * 4 - 1, 1);
    EXPECT_EQ(At(texture, 8 * 12 * 4, 212 * 4)[3], 0);
    // A cell with no painted glyph keeps its own pixels.
    EXPECT_EQ(std::memcmp(At(texture, 3 * 12 * 4 + 5 * 4 + 1, 212 * 4 + 5 * 4 + 1), kBackdrop, 4), 0);
}

TEST(DigitSheets, TheHudsSmallZeroIsDrawnFullSize) {
    PortDecodedTexture texture = Sheet(640, 224);
    // The small white HUD set (y 176): its 0 painted small and round (rows 5 to 8), its 8 full height (rows 1 to 9).
    PaintedDigit(texture, 0, 176, 3, 5, 8, 8, kFill);
    PaintedDigit(texture, 8 * 12, 176, 3, 1, 8, 9, kFill);
    ASSERT_TRUE(digits::Paint(*digits::Find("stayframe", 640, 224), texture, 4));
    int top = 1 << 20;
    int bottom = -1;
    for (int y = 0; y < 12 * 4; y++) {
        for (int x = 0; x < 12 * 4; x++) {
            const std::uint8_t *p = At(texture, x, 176 * 4 + y);
            if (p[3] == 255 && std::abs(p[0] - kFill[0]) < 4 && std::abs(p[2] - kFill[2]) < 4) {
                top = std::min(top, y);
                bottom = std::max(bottom, y);
            }
        }
    }
    EXPECT_NEAR(top, 1 * 4, 1); // the 8's box, not the small 0's
    EXPECT_NEAR(bottom, 10 * 4 - 1, 1);
}

TEST(DigitSheets, TheBigSetsStandOnTheirDrop) {
    PortDecodedTexture texture = Sheet(640, 224);
    // The red set's 1 (cell 1 at y 124): fill from 4,1 to 7,13, a row of dark red under it, and two of black below.
    constexpr std::uint8_t        red[4] = {240, 90, 80, 255};
    constexpr std::uint8_t        side[4] = {185, 35, 2, 255};
    static constexpr std::uint8_t black[4] = {0, 0, 0, 255};
    PaintedDigit(texture, 12, 124, 4, 1, 7, 13, red, black);
    for (int x = 4; x <= 7; x++) {
        Put(texture, 12 + x, 124 + 14, side);
        Put(texture, 12 + x, 124 + 15, black);
        Put(texture, 12 + x, 124 + 16, black);
    }
    ASSERT_TRUE(digits::Paint(*digits::Find("stayframe", 640, 224), texture, 4));
    // Under the 1's foot, the side's colour a texel down, then the outline's black.
    const int           foot_x = 12 * 4 + 5 * 4 + 2;
    const std::uint8_t *under = At(texture, foot_x, 124 * 4 + 14 * 4 + 2);
    const std::uint8_t *below = At(texture, foot_x, 124 * 4 + 15 * 4 + 2);
    EXPECT_EQ(under[3], 255);
    EXPECT_NEAR(under[0], side[0], 6);
    EXPECT_NEAR(under[1], side[1], 6);
    EXPECT_EQ(below[3], 255);
    EXPECT_LT(below[0], 10);
}

TEST(DigitSheets, TheMoneyRowsAreLitMetal) {
    PortDecodedTexture texture = Sheet(512, 256);
    // Every cell of the gold row painted in the three faces' colours: white top, cream left, gold lower right.
    for (int cell = 0; cell < 12; cell++) {
        for (int y = 1; y <= 10; y++) {
            for (int x = 1; x <= 10; x++) {
                const int           face = x + y >= 12 ? 2 : (x - y <= -1 ? (x + y < 10 ? 1 : 2) : 0);
                const std::uint8_t  white[4] = {250, 248, 245, 255};
                const std::uint8_t  cream[4] = {235, 225, 205, 255};
                const std::uint8_t  gold[4] = {215, 195, 130, 255};
                const std::uint8_t *colour = face == 0 ? white : (face == 1 ? cream : gold);
                std::memcpy(&texture.levels[0][(static_cast<std::size_t>(220 + y) * 512 + cell * 12 + x) * 4], colour, 4);
            }
            Put(texture, cell * 12, 220 + y, kRing);
            Put(texture, cell * 12 + 11, 220 + y, kRing);
        }
    }
    ASSERT_TRUE(digits::Paint(*digits::Find("perbrd", 512, 256), texture, 4));
    // The 0 (cell 0) on one row, 6 texels down, which the faces split: its left stroke cream, its right stroke gold (one colour,
    // were the fill's colour taken row by row); its top stroke white.
    const std::uint8_t *left = At(texture, 7, 220 * 4 + 6 * 4 + 2);
    const std::uint8_t *right = At(texture, 41, 220 * 4 + 6 * 4 + 2);
    const std::uint8_t *top = At(texture, 22, 220 * 4 + 6);
    ASSERT_EQ(left[3], 255);
    ASSERT_EQ(right[3], 255);
    ASSERT_EQ(top[3], 255);
    EXPECT_NEAR(left[2], 205, 8);
    EXPECT_NEAR(right[2], 130, 8);
    EXPECT_GT(top[2], 238);
}

TEST(DigitSheets, APaletteSheetWithLevelsComesOutWhole) {
    // The weapon values' sheet as the raw path gives it: indices into a palette, with a level under the first.
    PortDecodedTexture texture;
    texture.width = 384;
    texture.height = 512;
    texture.format = gfx::TextureFormat::Index8;
    texture.palette[0] = 0;           // clear
    texture.palette[1] = 0xFF5A140Au; // the ring, as RGBA in memory
    texture.palette[2] = 0xFFB4DCE6u; // the fill
    texture.levels.emplace_back(static_cast<std::size_t>(384) * 512, 0);
    texture.levels.emplace_back(static_cast<std::size_t>(192) * 256, 0);
    for (int y = 1; y <= 10; y++) {
        for (int x = 2; x <= 9; x++) {
            const bool inside = x > 2 && x < 9 && y > 1 && y < 10;
            texture.levels[0][static_cast<std::size_t>(500 + y) * 384 + 212 + 5 * 12 + x] = inside ? 2 : 1;
        }
    }
    ASSERT_TRUE(digits::Paint(*digits::Find("wepstatus", 384, 512), texture, 2));
    EXPECT_EQ(texture.format, gfx::TextureFormat::Rgba8);
    EXPECT_EQ(texture.scale, 2u);
    ASSERT_EQ(texture.levels.size(), 2u);
    EXPECT_EQ(texture.levels[0].size(), static_cast<std::size_t>(768) * 1024 * 4);
    EXPECT_EQ(texture.levels[1].size(), static_cast<std::size_t>(384) * 512 * 4);
    // The 5's fill in the palette's colour.
    bool found = false;
    for (int y = 0; y < 24 && !found; y++) {
        for (int x = 0; x < 24 && !found; x++) {
            const std::uint8_t *p = At(texture, (212 + 5 * 12) * 2 + x, 500 * 2 + y);
            found = p[3] == 255 && p[0] == 0xE6 && p[1] == 0xDC && p[2] == 0xB4;
        }
    }
    EXPECT_TRUE(found);
}

TEST(DigitSheets, AShortPictureIsLeft) {
    PortDecodedTexture texture = Sheet(640, 224);
    texture.levels[0].resize(100);
    EXPECT_FALSE(digits::Paint(*digits::Find("stayframe", 640, 224), texture, 4));
    EXPECT_EQ(texture.scale, 1u);
}

} // namespace dc::test
