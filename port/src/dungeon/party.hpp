#pragma once

#include <string_view>

#include "quest/framework.hpp"

/**
 * Changing the character being played in a dungeon on a script's asking (game.party.set_active; docs/SCRIPTING.md, "Calls"), as the
 * game's own quick change does it, and the event every change sends (game.party.active_changed).
 */
namespace dc::dungeon {

/**
 * Whether the character being played could be changed to chara now, by the quick change's refusals (its two messages: a restricted
 * zone, Osmond on the ground he can't leave from) and the press that opens it (the player's control, no action under way), and the
 * ring's (one who has joined, not knocked out).
 */
quest::Switch SwitchRefusal(int chara);

/**
 * Asks for a change to chara at the start of the dungeon's next frame of play; pack is whose call asked. The character being played
 * calls off a change asked and not yet made.
 */
void AskSwitch(int chara, std::string_view pack);

/**
 * At the start of a dungeon frame of play: makes a change asked, where SwitchRefusal still allows it, by the game's own load of the
 * character (selectChrUnit) and the change's flash after it (GAME_TASK_CHARA_CHANGED). True where it did: the frame's play is done.
 */
bool MakeAskedSwitch();

/** A dungeon's play begun: a change asked before is called off, and one being shown forgotten. */
void ForgetSwitch();

/**
 * The game showing a change made (GAME_TASK_CHARA_CHANGED), by the quick change, the menu, the change a knock-out makes (knocked_out)
 * or MakeAskedSwitch, or the menu closing on an escape after one: sends game.party.active_changed where previous isn't active.
 */
void SwitchMade(int previous, int active, bool knocked_out);

} // namespace dc::dungeon
