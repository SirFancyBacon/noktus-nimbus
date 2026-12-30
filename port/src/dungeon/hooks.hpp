#pragma once

#include <optional>

#include "hooks/hooks.hpp"

/**
 * The dungeon framework's hooks (docs/HOOKS.md, "The hooks").
 */
namespace dc::dungeon {

/**
 * vanilla:dungeon.floor_generating: a random floor about to be built (CDungeonMap::buildRandomMap), after the game has drawn its
 * seed and before it seeds the random numbers with it.
 */
struct FloorGenerating {
    /** The dungeon, numbered as selectMapNo numbers them. */
    int dungeon = -1;
    /** The floor, counted from 1. */
    int floor = 0;
    /** The seed the floor is built from: what handlers change, 0 to 2,147,483,647. The game's is 0 to 21,474, or a seed a script
        kept (KeptSeed), up to 2,147,483,647. */
    int seed = 0;
};

hooks::Point<FloorGenerating> &FloorGeneratingHook();

/**
 * Runs the handlers on a floor about to be built and checks what they leave: the seed 0 to 2,147,483,647.
 */
void RunFloorGenerating(FloorGenerating &floor);

/**
 * vanilla:dungeon.floor_generated: a random floor and its back floor have been built (BtCleatRandomMap), each told once, the front
 * first. A notice: only after handlers hear it.
 */
struct FloorGenerated {
    int  dungeon = -1;
    int  floor = 0;     /**< Counted from 1. */
    bool back = false;  /**< The back floor; otherwise the floor itself. The declaration's side: front or back. */
    int  seed = 0;      /**< The seed the floor was built from (the back floor goes on from it). */
    int  rooms = 0;     /**< The rooms it has. */
    int  boxes = 0;     /**< Its treasure boxes. */
    int  atla = 0;      /**< Its Atla. */
    int  gate_key = -1; /**< The item that opens its gate; -1 none. */
};

hooks::Event<FloorGenerated> &FloorGeneratedHook();

void FloorWasGenerated(const FloorGenerated &floor);

/**
 * vanilla:dungeon.chest_fill: a treasure box the game has filled on a random floor (CDungeonMap::buildEventData), after all of its
 * draws (its size, its item, its trap, and the Map and Magical Crystal the floor's first two boxes are given) and before it's set
 * down. Handlers may change the item and the trap; the box's size follows the item, as the game's lists do: a weapon's is large,
 * the rest small, and only a large box has a trap.
 */
struct ChestFill {
    /** The dungeon, numbered as selectMapNo numbers them. */
    int dungeon = -1;
    /** The floor, counted from 1. */
    int floor = 0;
    /** On the back floor; otherwise the floor itself. The declaration's side: front or back. */
    bool back = false;
    /** The box's place among the floor's boxes, from 0. */
    int index = 0;
    /** The game's roll for its size, 0 to 100: 88 or more gives a large box, from the third box on. */
    float size_roll = -1.0f;
    /** A large box (a weapon's); otherwise small. The declaration's size: small or large. A rule's item changes it with the item,
        for the rules after it; the game works the size out again from the item handlers leave. */
    bool large = false;
    /** The Map or the Magical Crystal the game gives the floor's first two boxes; otherwise drawn from the list. The declaration's
        source: drawn or given. */
    bool given = false;
    /** The item in it: what handlers change (any item a pack has; never none, as a box is always filled). */
    int item = -1;
    /** Its trap: what handlers change, 0 none or the game's traps 1 to 5; a small box has none. */
    int trap = 0;
};

hooks::Point<ChestFill> &ChestFillHook();

/**
 * Runs the handlers on a filled box and checks what they leave: an item no pack has leaves the game's; the trap 0 to 5. The box's
 * size and whether it keeps the trap are the caller's to work out from the item.
 */
void RunChestFill(ChestFill &chest);

/**
 * vanilla:dungeon.floor_limit: the limit a dungeon floor puts on the party, asked once as the floor starts (the floor's script, at
 * _SET_RES_LIMMIT_ZONE), before the floor is built: the limit the game would leave it with, the script's fixed one for a floor it always
 * limits, else the one the game rolled when the game began (none on most floors). Handlers may give another, or none.
 */
struct FloorLimitAsk {
    /** The dungeon, numbered as selectMapNo numbers them (0 to 5: the Demon Shaft's floors are never limited, nor asked). */
    int dungeon = -1;
    /** The floor, counted from 1. */
    int floor = 0;
    /** The limit, a ResLimitZone (userstatus.hpp): -1 none, 0 to 5 that character alone, 10 no weapon change, 11 thirst. */
    int limit = -1;
    /** The script always limits this floor (its fixed limit); otherwise the game's roll. The declaration's source: fixed or rolled. */
    bool fixed = false;
};

hooks::Point<FloorLimitAsk> &FloorLimitHook();

/**
 * Runs the handlers on a floor's limit and gives what they leave, one of the game's limits (anything else leaves the game's).
 */
int RunFloorLimit(const FloorLimitAsk &ask);

/**
 * A seed a script kept (game.dungeons.set_seed): the next random floor built (each visit builds one anew; a story or boss floor isn't
 * random) is built from it, once, before vanilla:dungeon.floor_generating is asked (which may change it still). Not saved; forgotten
 * at the title and as a save loads.
 */
void SetKeptSeed(std::optional<int> seed);

/** The seed waiting, if any. */
std::optional<int> KeptSeed();

/** The seed waiting, taken: the floor being built uses it, and none waits after. */
std::optional<int> TakeKeptSeed();

/**
 * vanilla:player.thirst_drain: the water the active character loses each tick in a dungeon while the gauge isn't empty, after the
 * game's rule (CUserStatus::Step: 0.003 × (1 + 0.2 × the dungeon's number), five times on a thirst floor, × 0.8 with Quench, × 2 with
 * Thirst). A per-tick rule kept as a value: asked only once something it's asked with changes, its answer used every tick until then.
 */
struct ThirstDrain {
    int character = 0; /**< 0 Toan to 5 Osmond. */
    /** The dungeon, numbered as cur_georama numbers them (selectMapNo's). */
    int dungeon = -1;
    int floor = 1;     /**< The floor, counted from 1 (up to the Demon Shaft's 100). */
    int limit = -1;    /**< The floor's limit (ResLimitZone): thirst makes the game's drain five times as fast. */
    int weapon = -1;   /**< The character's weapon's item number; -1 none. */
    float drain = 0.0f; /**< Water lost a tick (the gauge holds max_water): what handlers change, 0 to 100. */
};

hooks::Point<ThirstDrain> &ThirstDrainHook();

/**
 * The game's side of the hook: with no handler, the game's drain at once. Otherwise the handlers' answer, 0 to 100, kept while the
 * character, the dungeon, the floor, the limit, the weapon (its item and its flags, through the game's drain) and the handlers stay as
 * they are.
 */
float ThirstDrainAnswer(const ThirstDrain &ask);

} // namespace dc::dungeon
