#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace dc::render {

/**
 * A picture compressed for the GPU, as a pack holds it (noktus-convert compress-pack): every level, level 0 `width` by `height`, each next
 * half as large (at least 1), rows of four-by-four blocks top first. BC7 (16 bytes a block: colour and alpha, or occlusion, roughness and
 * metal) or BC5 (16: a normal map's x and y, green down the picture as the game draws it). Held as it is, never unpacked but where pixels
 * must be worked on (BlockPictureRgba).
 */
struct BlockPicture {
    enum class Format : std::uint8_t {
        Bc5,
        Bc7
    };
    Format                                 format = Format::Bc7;
    std::uint32_t                          width = 0;
    std::uint32_t                          height = 0;
    std::vector<std::vector<std::uint8_t>> levels;
};

/** Level `level` unpacked to RGBA8 (BC5 into red and green, blue worked out as a normal's, alpha whole); its size is the level's. */
std::vector<std::uint8_t> BlockPictureRgba(const BlockPicture &picture, std::size_t level = 0);

/** The first level no larger than `most` a side (or the last), for what wants a picture's colours but not all of them: its index. */
std::size_t BlockPictureSmallLevel(const BlockPicture &picture, std::uint32_t most);

} // namespace dc::render
