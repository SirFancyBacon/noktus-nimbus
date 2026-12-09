#pragma once

/**
 * @file
 * Plants swaying in the wind (Noktus's MeshDraw::sway): a draw says how it sways (Scope), in its own object's space, and Noktus bends it by the
 * scene's wind and its gusts where it stands, its shadow with it. docs/VEGETATION.md, "Swaying".
 */

#include <array>
#include <optional>

namespace dc::render::sway {

/** How a draw sways, in its object: where from (nothing at or below base's height, +y up), how tall above that, how far its top goes along
 *  the wind at the strongest and how much it flutters, each a share of its height. */
struct Shape {
    std::array<float, 3> base{};
    float                height = 0.0f;
    float                bend = 0.0f;
    float                flutter = 0.0f;
    bool                 leaves = false; /**< Its leaves are strips radiating from its y axis, each moving of itself (Noktus's Sway::leaves). */
    int                  strand_cells = 0; /**< A strand's leaves, each moving along its normal, its picture of this many cells each way (Noktus's Sway::strand_cells); 0, not. */
};

/** Whether plants sway at all: never with DC_SWAY=0, for comparing. */
bool On();

/** Around a draw: how it sways, or none. Restored after. */
class Scope {
public:
    explicit Scope(const std::optional<Shape> &shape);
    ~Scope();
    Scope(const Scope &) = delete;
    Scope &operator=(const Scope &) = delete;

private:
    std::optional<Shape> previous;
};

/** How the draw being made sways (Scope), with swaying on. */
std::optional<Shape> Wanted();

} // namespace dc::render::sway
