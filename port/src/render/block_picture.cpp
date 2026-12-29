#include "render/block_picture.hpp"

// bcdec (third_party/bcdec), its functions kept to this file.
#define BCDEC_STATIC
#define BCDEC_IMPLEMENTATION
#include <bcdec.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

namespace dc::render {

std::size_t BlockPictureSmallLevel(const BlockPicture &picture, std::uint32_t most) {
    std::size_t level = 0;
    while (level + 1 < picture.levels.size() && std::max(picture.width >> level, picture.height >> level) > most) {
        level++;
    }
    return level;
}

std::vector<std::uint8_t> BlockPictureRgba(const BlockPicture &picture, std::size_t level) {
    const std::uint32_t       width = std::max(picture.width >> level, 1u);
    const std::uint32_t       height = std::max(picture.height >> level, 1u);
    std::vector<std::uint8_t> rgba(static_cast<std::size_t>(width) * height * 4, 0);
    if (level >= picture.levels.size()) {
        return rgba;
    }
    const std::vector<std::uint8_t> &blocks = picture.levels[level];
    const std::uint32_t              across = (width + 3) / 4;
    const std::uint32_t              down = (height + 3) / 4;
    if (blocks.size() < static_cast<std::size_t>(across) * down * 16) {
        return rgba;
    }
    for (std::uint32_t by = 0; by < down; by++) {
        for (std::uint32_t bx = 0; bx < across; bx++) {
            const std::uint8_t          *block = blocks.data() + (static_cast<std::size_t>(by) * across + bx) * 16;
            std::array<std::uint8_t, 64> texels{};
            if (picture.format == BlockPicture::Format::Bc7) {
                bcdec_bc7(block, texels.data(), 16);
            } else {
                std::array<std::uint8_t, 32> pairs{};
                bcdec_bc5(block, pairs.data(), 8);
                for (int i = 0; i < 16; i++) {
                    const float x = pairs[i * 2] / 127.5f - 1.0f;
                    const float y = pairs[i * 2 + 1] / 127.5f - 1.0f;
                    const float z = std::sqrt(std::max(0.0f, 1.0f - x * x - y * y));
                    texels[i * 4] = pairs[i * 2];
                    texels[i * 4 + 1] = pairs[i * 2 + 1];
                    texels[i * 4 + 2] = static_cast<std::uint8_t>(std::lround((z + 1.0f) * 127.5f));
                    texels[i * 4 + 3] = 255;
                }
            }
            for (std::uint32_t i = 0; i < 16; i++) {
                const std::uint32_t x = bx * 4 + i % 4;
                const std::uint32_t y = by * 4 + i / 4;
                if (x < width && y < height) {
                    std::memcpy(rgba.data() + (static_cast<std::size_t>(y) * width + x) * 4, texels.data() + i * 4, 4);
                }
            }
        }
    }
    return rgba;
}

} // namespace dc::render
