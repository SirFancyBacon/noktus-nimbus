#pragma once

#include <cstdint>
#include <span>

namespace dc::render {
struct Draw3DVisual;
}

namespace dc::game {

/** A run of a visual's vertices drawn with one texture (its handle, or -1). */
struct VisualTextureRun {
    uint32_t first_vertex;
    uint32_t count;
    int      texture;
};

/**
 * What the game does to every visual it builds before it's drawn (visualvu1.cpp): a texture spanned edge to edge where its coordinates stop
 * a texel short of them (the sky dome's joints), Matataki's ground in world coordinates, and, with `ground`, Wise Owl Forest's ground
 * transitions and borders, strips added over the ground. A pack's model (game/pack_model_draw.hpp) is finished so too, or its map pieces
 * lose them and draw otherwise than the game's own; `ground` only where vertices may be added (not a skinned or carried mesh's, whose
 * weights go with its vertices).
 */
void FinishVisualAsGame(render::Draw3DVisual &visual, std::span<const VisualTextureRun> runs, bool ground);

} // namespace dc::game
