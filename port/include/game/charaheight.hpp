#pragma once

#include "common.h"

#include "userstatus.hpp"

namespace dc::game {

/**
 * @file
 * The body of the character the player controls as a target (docs/COMBAT_ACTIONS.md, "Bodies"): how tall it stands, where hits on it are
 * placed and monsters aim, and how far around it a hit reaches it. The actions' document's, or retail's heights and a line.
 */

/**
 * How tall the current character stands.
 */
float CharaHeight(CUserStatus *status);

/**
 * How far around the current character's upright axis a monster's sphere or shot reaches it (retail's 0: its line).
 */
float CharaRadius(CUserStatus *status);

} // namespace dc::game
