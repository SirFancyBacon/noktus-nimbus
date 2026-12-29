#pragma once

/**
 * @file
 * Models from datapacks (Chronicle roadmap/PACK_MODELS.md, phase 5): a pack replaces one of the game's models with a standard glTF at the
 * path export-model writes it (`chara/c01d/c01d.glb` for Toan). This part says which model is loading and where a pack's would lie.
 */

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "data/model_meshes.hpp"
#include "noktus/map_motion.hpp"
#include "platform/vfs.hpp"
#include "render/block_picture.hpp"

namespace dc::data::pack_models {

/** A model as the published data has it. */
struct Identity {
    std::string              bundle; /**< Its bundle's glTF, from the data's root ("chara/c01d.gltf"). */
    std::size_t              scene = 0;
    std::string              path;   /**< Where export-model writes it and a pack holds its replacement, without ".glb" ("chara/c01d/c01d"). */
    /** Every model with its very bytes (a character's copy in a dungeon's pack): a pack's model at any of their paths replaces it, `path`
     *  first. */
    std::vector<std::string> paths;
    std::string              file;   /**< A custom item's model: the very file its document names, in place of `paths` with either extension. */
};

/**
 * The model whose MDS is at `mds` (in memory as the game loaded it, before anything in it is changed), by its bytes (models.json's
 * "model_key"): `size` of them where known, else as far as its frames and meshes say. None when the data doesn't know it, or no pack holds
 * a model at all (then nothing is read), unless `always` (for tests).
 */
std::optional<Identity> Identify(const void *mds, std::size_t size = 0, bool always = false);

/**
 * The model the data has under `alias` (models.json's source, as a scene's document was found by it), by that source's "model_key": route C
 * (C8) knows a model by its name, not its bytes. As Identify otherwise.
 */
std::optional<Identity> IdentifyNamed(std::string_view alias, bool always = false);

/** A 4x4 transform, column by column, as glTF keeps it (and the game's matrices lie in memory). */
using Matrix = std::array<float, 16>;

/** a times b (b applied first), and an inverse, none for a singular one: the converter's (model_math.hpp), for the game's side. */
Matrix                Multiply(const Matrix &a, const Matrix &b);
std::optional<Matrix> Inverse(const Matrix &m);

/** A node of a pack's model: its name before any "__" codes, its parent, its place at rest, and the model's frame of that name. */
struct Node {
    std::string                name;
    int                        parent = -1;
    Matrix                     local{};
    std::optional<std::size_t> frame;
};

/** One primitive's triangles and what its vertices carry. */
struct Primitive {
    std::vector<std::array<float, 3>>         positions;
    std::vector<std::array<float, 3>>         normals;
    std::vector<std::array<float, 2>>         uvs;      /**< glTF's, v down the picture; zeros where it has none. */
    std::vector<std::array<float, 4>>         colours;  /**< Empty where it has none: white. */
    std::vector<std::array<std::uint16_t, 8>> joints;   /**< Skinned: the skin's joints moving each vertex, by weight. */
    std::vector<std::array<float, 8>>         weights;
    std::vector<float>                        occlusion; /**< `_OCCLUSION`, as export-model keeps it from the model stage (1 open); empty without. */
    std::vector<std::uint32_t>                indices;  /**< Triangles. */
    std::optional<std::size_t>                material;
};

/** A mesh on a node, skinned or carried by it. */
struct Mesh {
    std::size_t                node = 0;
    std::optional<std::size_t> skin;
    std::vector<Primitive>     primitives;
    /**
     * Skinned, and bound at the game's rest (its node's extras `"game_rest": true`): its vertices lie in its node's space, as a rigid mesh's do,
     * and its joints are bound where the game's frames rest, whatever the file's inverse binds say (game::pack_model_draw::BindAtGameRest).
     */
    bool                       game_rest = false;
};

/** A skin: each joint the model's frame it is, and its inverse bind. */
struct Skin {
    std::vector<std::size_t> frames;
    std::vector<Matrix>      inverse_binds;
};

/** A picture: the game's texture of that name, kept with its animation and any texture pack over it, or the pack's own pixels. */
struct Picture {
    std::optional<std::string> game_texture;
    std::uint32_t               width = 0;
    std::uint32_t               height = 0;
    std::vector<std::uint8_t>   rgba;   /**< Empty where it's held compressed. */
    /** Held compressed for the GPU (a KTX2 of BC7 or BC5 blocks, noktus-convert compress-pack), every level; null where it's RGBA. */
    std::shared_ptr<const render::BlockPicture> blocks;
    std::string                 path; /**< Its file's path from the data's root, where it's a file beside the model; empty where it's within it. */
};

struct Material {
    model_meshes::Look         look;
    std::array<float, 4>       colour{1.0f, 1.0f, 1.0f, 1.0f}; /**< Its base colour factor. */
    std::optional<std::size_t> picture;                         /**< Its base colour's. */
    std::optional<std::size_t> normal;                          /**< Its normal map's (glTF's: green up the picture). */
    float                      normal_scale = 1.0f;             /**< glTF's normal texture scale: how far its tilt goes. */
    std::optional<std::size_t> occlusion;                       /**< Its occlusion map's (red). */
    std::optional<std::size_t> roughness;                       /**< Its metallic-roughness map's (green its roughness, blue how much of it is metal). */
    float                      roughness_factor = 1.0f;         /**< glTF's roughness factor, times the map's green. */
    float                      metal_factor = 0.0f;             /**< glTF's metallic factor (1 where the file leaves it out), times the map's blue. */
    /** Light of its own from a map (glTF's emissive texture) or all over it (its factor alone), where that isn't the surface glowing with its own picture. */
    bool                       glows = false;
    std::optional<std::size_t> emissive;
    std::array<float, 3>       emissive_colour{}; /**< Its factor, linear, times its strength. */
    /**
     * Where its map lies on the uvs (glTF's KHR_texture_transform on its emissive texture) and, where the file's animations move them
     * (KHR_animation_pointer: its emissive texture's transform, its emissive factor or strength), how they move, each animation repeating after
     * its last key. None where it has neither.
     */
    std::shared_ptr<const noktus::MapMotion> emissive_motion;
    /** Mixed over what's behind by its alpha (glTF's alphaMode BLEND), whatever its look draws it as: with a finish, glass. */
    bool                       blended = false;
};

/** A pack's model, read and checked against the model it replaces. */
struct Model {
    std::string           file; /**< Which pack's file, for the log. */
    std::vector<Node>     nodes;
    std::vector<Mesh>     meshes;
    std::vector<Skin>     skins;
    std::vector<Picture>  pictures;
    std::vector<Material> materials;
};

/** Reads another file a `.gltf` names (a buffer, a picture) by its path from the data's root; false if it can't. */
using Neighbour = std::function<bool(std::string_view path, std::vector<std::uint8_t> &bytes)>;

/**
 * Reads a pack's model at `path` (from the data's root, `.glb` or `.gltf`) against the frames of the model it replaces (their names as the
 * MDS has them, codes and all), checking it: a glTF it can read, triangles only; every joint a frame of the model (by its name before "__",
 * ASCII case ignored); at most 8 joints a vertex; pictures it can read, at most 4096 a side; at most a million vertices. Null with `why`
 * said when any fails.
 */
std::shared_ptr<const Model> Read(std::span<const std::uint8_t> file, std::string_view path, std::span<const std::string> frames,
                                  const Neighbour &neighbour, std::string &why);

/**
 * A pack's model for the model `identity` names, read from the highest-priority pack holding one at any of its paths, once while the
 * packs and the data stay as they are; null if none does, or it fails its checks (the log says which file and why, once).
 */
std::shared_ptr<const Model> Find(const Identity &identity, std::span<const std::string> frames);

/**
 * Which of the game's model's `frames` frames a pack's model names: those a node of it is, with a mesh or without. A pack's model
 * replaces only the frames it names (a node without a mesh names its frame to draw nothing there); every other frame keeps the game's
 * own mesh, so a pack's house needn't hold the ground it stands on (the owner's, 2026-12-25).
 */
std::vector<bool> NamedFrames(const Model &model, std::size_t frames);

/**
 * Whether a frame with a mesh is the pack's to draw: one the pack's model names, one that carries the pack's meshes (the model's
 * first frame with a mesh carries those that sit on no frame), or any at all where the pack's model stands for the `whole` model.
 */
constexpr bool ReplacesFrame(bool named, bool carries, bool whole) { return whole || named || carries; }

/** A model a pack holds a file for: its bundle and scene, and the file (the highest-priority pack's at any path of its bytes, as Find reads). */
struct Packed {
    std::string bundle;
    std::size_t scene = 0;
    vfs::Ref    file;
    std::string key; /**< Its bytes' key (models.json's "model_key"), which its copies share. */
};

/** Every model a pack holds a file for, whose motions the file's clips may change (data/pack_motions.hpp); none while no pack holds a model. */
std::vector<Packed> PackedModels();

/** The key of the model the data has under `source` (models.json's "model_key"); none while no pack holds a model, or for an unknown one. */
std::optional<std::string> KeyOf(std::string_view source);

/** Forgets what was read, for when the data or the packs change. */
void Reset();

/**
 * While it lives, the models the game loads on this thread (not their shadows) are drawn as a custom item's own model, a pack's glTF at
 * `path` (from the data's root, `.glb` or `.gltf`; empty for none, the game's own), on the frames of the model loaded underneath, its
 * base's (docs/ITEM_FRAMEWORK.md, "Custom models"). Nested ones stand for their time.
 */
class ItemModel {
public:
    explicit ItemModel(std::string path);
    ~ItemModel();
    ItemModel(const ItemModel &) = delete;
    ItemModel &operator=(const ItemModel &) = delete;
};

/** The custom item model the loads in progress take (ItemModel), as the identity pack models are found by; none outside one. */
std::optional<Identity> ScopedItemModel();

} // namespace dc::data::pack_models
