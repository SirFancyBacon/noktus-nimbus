// noktus-convert compress-pack (convert/compress_pack.hpp): pack pictures' levels made as the game makes them, compressed, and read back as
// the game reads them, close to what went in.

// bcdec, its functions kept to this file.
#define BCDEC_STATIC
#define BCDEC_IMPLEMENTATION
#include <bcdec.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

#include "compress_pack.hpp"
#include "ktx2.hpp"

namespace dc::test {

using noktus::convert::PictureKind;
using noktus::convert::Rgba8;

namespace {

Rgba8 Picture(std::uint32_t width, std::uint32_t height) {
    return {width, height, noktus::convert::Bytes(std::size_t(width) * height * 4, 0)};
}

unsigned char *At(Rgba8 &picture, std::uint32_t x, std::uint32_t y) { return &picture.rgba[(std::size_t(y) * picture.width + x) * 4]; }

} // namespace

// A colour picture's next level weighs each texel by its alpha, as Noktus's mips do: a clear texel's black never darkens a cutout's edge.
TEST(CompressPack, ColourLevelsAreWeightedByAlpha) {
    Rgba8 leaf = Picture(2, 2);
    for (std::uint32_t i = 0; i < 3; i++) {
        unsigned char *texel = At(leaf, i % 2, i / 2);
        texel[0] = 40, texel[1] = 200, texel[2] = 60, texel[3] = 255;
    }
    // The fourth clear and black.
    const std::vector<Rgba8> levels = noktus::convert::PictureLevels(leaf, PictureKind::Colour);
    ASSERT_EQ(levels.size(), 2u);
    const unsigned char *below = levels[1].rgba.data();
    EXPECT_EQ(below[0], 40);
    EXPECT_EQ(below[1], 200);
    EXPECT_EQ(below[2], 60);
    EXPECT_EQ(below[3], 191); // three quarters covered
}

// A normal map's next level is made unit again, and the levels go down to one texel, an odd size taking its edge texel again.
TEST(CompressPack, NormalLevelsStayUnitDownToOneTexel) {
    Rgba8 normal = Picture(5, 3);
    for (std::uint32_t y = 0; y < 3; y++) {
        for (std::uint32_t x = 0; x < 5; x++) {
            unsigned char *texel = At(normal, x, y);
            const bool     left = x < 2;
            texel[0] = left ? 218 : 37; // tilted hard one way, then the other
            texel[1] = 128, texel[2] = 218, texel[3] = 255;
        }
    }
    const std::vector<Rgba8> levels = noktus::convert::PictureLevels(normal, PictureKind::Normal);
    ASSERT_EQ(levels.size(), 3u); // 5 by 3, 2 by 1, 1 by 1
    EXPECT_EQ(levels[1].width, 2u);
    EXPECT_EQ(levels[1].height, 1u);
    EXPECT_EQ(levels.back().width, 1u);
    for (const Rgba8 &level : levels) {
        for (std::size_t i = 0; i < level.rgba.size(); i += 4) {
            float length = 0.0f;
            for (int c = 0; c < 3; c++) {
                const float v = level.rgba[i + c] / 127.5f - 1.0f;
                length += v * v;
            }
            EXPECT_NEAR(std::sqrt(length), 1.0f, 0.02f);
        }
    }
}

// A picture compressed and read back as the game reads it: every level there, BC7 colour within a few levels of what went in, a BC5 normal
// map's green turned down the picture.
TEST(CompressPack, PicturesReadBackCloseToWhatWentIn) {
    Rgba8 colour = Picture(64, 32);
    Rgba8 normal = Picture(64, 32);
    for (std::uint32_t y = 0; y < 32; y++) {
        for (std::uint32_t x = 0; x < 64; x++) {
            unsigned char *c = At(colour, x, y);
            c[0] = static_cast<unsigned char>(x * 4), c[1] = static_cast<unsigned char>(y * 8), c[2] = 90, c[3] = 255;
            unsigned char *n = At(normal, x, y);
            n[0] = static_cast<unsigned char>(118 + x / 8), n[1] = 160, n[2] = 230, n[3] = 255; // green up the picture, glTF's
        }
    }
    for (const bool is_normal : {false, true}) {
        const noktus::convert::Bytes file =
            noktus::convert::CompressPicture(is_normal ? normal : colour, is_normal ? PictureKind::Normal : PictureKind::Colour);
        std::uint32_t                          width = 0;
        std::uint32_t                          height = 0;
        std::uint32_t                          format = 0;
        std::vector<std::vector<std::uint8_t>> levels;
        std::string                            why;
        ASSERT_TRUE(dcdata::ktx2::DecodeBlockLevels(file, width, height, format, levels, &why)) << why;
        EXPECT_EQ(width, 64u);
        EXPECT_EQ(height, 32u);
        EXPECT_EQ(levels.size(), 7u); // 64 by 32 down to 1 by 1
        EXPECT_EQ(format, is_normal ? dcdata::ktx2::kBc5Unorm : dcdata::ktx2::kBc7Unorm);
        int worst = 0;
        for (std::uint32_t by = 0; by < 8; by++) {
            for (std::uint32_t bx = 0; bx < 16; bx++) {
                const std::uint8_t *block = levels[0].data() + (std::size_t(by) * 16 + bx) * 16;
                std::uint8_t        texels[64] = {};
                if (is_normal) {
                    std::uint8_t pairs[32] = {};
                    bcdec_bc5(block, pairs, 8);
                    for (int i = 0; i < 16; i++) {
                        const unsigned char *source = At(normal, bx * 4 + i % 4, by * 4 + i / 4);
                        worst = std::max({worst, std::abs(pairs[i * 2] - source[0]), std::abs(pairs[i * 2 + 1] - (255 - source[1]))});
                    }
                } else {
                    bcdec_bc7(block, texels, 16);
                    for (int i = 0; i < 16; i++) {
                        const unsigned char *source = At(colour, bx * 4 + i % 4, by * 4 + i / 4);
                        for (int c = 0; c < 4; c++) {
                            worst = std::max(worst, std::abs(texels[i * 4 + c] - source[c]));
                        }
                    }
                }
            }
        }
        EXPECT_LE(worst, 6) << (is_normal ? "normal" : "colour");
    }
}

// A cutout's alpha, only clear and whole, comes back exactly clear and whole, its colour beside it as close as before: the game classes a
// cutout's draws by it.
TEST(CompressPack, ACutoutsAlphaStaysClearAndWhole) {
    Rgba8 leaf = Picture(32, 32);
    for (std::uint32_t y = 0; y < 32; y++) {
        for (std::uint32_t x = 0; x < 32; x++) {
            unsigned char *texel = At(leaf, x, y);
            const bool     inside = (x - 16) * (x - 16) + (y - 16) * (y - 16) < 120; // a disc's ragged edge across the blocks
            texel[0] = static_cast<unsigned char>(40 + x * 3), texel[1] = static_cast<unsigned char>(120 + y * 2), texel[2] = 30;
            texel[3] = inside ? 255 : 0;
        }
    }
    const noktus::convert::Bytes blocks = noktus::convert::CompressLevel(leaf, PictureKind::Colour);
    int                          wrong = 0;
    for (std::uint32_t by = 0; by < 8; by++) {
        for (std::uint32_t bx = 0; bx < 8; bx++) {
            std::uint8_t texels[64] = {};
            bcdec_bc7(blocks.data() + (std::size_t(by) * 8 + bx) * 16, texels, 16);
            for (int i = 0; i < 16; i++) {
                wrong += texels[i * 4 + 3] != At(leaf, bx * 4 + i % 4, by * 4 + i / 4)[3] ? 1 : 0;
            }
        }
    }
    EXPECT_EQ(wrong, 0);
}

} // namespace dc::test
