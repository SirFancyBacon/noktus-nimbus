#pragma once

/**
 * @file
 * Models from datapacks, drawn (Chronicle roadmap/PACK_MODELS.md, phase 5): a model whose pack replaces it draws the pack's meshes in its
 * frames' places. A mesh on a node named as a frame with a mesh of its own draws as that frame does, shown and hidden with it; every other
 * mesh draws with the model's first mesh frame, skinned to the frames it names (a rigid one carried wholly by the frame nearest above it).
 * Skins are posed from the frames the game's motions move: each joint the drawing frame's world inverted, times the joint frame's world,
 * Noktus applying the pack's inverse binds. The game's own frames, motions, collision and shadow models stay as they are.
 */

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "data/pack_models.hpp"
#include "render/texture_registry.hpp"

namespace dc::render {
struct Draw3DReplacement;
} // namespace dc::render

namespace dc::game {

class CFrameVu1;

namespace pack_model_draw {

/**
 * Gives a model's frames its pack's model to draw in their place, if a pack holds one: `identity` worked out from the MDS before the
 * frames were made, `names` the MDS's own frame names, `blocks` each frame's built blocks (none for a frame without a mesh, or skipped),
 * `rest` each frame's place at rest in the model, as the MDS holds them (for meshes bound at the game's rest, BindAtGameRest).
 * The pack's model replaces only the frames it names (data::pack_models::ReplacesFrame); `whole` makes every frame with a mesh its
 * own, named or not, as a custom item's model is on whatever model it's drawn in place of.
 */
void Attach(const data::pack_models::Identity &identity, CFrameVu1 *frames, std::span<const std::string> names,
            std::span<const std::vector<const void *>> blocks, std::span<const data::pack_models::Matrix> rest, bool whole = false);

/** A skinned mesh bound at the game's rest: where its vertices go in the model, and each of its skin's joints' inverse bind there. */
struct GameRestBind {
    data::pack_models::Matrix              place{};
    std::vector<data::pack_models::Matrix> inverse_binds;
};

/**
 * A skinned mesh of the pack's bound where the game's frames rest (data::pack_models::Mesh::game_rest), so a pack names its joints and weighs
 * its vertices without knowing where the game's frames lie. Its vertices are in its node's space, as a rigid mesh's are: on a frame, the
 * frame's; on a node of the pack's own, where that node stands from the frame nearest above it (from the model's first frame where none
 * is, as a carried mesh's are). `place`
 * takes them into the model's space as the game's frames rest; each joint's inverse bind is its frame's place at rest (`game_rest`, by frame)
 * inverted, as glTF's are. None where the mesh isn't skinned or a frame it needs has no place at rest.
 */
std::optional<GameRestBind> BindAtGameRest(const data::pack_models::Model &model, const data::pack_models::Mesh &mesh,
                                           std::span<const data::pack_models::Matrix> game_rest);

/** A normal turned as the surface a matrix places turns, given the matrix inverted: by its transpose, so shear and uneven scale don't lean it. */
std::array<float, 3> TurnNormal(const data::pack_models::Matrix &inverse, const std::array<float, 3> &n);

/**
 * A material's maps as Noktus reads them, whichever way its glTF has them: each a file beside the model or within it, its occlusion, roughness and
 * metal in one picture, two or none (its factors alone), its light of its own from a map or a colour. None for a plain matte one, lit as the game's
 * models are.
 */
std::optional<render::PortSurfaceMaps> MapsOf(const data::pack_models::Model &model, const data::pack_models::Material &material);

/** Multiplies a picture (RGBA, in the display's encoding) by a linear colour, as glTF's base colour factor is. */
void Colour(std::vector<std::uint8_t> &rgba, const std::array<float, 4> &colour);

/**
 * An order of a skin's joints in which each comes after its parent (`parents`: each joint's parent among them, -1 for none), as the renderer
 * takes them: a glTF skin may list them in any order. A list already so is kept as it is; another is ordered by how deep each lies.
 */
std::vector<std::size_t> ParentFirst(std::span<const std::int32_t> parents);

/**
 * A pack's meshes on a frame something else draws in its place (cloth, M3 part 3), as a frame's visual's block finds them: the pack's
 * drawing of the frame (`drawing`, which keeps the rest alive and draws the meshes given the frame's world matrix), and where they're one
 * mesh of one primitive, unskinned (`lone`), its vertices in the frame's space and its picture. None where the frame has no pack mesh.
 */
struct FrameMesh {
    std::string                                       file;
    std::string                                       frame;
    bool                                              lone = false;
    bool                                              picture = false; /**< Its material has a picture (which may have failed to load). */
    std::span<const std::array<float, 3>>             positions;
    std::span<const std::array<float, 2>>             uvs;
    std::span<const std::uint32_t>                    indices;
    std::optional<std::string>                        game_texture; /**< The game's texture of that name, as export-model keeps it. */
    unsigned                                          own_texture = 0; /**< Else the pack's own picture, a texture key; 0 for none. */
    std::array<float, 4>                              colour{1.0f, 1.0f, 1.0f, 1.0f};
    std::shared_ptr<const render::Draw3DReplacement> drawing;
};
std::optional<FrameMesh> LoneMesh(const void *block);

/**
 * A model drawn on its own (generated vegetation, game/crowns.hpp), read with no frames: for each node name, its unskinned meshes on the nodes
 * so named, each where its node stands in the model at rest, drawn by that drawing at the matrix it's given (null where it has no such mesh);
 * all sharing one set of the model's pictures. Its materials' normal and occlusion maps are its base colour's surface detail.
 */
std::vector<std::shared_ptr<const render::Draw3DReplacement>> Standalone(std::shared_ptr<const data::pack_models::Model> model,
                                                                          std::span<const std::string> nodes);

/**
 * A mesh made at run time (generated vegetation's limbs, grown from a tree's own trunk) drawn as one of a Standalone model's: its primitive's
 * material one of that model's, sharing its pictures; drawn at the matrix it's given. With game_texture, in that texture of the game's (by
 * its name) in place of the material's picture, its uvs as the game draws them: a pack replacing the texture changes it too. Null for a
 * drawing not Standalone's, or an empty mesh.
 */
std::shared_ptr<const render::Draw3DReplacement> Extra(const std::shared_ptr<const render::Draw3DReplacement> &sibling,
                                                       data::pack_models::Primitive primitive, const std::optional<std::string> &game_texture = std::nullopt);

/** The box (low, high) of a model's unskinned meshes on the nodes named `node`, where they stand at rest; low above high where it has none. */
std::array<std::array<float, 3>, 2> PlacedBox(const data::pack_models::Model &model, std::string_view node);

} // namespace pack_model_draw

} // namespace dc::game
