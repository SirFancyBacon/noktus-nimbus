#pragma once

// Standard motions (docs/STANDARD_MOTIONS.md): a motion file's every channel and key, its whole timeline, as one standard glTF 2.0 binary
// (.glb), from which the game's key lists come back word for word (port/src/data/standard_motions.hpp reads it).
//
// Rotation, scale and translation channels are glTF animation channels on nodes named "frame_<n>": key times the frame / 30 seconds,
// LINEAR as the game interpolates them (QuatSlerp, sceVu0InterVectorXYZ), rotations ordered as glTF orders a quaternion (-v1, -v2, -v3, v0)
// and not normalised, as the game reads them (the PAL disc's are unit within 7e-7, measured 2026-12-05). What glTF has no channel for in a file of its own
// (cameras, materials, visibility, vertices, a .mot's weights) and any channel glTF can't hold exactly keeps the game's words in buffer views
// that the document's "extras" name, with every channel's row and every key's three words after its frame.

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "bytes.hpp"

namespace noktus::convert {

/** The motion whose records are `words` (MotionRecords: `channels` rows of four words, then every key's eight words) as a .glb. */
Bytes MotionGlb(std::span<const std::uint32_t> words, std::size_t channels);

/**
 * A bind pose (a .bbp: each frame's matrix at rest, sixteen words) as a .glb: the matrices a MAT4 float accessor that
 * `extras.dark_cloud_bind_pose` (version 1) names, so a standard reader takes it and the game reads its words back exactly.
 */
Bytes BindPoseGlb(std::span<const std::uint32_t> words);

/** Where it lies in the data: "motions/<FNV-1a of its words>-<how many>.glb", so a motion the disc holds in several files is one file. A
 *  weights file and a bind pose are named the same way. */
std::string MotionGlbPath(std::span<const std::uint32_t> words);

/** Whether `path` is named as MotionGlbPath names a motion's file: the converter removes only those it no longer writes. */
bool IsMotionGlbPath(std::string_view path);

/** A motion's words as the game's records hold them: each channel's frame, target, type and key count; every channel's keys, in order, eight
 *  words each (Mot_Key). */
struct MotionWords {
    std::vector<std::array<std::uint32_t, 4>> channels;
    std::vector<std::array<std::uint32_t, 8>> keys;
};

/**
 * The words a motion's .glb holds, as MotionGlb wrote them; none, with the reason in `why`, where it isn't one this writes or doesn't hold
 * whole lists. Every index and range is checked, so a damaged or crafted file is refused, never read past.
 */
std::optional<MotionWords> ReadMotionGlb(std::span<const std::uint8_t> glb, std::string *why = nullptr);

/** A bind pose's words (sixteen a matrix) as BindPoseGlb wrote them; none, with the reason in `why`, where it isn't one or isn't whole. */
std::optional<std::vector<std::uint32_t>> ReadBindPoseGlb(std::span<const std::uint8_t> glb, std::string *why = nullptr);

} // namespace noktus::convert
