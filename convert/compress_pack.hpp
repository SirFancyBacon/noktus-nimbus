#pragma once

// noktus-convert compress-pack: a datapack's model pictures compressed for the GPU ahead of time, so the game holds and draws them in about a
// quarter of the memory (docs/MODEL_FRAMEWORK.md, "Compressed pictures: the format"). Each glTF in the pack is read for the pictures its
// materials use and what for: colour and light of its own as BC7 (alpha kept), occlusion-roughness-metal as BC7, normal maps as BC5 (x and
// y, the shader working out z). Each picture's whole chain of levels is made from it as the game makes them today (colour weighted by alpha,
// as Noktus's mips.comp; maps and glows plain means, normals made unit again, as the host's HalveMap), then written as `<picture>.ktx2`
// beside the picture the glTF names, which the game reads in its place. A normal map's KTX2 holds its green down the picture, as the game
// draws normals, where glTF's points up it. A picture standing at a game texture's path (a texture a pack repaints, or its surface maps,
// docs/SURFACE_DETAIL.md) is compressed the same way, by its name: the colour as a colour, `_n` as a normal map already green down, `_o`
// as occlusion.

#include <cstddef>
#include <filesystem>
#include <optional>
#include <string_view>
#include <vector>

#include "bytes.hpp"
#include "ktx2.hpp"
#include "raw.hpp"

namespace noktus::convert {

/** What a picture is to the materials that use it, which picks its compression. */
enum class PictureKind : std::uint8_t {
    Colour, /**< A base colour: BC7, weighted for the eye, its levels weighted by alpha. */
    Glow,   /**< Light of its own (emissive): BC7, weighted for the eye, levels plain averages, as the game makes a glow map's. */
    Data,   /**< Occlusion, roughness and metal: BC7, every channel weighted alike, levels plain averages. */
    Normal, /**< A normal map: BC5, green turned down the picture, levels made unit again. */
    NormalDown, /**< A game texture's normal map (`_n`), its green already down the picture: BC5 as it is, levels made unit again. */
};

/** A picture's levels, RGBA8, from `picture` (level 0) down to one texel, as the game makes them for its kind. */
std::vector<Rgba8> PictureLevels(const Rgba8 &picture, PictureKind kind);

/** One level compressed for its kind: BC7 blocks, or BC5 for a normal map (whose green this turns down the picture first). */
Bytes CompressLevel(const Rgba8 &level, PictureKind kind);

/** A picture's KTX2: its whole chain of levels compressed for its kind. */
Bytes CompressPicture(const Rgba8 &picture, PictureKind kind);

struct CompressSummary {
    std::size_t models = 0;   /**< glTF files read. */
    std::size_t pictures = 0; /**< Pictures written as KTX2. */
    std::size_t kept = 0;     /**< Pictures left as they are: used two ways, held only as a KTX2, or unreadable (the report says which). */
};

/**
 * Whether `relative` (a path in a pack, `/` between folders) stands at a game texture's picture, as export-png names them:
 * `textures/.../<name>_img-<hex>_<n>.png`, or its surface maps with `_n` (normal) or `_o` (occlusion) after; the kind its name gives.
 */
std::optional<PictureKind> GameTextureKind(std::string_view relative);

/**
 * Compresses the pictures of every glTF under `pack`, and each picture at a game texture's path (GameTextureKind), writing each one's
 * KTX2 beside it.
 */
CompressSummary CompressPack(const std::filesystem::path &pack, const Report &report);

} // namespace noktus::convert
