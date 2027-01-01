#pragma once

#include <optional>

/**
 * A script's transition (game.world.transition): a jump to a place the world map offers, asked while the player walks freely in a town
 * and made at the town's next frame of walking as the Move menu makes one (docs/SCRIPTING.md).
 */
namespace dc::world {

/**
 * The world map's map for a town (world/ids.hpp's numbers: Norune 0 to Yellow Drops 4) or a dungeon (0 to 6), as its places hold
 * them (MenuGrobalMapNoTbl): the towns' own numbers, the dungeons' from 200, the Demon Shaft's its field (s50, 60); -1 for Dark Heaven
 * Castle, which isn't on it, or a number that's no town or dungeon.
 */
int TransitionMap(bool dungeon, int number);

/**
 * Asks for a jump to map (one the world map offers now, checked by the caller) at the town's next frame of walking; a later ask
 * replaces it.
 */
void AskTransition(int map);

/**
 * The town's frame of walking: the map a script asked for since the last one, forgotten as it's taken, or none. One asked and not
 * taken at the next frame (the player no longer walking freely) is never taken.
 */
std::optional<int> TakeAskedTransition();

/** A transition asked and not yet taken, forgotten: a scene left, the game moving to another map. */
void ForgetTransition();

} // namespace dc::world
