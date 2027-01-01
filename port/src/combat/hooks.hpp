#pragma once

#include <string>

#include "combat/guard.hpp"
#include "combat/hits.hpp"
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
    hits::Move move = hits::Move::Unknown; /**< The move that made the hit (combat/hits.hpp). */
    int        step = 0;                   /**< Its combo step or charge level, or 0. */
    float damage = 0.0f; /**< The damage, at least 0: what the handlers change. */
};

hooks::Point<MonsterDamage> &MonsterDamageHook();

/**
 * Runs the handlers on a hit and checks what they leave: never below 0. Returns the damage; immune is set where it comes to 0
 * from more (retail's "no damage" mark) and cleared where it comes to more than 0.
 */
float RunMonsterDamage(MonsterDamage hit, int &immune);

/**
 * vanilla:combat.enemy_poise: the poise damage a hit deals a monster whose species has poise (combat/poise.hpp), as it lands and doesn't
 * kill: its own (combat/hits.hpp) or the rules' for a thrown item, a blast or a trap. Handlers change it, 0 to 1,000.
 */
struct EnemyPoise {
    int        character = -1;              /**< Who hit: 0 Toan to 5 Osmond; -1 an item (a bomb, a gem, a trap). */
    int        weapon = -1;                 /**< The character's weapon's item number; -1 none. */
    int        species = -1;                /**< The monster's species table entry. */
    int        slot = -1;                   /**< Its place on the floor. */
    hits::Move move = hits::Move::Unknown;  /**< The move that made the hit. */
    int        step = 0;                    /**< Its combo step or charge level, or 0. */
    float      poise = 0.0f;                /**< The monster's poise before the hit. */
    float      max_poise = 0.0f;            /**< Its meter's size. */
    float      damage = 0.0f;               /**< The poise damage: what handlers change. */
};

hooks::Point<EnemyPoise> &EnemyPoiseHook();

/** Runs the handlers on a hit's poise damage and checks what they leave: 0 to 1,000 (a number that isn't one leaves it as it was). */
float RunEnemyPoise(EnemyPoise hit);

/**
 * vanilla:player.stamina_cost: what the active character's action needs of the action gauge, its stamina, to start or go on (kind
 * "needs"), and what it takes (kind "cost"): retail's numbers (a full gauge to start Goro's swing or a shot or spell, 20 or 40 to go on
 * with a combo, 25 a Toan combo step, 20 Ungaga's, the whole gauge, Osmond's drain...), asked where the game checks or spends them.
 * Handlers change the amount, 0 to 100.
 */
struct StaminaCost {
    int        character = 0;               /**< 0 Toan to 5 Osmond. */
    int        weapon = -1;                 /**< The character's weapon's item number; -1 none. */
    int        action = 0;                  /**< The action the gauge is checked or spent for, by the key table's number. */
    hits::Move move = hits::Move::Unknown;  /**< That action's move: a combo step, a finisher, a charge, a shot (game/stamina.cpp). */
    int        step = 0;                    /**< Its combo step, or its charged attack's place (Toan's 1 and 2); 0 for none. */
    float      gauge = 0.0f;                /**< The gauge now, up to 100 (below 0 after a cost retail doesn't hold at 0). */
    bool       cost = false;                /**< True: what it takes; false: what it needs. */
    float      amount = 0.0f;               /**< Retail's amount: what handlers change. */
};

hooks::Point<StaminaCost> &StaminaCostHook();

/** The amount after the handlers, 0 to 100 (a number that isn't one leaves retail's); retail's own where none handles it. */
float RunStaminaCost(StaminaCost ask);

/**
 * vanilla:player.stamina_regen: what the action gauge refills by this tick, retail's (the weapon's Speed / 30, halved under Goo,
 * doubled under Stamina, at least 1, then the character's own: a quarter for Toan and Ungaga and none on a swing's tick; for Osmond,
 * half again with a charged gun, and with a held or alternate one none until it has run out, then half; half again for Xiao and Ruby).
 * Handlers change the gain, 0 to 100; asked each tick the gauge is under 100.
 */
