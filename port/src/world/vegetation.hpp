#pragma once

/**
 * @file
 * The vegetation document (gameplay/visuals/vegetation.json, docs/VEGETATION.md): which of the game's cutout pictures are what plants, and the
 * generated models drawn in their place (game/crowns.hpp). The game ships none: the Generated Vegetation pack holds it.
 */

namespace dc::world::vegetation {

/** Reads the document (a pack's, else the data's), handing its rules on; with none, the game's plants as it drew them. */
void Load();

} // namespace dc::world::vegetation
