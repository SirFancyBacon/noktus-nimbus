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

} // namespace dc::combat
