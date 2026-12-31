#pragma once

/**
 * @file
 * Plays the events of the player's actions (docs/COMBAT_ACTIONS.md, combat/actions.hpp) for the tick: each character's attack code asks
 * for its own, in its view.
 */

#include <optional>

#include "combat/actions.hpp"
#include "common.h"

namespace dc::game {

class CCharacter;

/**
 * Plays `character`'s events that `chara`'s motion time holds this tick, its actions placed by `chara`'s key table: the third-person
 * model's (CharaMain), or where `aimed` the aimed view's hands (CharaHand). `damage` is the held weapon's damage as the character's code
 * worked it out; an attack's damage scale changes it from then on in the tick, as retail's code did. An `in_action` event plays only
 * while BtActStatus's action is its own.
 */
void PlayActionEvents(combat::Character character, CCharacter &chara, bool aimed, int &damage);

/** The armour and invincibility the player's action events gave since they were last taken (docs/COMBAT_FRAMEWORK.md, "Armour"). */
struct ActionWindows {
    float armor = 0.0f;      /**< The most armour a live armor event gave; 0 none. */
    bool  invincible = false; /**< A live invincible event: no hit lands. */
};

/** Takes the windows the events played since the last take: the player's hit check, each tick. */
ActionWindows TakeActionWindows();

/** An action's first frame in a model's key table (its configuration's KEY lines, ended by a row of -1): none past its end. */
std::optional<float> ActionStart(const CCharacter &chara, int action);

/**
 * Whether `chara`'s motion time is `from` to `to` frames into `action` (both included, or short of `to` where `until`), placed as an
 * event's frames are: for the logic retail timed by its timeline's frames (a charge's start), so it moves with its action.
 */
bool InAction(const CCharacter &chara, int action, double from, double to, bool until = false);

} // namespace dc::game
