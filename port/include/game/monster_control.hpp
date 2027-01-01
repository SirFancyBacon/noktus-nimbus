#pragma once

/**
 * @file
 * The game's side of enemy control (combat/control.hpp, docs/COMBAT_FRAMEWORK.md "Enemy control"): a held monster's script is stopped
 * and it plays its reaction's motions, stands still, takes hits without its hit handler, and goes back to its script at its loop; a lying
 * one is hit as columns. CMonstorUnit calls these at its places.
 */

#include "combat/control.hpp"

namespace dc::game {

class CMonstorUnit;

/**
 * The floor loaded kind `slot` (SetupBaseModel): its model's motions read now, as the floor loads, not in a script's call or a monster's
 * tick, where reading the file would take a pack's time.
 */
void MonsterControlNoteKind(CMonstorUnit &unit, int slot);

/** Monster `monster` starts (SetupViewMonstor, before its script's start): a new handle for scripts. */
void MonsterControlStarted(CMonstorUnit &unit, int monster, int species);

/** Every monster is gone (CleanViewMonstor): every hold, request and handle dropped. */
void MonsterControlCleared();

/** As monster `monster`'s tick starts, before its hits are checked: what a script or pack asked of it, taken up. */
void MonsterControlTakeRequest(CMonstorUnit &unit, int monster);

/** The hit record that reaches monster `monster`'s body sphere `sphere`, or -1: FindMonsterHit's, or while it lies down, as a column. */
int MonsterControlFindHit(CMonstorUnit &unit, int monster, int sphere);

/** A hit landed on monster `monster` (record `record`) and didn't kill it (CheckDmg): noted for the hit that follows. */
void MonsterControlLanded(int monster, int record);

/**
 * CheckDmg's hit on monster `monster`: true where control takes it in place of the script's hit handler: a held monster keeps its
 * reaction, with the immunity the handler would have given; a broken poise downs or staggers it; a hit its poise judged unmoving gives
 * its species' immunity alone; DC_COMBAT_TEST=down downs one with a finisher or charged hit.
 */
bool MonsterControlHit(CMonstorUnit &unit, int monster);

/** What the damage of a hit on monster `monster` is multiplied by: more while it's downed or staggered (combat/poise.hpp); 1 otherwise. */
float MonsterControlDamageScale(int monster);

/**
 * A hit (record `record`) landed on monster `monster` and it lives (CheckDmg): where its species has poise, the hit's poise damage comes
 * off its meter (vanilla:combat.enemy_poise), and what it makes the monster do is kept for MonsterControlHit and MonsterControlNoHandler.
 */
void MonsterControlJudge(CMonstorUnit &unit, int monster, int record);

/**
 * Poise damage dealt to monster `monster` outside a hit on it (a guard's, vanilla:combat.player_damage's attacker_poise): where its species
 * has poise, it isn't held and no script's request waits for its next tick, it comes off its meter, and should that break, the monster is
 * asked for its break reaction, which it takes up as its next tick starts. Whether it broke.
 */
bool MonsterControlPoiseDamage(CMonstorUnit &unit, int monster, float damage);

/** CheckDmg's hits on monster `monster` ran no hit handler: one that broke its poise downs or staggers it all the same. */
void MonsterControlNoHandler(CMonstorUnit &unit, int monster);

/** Monster `monster` is killed: its hold ends without going back to its script, its handle answers no more. */
void MonsterControlKilled(CMonstorUnit &unit, int monster);

/** Monster `monster` taken off the floor without a kill (its script's _STATUS_SET_DEAD): as killed, its hold told "removed". */
void MonsterControlRemoved(CMonstorUnit &unit, int monster);

/** The tint a script gave monster (game.entities.tint), drawn while it lasts: through its death motion too, until it's removed. */
std::optional<combat::Tint> MonsterControlTint(int monster);

/** Monster was drawn with its tint on a tick in play: one tick of it spent. */
void MonsterControlTintDrawn(int monster);

/** Whether monster `monster` is held: its tick plays MonsterControlStep in place of its script. */
bool MonsterControlHeld(int monster);

/** One tick of a held monster in place of its script. */
void MonsterControlStep(CMonstorUnit &unit, int monster);

/** Holds monster `monster` with `reaction`, replacing a hold it had: false where it has none of the reaction's first motion. */
bool MonsterControlBegin(CMonstorUnit &unit, int monster, combat::Reaction reaction);

} // namespace dc::game
