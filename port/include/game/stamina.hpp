#pragma once

/**
 * @file
 * The action gauge, the active character's stamina, as packs see it (docs/COMBAT_FRAMEWORK.md, "Stamina"): retail's needs and costs, and
 * its refill, each through its hook (vanilla:player.stamina_cost, vanilla:player.stamina_regen) where one handles it. With none, each
 * returns retail's number unchanged.
 */

#include "combat/hits.hpp"

namespace dc::item {
enum class UseAction;
} // namespace dc::item

namespace dc::game {

/** The move an action's stamina is asked for: retail's, as its hits name it, and Toan's charge (14, charged), Xiao's shot's start
    (11) and every Osmond action (shot) besides. */
combat::hits::MoveStep StaminaMove(int character, int action);

/** What the active character's `action` needs of the gauge to start or go on: retail's `needs`, or what the hook's handlers leave. */
float StaminaNeeds(float needs, int action);

/** Whether the gauge holds what `action` needs (retail's `needs`), compared as a float, as the combos' checks are. */
bool StaminaEnough(float needs, int action);

/** Whether the gauge, cut to a whole number, holds what `action` needs: the shots' and spells' "full gauge" checks. */
bool StaminaFull(float needs, int action);

/** What `action` takes from the gauge: retail's `cost` times the equipped weapon's stamina scale (docs/ITEM_FRAMEWORK.md, "Weapons in
    combat"), or what the hook's handlers leave. */
float StaminaCost(float cost, int action);

/** Takes `action`'s cost (retail's `cost`, scaled as StaminaCost's) from the gauge, which stays at least 0. */
void SpendStamina(float cost, int action);

/** Whether the active character's first swing of a combo, `action` (Toan's 0x24, Ungaga's 0x25), starts: retail neither checks nor
    takes anything for it, and with no handler of vanilla:player.stamina_cost nothing is asked; a handler's need (kind needs, retail's 0)
    the gauge lacks refuses it, and its cost (kind cost, retail's 0) is taken as it starts. */
bool FirstSwingStarts(int action);

/** Takes the whole gauge for `action` (a charge's), or what the hook's handlers leave of it: no weapon's scale changes it. */
void SpendWholeGauge(int action);

/** A dungeon quick slot's use, as item::QuickUseGoesAhead: refused with less on the gauge than the item's stamina_cost, which it takes
    once the use goes ahead (docs/ITEM_FRAMEWORK.md, "Using items"). */
bool QuickItemUseGoesAhead(item::UseAction action);

/** What the gauge refills by this tick: retail's `gain`, or what the hook's handlers leave. */
float StaminaRegen(float gain);

} // namespace dc::game
