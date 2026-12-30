#pragma once

namespace dc::game {
class CDngStatusData;
} // namespace dc::game

namespace dc::dungeon {

/**
 * The limit a dungeon's floor puts on the party when the player arrives on it (a ResLimitZone, -1 for
 * none): one of the floors its script always limits, or one the game rolled into status's
 * res_limit_zone_id when the game began, on a floor the script lets a rolled limit take. dungeon is 0-5,
 * floor counted from 0.
 */
int FloorLimit(const game::CDngStatusData &status, int dungeon, int floor);

/**
 * The message the dungeon's own message file (dunmsd00) tells a limit with on arrival, and in insert the
 * message its {insert1} names (the one character who may fight), -1 for none.
 */
int FloorLimitMessage(int limit, int &insert);

/**
 * Asks vanilla:dungeon.floor_limit (dungeon/hooks.hpp) for the floor starting, once, after the game has set its rolled limit and
 * before the floor is built (the script's _SET_RES_LIMMIT_ZONE): where a handler gives another limit than FloorLimit's, it's set now,
 * and _SET_LIMMIT_ZONE gives it in place of the script's fixed one (ScriptedFloorLimit). With no handler nothing changes.
 */
void AskFloorLimit(game::CDngStatusData &status);

/**
 * The limit the script's _SET_LIMMIT_ZONE sets: scripted, the script's own, unless a handler gave this floor another in place of that
 * fixed limit as it started.
 */
int ScriptedFloorLimit(const game::CDngStatusData &status, int scripted);

/**
 * FloorLimit as the floor select warns of it: with vanilla:dungeon.floor_limit's handlers, the limit they give, asked once a floor
 * after the select opens (ForgetShownLimits), not as each row is drawn.
 */
int ShownFloorLimit(const game::CDngStatusData &status, int dungeon, int floor);

/** Forgets what ShownFloorLimit asked, as the floor select opens. */
void ForgetShownLimits();

} // namespace dc::dungeon
