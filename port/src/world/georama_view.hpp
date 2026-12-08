#pragma once

/**
 * @file
 * Whether the town is seen from Georama's view (building it from above, or its menus) rather than walked through: what's drawn for the
 * player walking round (the ground grass, generated crowns at their nearest) can be lighter there.
 */

namespace dc::world {

/** In a town, in Georama or one of its menus. */
bool InGeorama();

} // namespace dc::world
