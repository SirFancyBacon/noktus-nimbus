#pragma once

/**
 * @file
 * DC_COMBAT_TRACE=1: every hit record the game makes, its knockback, owner and kind; every numbered sound, weapon trail, shot, shot effect
 * and its damage, effect put out and weapon wear; and after each tick of the player's action, its state: one line each on stderr
 * ("combat: ..."), in the order made: a fight's trace, to compare two builds by (docs/COMBAT_ACTIONS.md).
 */

#include <format>
#include <string_view>

namespace dc::combat::trace {

/** Whether DC_COMBAT_TRACE=1. */
bool On();

/** Says a line, "combat: " before it. */
void Say(std::string_view line);

} // namespace dc::combat::trace
