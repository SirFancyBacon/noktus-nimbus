#pragma once

// Motions from datapacks (docs/STANDARD_MOTIONS.md, "From packs"): a pack's model as export-model wrote it, its clips edited in a tool, back
// into the game's motion. Each clip of the pack's file named as one of the model's actions is compared with the clip export-model makes
// from the game's motion (the same AnimationClip, from the bundle's `.clips.json`), channel by channel at every frame of the action; a
// frame whose channels all agree keeps the game's keys word for word, and one that doesn't gets a key at every frame of the action from the
// pack's pose, split back into the game's scale after rotation. Only frames' rotation, scale and translation: a clip's morph weights
// (shape keys), and the game's channels glTF has no clip for, stay the game's.

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

// The game and the converter pass json to each other here, each built with its own copy (the top CMakeLists.txt's, third_party/nlohmann):
// the two have to be the same version, or the game won't link, or links with a different layout of these types.
static_assert(NLOHMANN_JSON_VERSION_MAJOR == 3 && NLOHMANN_JSON_VERSION_MINOR == 12 && NLOHMANN_JSON_VERSION_PATCH == 0,
              "nlohmann/json must be 3.12.0, as third_party/nlohmann and the top CMakeLists.txt have it");

#include "gltf_builder.hpp"
#include "model_math.hpp"
#include "standard_motion.hpp"

namespace noktus::convert {

/** One of a model's clips of a motion, as the bundle's `.clips.json` holds it, and the name export-model gave it in the model's file. */
struct PackClip {
    std::string   exported; /**< Its animation's name in the model's file ("walk", its "@<scene>" taken off). */
    std::string   name;     /**< As `.clips.json` names it. */
    std::uint64_t start = 0;
    std::uint64_t end = 0;
    bool          morphs = true;
};

/** The model the clips are on, as the bundle has it. */
struct PackClipModel {
    nlohmann::json nodes;       /**< The bundle's nodes (its glTF's "nodes"), which the clips are made on. */
    nlohmann::json state;       /**< The bundle's clip state (`.clips.json`'s "state"). */
    std::size_t    node_offset = 0;
    /** Each of the model's frames at rest, as the game holds it (its local matrix), which a channel the motion lacks rests at. */
    std::vector<Matrix> rest;
};

/** What a pack's model file did to a motion. */
struct PackMotionEdit {
    std::optional<MotionWords> words; /**< The motion with the pack's edits; none where the file changes nothing in it, or can't be read. */
    std::vector<std::string>   edited; /**< "<action>: <frame name> <rotation|scale|translation>...", one line a frame an action edits. */
    std::vector<std::string>   said;  /**< What in the file isn't used, and why. */
};

/** One of a bundle's models whose motions make clips, as export-model writes it. */
struct PackClipSet {
    std::size_t                                   scene = 0; /**< Its scene in the bundle. */
    std::string                                   path;  /**< Where export-model writes it, without ".glb" (`chara/c01d/c01d`). */
    PackClipModel                                 model;
    std::map<std::string, std::vector<PackClip>> clips; /**< Its clips by motion (its source, as models.json names it). */
};

/**
 * The models of the bundle at `bundle` (its glTF's JSON `gltf`, its document `sidecar`, its `.clips.json` `clips`) with clips, each with
 * where export-model writes it and its clips named as the file has them.
 */
std::vector<PackClipSet> BundleClips(std::string_view bundle, const nlohmann::json &gltf, const nlohmann::json &sidecar, const nlohmann::json &clips);

/** The most a pack's model file and the buffers it reads may hold together. */
inline constexpr std::uint64_t kMostPackBytes = 256ull << 20;

/** Reads another file a `.gltf` names, by its path from the data's root (from the `.gltf`'s own pack): its bytes, or none. */
using PackNeighbour = std::function<std::optional<std::vector<std::uint8_t>>(const std::string &path)>;

/**
 * A pack's model file, `name` its path from the data's root: a `.glb` (its JSON and binary chunk), or a `.gltf` whose buffers are files
 * beside it in its own pack (their URIs percent-decoded and taken from its folder, never above the data's root) or written into it
 * (`data:` URIs, base64). None, with `why`, for anything it can't read whole: a chunk past the file, JSON that isn't, a buffer it can't
 * find, more than kMostPackBytes in all. Never throws for what's in the file.
 */
std::optional<GltfDocument> ReadPackGltf(std::span<const std::uint8_t> bytes, std::string_view name, const PackNeighbour &neighbour, std::string &why);

/** A motion's words as channels, as the model stage reads a motion file (a lane that isn't a number reads 0, its key keeping its words). */
std::vector<MotionChannel> ChannelsOfWords(const MotionWords &words, const std::string &alias);

/**
 * The motion `alias` (its words `motion`) as the pack's model file `pack` makes it: `clips` are the model's clips of this motion. A file
 * that can't be read whole (an accessor past its buffer, a sampler of another kind) changes nothing, and `said` says why.
 */
PackMotionEdit ApplyPackClips(const std::string &alias, const MotionWords &motion, const PackClipModel &model, std::span<const PackClip> clips,
                              const GltfDocument &pack);

} // namespace noktus::convert
