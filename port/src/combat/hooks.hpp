#pragma once

#include "hooks/hooks.hpp"

/**
 * The combat framework's hooks (docs/HOOKS.md, "The hooks").
 */
namespace dc::combat {

/**
 * vanilla:combat.monster_damage: what a hit on a monster does, after retail's formula (CMonstorUnit::CheckDmg) and before it's
 * rounded up and taken from the monster's HP.
 */
struct MonsterDamage {
    int   character = -1; /**< Who hit: 0 Toan to 5 Osmond; -1 an item (a bomb, a gem). */
    int   weapon = -1;    /**< The character's weapon's item number; -1 for an item's hit. */
    int   element = -1;   /**< 0 fire to 4 holy; -1 none. */
    int   species = -1;   /**< The monster's species table entry; -1 where the floor's lists don't say. */
    int   hp = 0;         /**< The monster's HP before the hit. */
    int   max_hp = 0;
    float damage = 0.0f; /**< The damage, at least 0: what the handlers change. */
};

hooks::Point<MonsterDamage> &MonsterDamageHook();

/**
 * Runs the handlers on a hit and checks what they leave: never below 0. Returns the damage; immune is set where it comes to 0
 * from more (retail's "no damage" mark) and cleared where it comes to more than 0.
 */
float RunMonsterDamage(MonsterDamage hit, int &immune);

/**
 * vanilla:combat.monster_killed: a monster's HP has come to 0, by a hit (CMonstorUnit::CheckDmg) or its poison, before the game
 * counts the kill and runs its death program. Before handlers may cancel it: the monster lives on with hp (at least 1). After
 * handlers hear the kill once the game has counted it, before its rewards (they come as its death program ends).
 */
struct MonsterKilled {
    int  slot = -1;      /**< The monster's place on the floor, 0 to 15. */
    bool poison = false; /**< Its poison killed it; otherwise a hit. The declaration's source: poison or hit. */
    int  character = -1; /**< Who landed the blow: 0 Toan to 5 Osmond; -1 an item; -2 none (poison). The declaration's character:
                            toan to osmond, item, none. */
    int  weapon = -1;    /**< The character's weapon's item number; -1 for an item's hit or poison. */
    int  element = -1;   /**< The blow's element, 0 fire to 4 holy; -1 none. */
    int  species = -1;   /**< The monster's species table entry; -1 where the floor's lists don't say. */
    int  max_hp = 0;
    int  overkill = 0; /**< How much more the blow did than the HP left. */
    int  hp = 0;       /**< 0; a before handler that cancels may give the HP the monster keeps (1 if it gives none). */
    bool cancelled = false;
};

hooks::Event<MonsterKilled> &MonsterKilledHook();

/**
 * Runs the before handlers on a kill and checks what they leave: only hp and the cancel come back. True when the kill goes ahead.
 * Otherwise the cancelled handlers have heard it, and kill.hp is the HP the monster keeps, 1 to its max_hp.
 */
bool MonsterKillGoesAhead(MonsterKilled &kill);

/**
 * Tells the after handlers of a kill that went ahead, once the game has counted it.
 */
void MonsterWasKilled(const MonsterKilled &kill);

} // namespace dc::combat
