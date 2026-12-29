#pragma once

#include <array>
#include <cstddef>
#include <functional>
#include <memory>
#include <string_view>
#include <vector>

// Markers in a pack's model: empty nodes that name no frame of the game's model (and so draw nothing, data::pack_models::NamedFrames), placed
// by the model's maker to say where something is on it, such as a door's handle (`door_handle`, game/hand_ik). Read from the pack's model a
// loaded model was drawn with, each under its nearest ancestor that is one of the game's frames, as that frame stands now.
// docs/MODEL_FRAMEWORK.md, "Markers".

namespace dc::data::pack_models {
struct Model;
struct Node;
} // namespace dc::data::pack_models

namespace dc::game {
class CFrameVu1;
} // namespace dc::game

namespace dc::game::model_markers {

using Vec3 = std::array<float, 3>;

/** Notes the pack's model a model loaded as `frames` (its root, as LoadMDSFile makes it) was drawn with; null where none. */
void Note(const CFrameVu1 *frames, std::shared_ptr<const data::pack_models::Model> model);

/** Notes `copy` (CopyFrameVu1's) as drawn with whatever `source` was: a part placed again shares its model. */
void NoteCopy(const CFrameVu1 *copy, const CFrameVu1 *source);

/**
 * Where the markers named `name` stand in the world, in the pack's model the model at `frames` was drawn with: each under the frame of the
 * game's model its nearest such ancestor names, found by name in the model's tree (a copy's frames lie in another order); none where it
 * was drawn with none, or has none of them.
 */
std::vector<Vec3> Places(const CFrameVu1 *frames, std::string_view name);

/**
 * The same, worked out: `model`'s markers named `name`, empty nodes named so (anything after the name but `.N` or `_N` makes another name;
 * a node with a mesh is no marker), each placed by `frame_world` (the world matrix, column by column, of the game's frame its nearest
 * ancestor naming one names; false where the model has none) times the nodes' own matrices down to it (for tests).
 */
std::vector<Vec3> PlacesIn(const data::pack_models::Model &model, std::string_view name,
                           const std::function<bool(const data::pack_models::Node &frame, std::array<float, 16> &world)> &frame_world);

} // namespace dc::game::model_markers
