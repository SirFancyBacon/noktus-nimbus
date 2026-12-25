#pragma once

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
    /** The seed the floor is built from: what handlers change, 0 to 2,147,483,647. The game's is 0 to 21,474. */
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

} // namespace dc::dungeon
