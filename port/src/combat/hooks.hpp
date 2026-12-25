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

/**
 * What a monster's death drops (CMonstorUnit::Step), as retail decided it.
 */
enum class DropKind {
    None,       /**< Nothing: no roll came up, or this key or rare item has dropped on the floor already (the gate key stack). */
    Key,        /**< The floor's key the monster carried. */
    Rare,       /**< The species' rare item (retail's 10%), or an item its place on the floor kept from the monster before. */
    Attachment, /**< An attachment: only where the kill is credited to an item (a gem, a bomb). */
    Money,
};

/**
 * vanilla:enemy.drops: what a monster's death leaves on the floor, after all of retail's rolls and before anything is placed.
 * Handlers may change the item and the money (both may drop); the rolls and retail's outcome are theirs to read. Only a monster
 * that can drop reaches it (not one that can't be locked on to, nor one whose table entry drops nothing; such a monster drops only
 * money it stole).
 */
struct EnemyDrops {
    /** The monster's place on the floor, 0 to 15. */
    int slot = -1;
    /** The monster's species table entry; -1 where the floor's lists don't say. */
    int species = -1;
    /** Who the game credits with the kill: 0 Toan to 5 Osmond, -1 an item. Retail's record of the last kill by a blow in this
        place on the floor (one of 16), never cleared, across floors and loads: a poison kill keeps an earlier one's (Toan's where
        no blow has killed there yet). */
    int character = -1;
    /** That character's weapon as the death ends (not necessarily the blow's): its item number; -1 for an item. */
    int weapon = -1;
    /** What retail dropped. */
    DropKind drop = DropKind::None;
    /** Retail's rolls, 0 to 100: the rare item's (under 10 drops it); an attachment's (over 70 gives none), then its pick (under
        30 the element it takes most damage from, never fire, else the family's slayer); money's (under the species' chance).
        -1 for a roll retail didn't make. */
    float rare_roll = -1.0f;
    int   attachment_roll = -1;
    int   attachment_pick_roll = -1;
    int   money_roll = -1;
    /** The item dropped: what handlers change (any item); -1 none. A key the monster drops stays whatever they give. */
    int item = -1;
    /** The money dropped: what handlers change, 0 to 65,535 (the wallet's most), rounded. */
    int money = 0;
};

hooks::Point<EnemyDrops> &EnemyDropsHook();

/**
 * Runs the handlers on a death's drops and checks what they leave: an item no pack has, or a key taken away, leaves retail's item;
 * money comes to a whole amount from 0 to 65,535.
 */
void RunEnemyDrops(EnemyDrops &drops);

/**
 * What a death places, from retail's drops (game) and what the handlers left (left; game itself where none ran).
 */
struct DropsPlaced {
    bool stack = false; /**< The item is retail's key or rare item: the floor's gate key stack takes it. */
    bool money = false; /**< Money is placed: more than 0, or retail's money as it rolled it (even 0). */
};

DropsPlaced WhatDropsPlace(const EnemyDrops &game, const EnemyDrops &left);

} // namespace dc::combat