struct StaminaRegen {
    int   character = 0;
    int   weapon = -1;
    int   speed = 0;       /**< The weapon's Speed. */
    float gauge = 0.0f;    /**< The gauge now. */
    bool  guarding = false; /**< The character holds the guard. */
    float gain = 0.0f;     /**< Retail's gain: what handlers change. */
};

hooks::Point<StaminaRegen> &StaminaRegenHook();

/** The gain after the handlers, 0 to 100; retail's own where none handles it. */
float RunStaminaRegen(StaminaRegen regen);

/**
 * vanilla:combat.monster_killed: a monster's HP has come to 0, by a hit (CMonstorUnit::CheckDmg) or its poison, before the game
 * counts the kill and runs its death program. Before handlers may cancel it: the monster lives on with hp (at least 1). After
 * handlers hear the kill once the game has counted it, before its rewards (they come as its death program ends).
 */
struct MonsterKilled {
    int  slot = -1;      /**< The monster's place on the floor, 0 to 15. */
    bool poison = false; /**< Its poison killed it; otherwise a hit. The declaration's source: poison, script or hit. */
    bool script = false; /**< A script's damage killed it (game.combat.damage): no character, weapon or element. */
    int  character = -1; /**< Who landed the blow: 0 Toan to 5 Osmond; -1 an item; -2 none (poison). The declaration's character:
                            toan to osmond, item, none. */
    int  weapon = -1;    /**< The character's weapon's item number; -1 for an item's hit or poison. */
    int  element = -1;   /**< The blow's element, 0 fire to 4 holy; -1 none. */
    int  species = -1;   /**< The monster's species table entry; -1 where the floor's lists don't say. */
    int  max_hp = 0;
    int  overkill = 0; /**< How much more the blow did than the HP left. */
    int  hp = 0;       /**< 0; a before handler that cancels may give the HP the monster keeps (1 if it gives none). */
    /** Whether a cancel stands: not for a boss (a monster that can't be locked on to), one whose death runs a program, nor one carrying
        the floor's key, whose death the story or the floor waits on. */
    bool can_cancel = true;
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

/**
 * Where a hit on the player came from, by its record (the declaration's source: blow, shot or other).
 */
enum class PlayerHitSource {
    Blow,  /**< A monster's attack sphere: its record's owner is 200 + 5 * the monster's slot (CMonstorUnit::CheckDmg). */
    Shot,  /**< A monster's shot: owner -1, the shooter's slot in the record's monster_no. */
    Other, /**< A bomb (the player's own, a shot's explosion, a box's trap) or a box's gas: no monster known. */
};

/**
 * vanilla:combat.player_damage: what a hit on the active character does, after retail's formula and the landing's one roll
 * (BtCheckDamageProc), before it's taken from HP and the reaction is chosen. Only hits of kind 2, 3 and 4 reach it, guarded ones
 * with damage 0.
 */
struct PlayerDamage {
    int             character = 0; /**< 0 Toan to 5 Osmond. */
    int             hp = 0;        /**< The HP the hit is taken from: where the gauge is headed while an earlier change still moves it. */
    int             max_hp = 0;
    int             slot = -1;    /**< The monster's place on the floor, 0 to 15: a blow's owner, a shot's shooter; -1 none. */
    int             species = -1; /**< The monster's species table entry; -1 none, or where the floor's lists don't say. */
    PlayerHitSource source = PlayerHitSource::Other;
    int             kind = 2;        /**< The record's kind: 2 knocks down (unless running), 3 flinches (unless lethal), 4 as 2 with a brief recoil. */
    bool            guarded = false; /**< The game takes its blocked branch (PlayerHitGuarded). */
    bool            halves = false;  /**< The record takes half the max HP, whatever the defense. */
    int             attack = 0;      /**< The record's damage (twice a monster's while it's angry). */
    int             defense = 0;     /**< The character's defense, twice under Stamina. */
    int             incoming = 0;    /**< What an open hit takes: attack less defense, at least 0, or half the max HP. */
    int             roll = 0;        /**< The landing's roll, 0 to 99 (money drained under 20, ailments under 65). */
    hits::Move      move = hits::Move::Unknown; /**< The move that made the hit: a monster's attack or shot, a trap, a blast. */
    int             action = -1;     /**< The monster's action its attack sphere is live in (its key table's number); -1 none. */
    std::string     point;           /**< The frame its attack sphere rides on; empty for none. */
    float           poise = 0.0f;    /**< The hit's poise damage (its description's: docs/COMBAT_FRAMEWORK.md "Hits"). */
    float           armor = 0.0f;    /**< The armour the character's action gives now (an armor event's; docs/COMBAT_FRAMEWORK.md "Armour"). */
    float           stamina = 0.0f;  /**< The action gauge before the hit. */
    int             guard_ticks = 0; /**< Ticks since the character's guard began to rise (GuardClock); 0 while none is up. */
    GuardTiming     timing = GuardTiming::None; /**< Guarded, and within the rules' perfect_guard (docs/COMBAT_FRAMEWORK.md "Guard"). */
    int             damage = 0;      /**< incoming, or 0 when guarded: what handlers change, rounded, 0 to 32,767. */
    // What handlers decide besides: the character's reaction (retail's, or none: it takes the damage and carries on with its action,
    // a guarded or lethal hit aside), whether the gauge fills to 100 as retail's does (else it's kept), and, for a hit taken without a
    // reaction, the ticks no other hit lands (10 to 600: the only guard against the blow landing again, its record made each tick).
    bool            react = true;
    bool            refill = true;
    int             immunity = 20;
    // And what the hit takes from the gauge after the refill (0 to 1000; a guarded hit's stamina damage, else 0; a guarded hit costing
    // more than the gauge holds breaks the guard), and the poise damage it deals back to the monster that landed it, through that
    // monster's meter (0 to 1000).
    float           stamina_cost = 0.0f;
    float           attacker_poise = 0.0f;
};

/** What a hit on the player comes to, after the handlers. */
struct PlayerHitAnswer {
    int   damage = 0;
    bool  react = true;
    bool  refill = true;
    int   immunity = 20;
    float stamina_cost = 0.0f;
    float attacker_poise = 0.0f;
};

/**
 * Runs the handlers on a hit on the player: its damage (0 to 32,767), reaction, refill, immunity (10 to 600 ticks), stamina cost and
 * poise damage back (each 0 to 1000).
 */
PlayerHitAnswer RunPlayerHit(PlayerDamage hit);

hooks::Point<PlayerDamage> &PlayerDamageHook();

/**
 * Runs the handlers on a hit on the player and checks what they leave: whole, 0 to 32,767 (AddNowLife takes it as a 16-bit
 * number, so more would turn into a heal). Returns the damage; the context is the caller's copy, so only the damage comes back.
 */
int RunPlayerDamage(PlayerDamage hit);

/**
 * Where a hit on the player came from, by its record's owner and monster_no, and the monster's slot (0 to 15; -1 none).
 */
struct PlayerHitFrom {
    PlayerHitSource source = PlayerHitSource::Other;
    int             slot = -1;
};

PlayerHitFrom PlayerHitFromRecord(int owner, int monster_no);

/**
 * Whether the game takes its blocked branch for a hit of kind on the player: kind 3 while action_no is 9, the held guard's (it
 * stays 9 after the guard ends until another action replaces it, so this can be just after the guard), kind 2 and 4 in any
 * phase of the guard (guard_phase: action_on was 6 as it landed). Always the branch the game takes.
 */
bool PlayerHitGuarded(int kind, int action_no, bool guard_phase);

/**
 * The HP a hit is taken from: AddNowLife first moves the gauge to where it's headed (next_hp) while it's still moving.
 */
int SettledHp(int hp, int next_hp, int life_step);

} // namespace dc::combat
