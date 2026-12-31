#pragma once

/**
 * @file
 * Enemy poise (docs/COMBAT_FRAMEWORK.md, "Poise"): each species a document gives poise (its species' stats, enemies/stats.cpp) has a meter
 * on each of its monsters, emptied by the poise damage of the hits that land, regained after a pause, and refilled as it breaks; what a
 * landed hit makes it do (its hit handler, nothing, or a down or a stagger as it breaks); and the rules every enemy shares
 * (gameplay/combat/rules.json). With no document, no species has a meter and every hit is retail's. This header includes no PS2 headers.
 */

#include <optional>
#include <string>
#include <string_view>

#include "combat/control.hpp"

namespace dc::combat {

/** Ticks a second of the game's logic, as retail's timers count them. */
inline constexpr int kTicksPerSecond = 60;

/** Which hits run a species' hit handler. */
enum class Flinch {
    Every, /**< Every hit, as retail. */
    Heavy, /**< Hits of the rules' heavy_poise or more. */
    Never, /**< None: it takes each hit and carries on. */
};

/** What a species does as its poise breaks. */
enum class Break {
    Down,    /**< A knockdown, or a stagger for a model that can't fall. */
    Stagger, /**< A stagger. */
    None,    /**< Nothing more: the hit is judged as its flinch says. */
};

/** A species' poise, as its stats document gives it. */
struct PoiseSettings {
    float                    meter = 0.0f;           /**< The meter's size, above 0. */
    Flinch                   flinch = Flinch::Every;
    Break                    on_break = Break::Down;
    int                      immunity = 8;           /**< Steps of immunity a hit gives when its handler doesn't run. */
    std::optional<float>     damage_bonus;           /**< Damage taken while downed or staggered, in place of the rules'. */
    std::optional<DownMarks> down;                   /**< Its down's frames, to fit the down to the rules' length. */
};

/** What every enemy shares, and the player's perfect guard; each field the rules document leaves out takes its default. */
struct Rules {
    float heavy_poise = 15.0f;          /**< A heavy hit's poise damage, at least: what Flinch::Heavy runs the handler for. */
    float regen_pause = 1.0f / 13.0f;   /**< Seconds without regen after a hit, per point of the meter's size. */
    float regen_rate = 13.0f;           /**< Poise regained a second, after the pause. */
    float down_damage = 1.5f;           /**< Damage taken while downed. */
    float stagger_damage = 1.3f;        /**< Damage taken while staggered. */
    float down_seconds = 2.0f;          /**< A down's length, where its marks let it be fitted. */
    float thrown_poise = 0.0f;          /**< Poise damage a thrown item deals. */
    float blast_poise = 0.0f;           /**< A bomb's blast's. */
    float trap_poise = 0.0f;            /**< A trap's. */
    float perfect_guard = 0.0f;         /**< Seconds after the player's guard begins to rise that a guarded hit is a perfect guard; 0 none. */
};

/** The rules now: the defaults, with every pack's rules document over them. */
const Rules &CurrentRules();

/**
 * Reads every pack's rules (gameplay/combat/rules.json, kind combat_rules), the lowest priority's first, each the fields it names over
 * the defaults; one that can't be used is reported and left out whole, and two packs setting a field are a conflict.
 */
void LoadRules();

/** Reads one rules document from its text over the defaults (tests and tools); false, with why, where it can't be used. */
bool LoadRulesText(std::string_view text, std::string *why = nullptr);

/** Sets a species' poise (its table entry), or takes it away (none): retail's hits. */
void SetSpeciesPoise(int entry, std::optional<PoiseSettings> settings);

/** A species' poise, or null where it has none. */
const PoiseSettings *SpeciesPoise(int entry);

/** Takes every species' poise away. */
void ClearSpeciesPoise();

/** One monster's meter. */
struct Meter {
    float poise = 0.0f;
    float max = 0.0f;
    int   since_hit = 0; /**< Ticks since the last hit that dealt poise damage. */
};

/** Lands damage on slot's meter, of max poise (one never hit starts full): whether it broke, which refills it. */
bool LandPoise(int slot, float max, float damage);

/** One tick of slot's meter: after the pause the last hit started, poise comes back at the rules' rate. */
void StepPoise(int slot, const Rules &rules);

/** slot's meter, or null before a hit has dealt it poise damage. */
const Meter *PoiseMeter(int slot);

/** Forgets slot's meter: the place holds another monster, or none. */
void ForgetPoise(int slot);

/** Forgets every meter: the floor's monsters are gone. */
void ForgetAllPoise();

/** What a landed hit makes an enemy do. */
enum class Outcome {
    Retail,  /**< Its hit handler runs, as in retail. */
    Break,   /**< Its poise broke: its break reaction in place of its handler. */
    Unmoved, /**< Its handler doesn't run: it takes the damage and carries on. */
};

/** What a landed hit of poise damage makes an enemy of settings do, given whether its poise broke. */
Outcome Judge(const PoiseSettings &settings, const Rules &rules, float poise_damage, bool broke);

/**
 * A down (fitted to the rules' length with the species' marks, where it has them) or, where down is false or the model can't fall, a
 * stagger; none for a model with neither.
 */
std::optional<Reaction> KnockReaction(std::string_view model, std::span<const MotionKey> keys, bool down, const PoiseSettings *settings, const Rules &rules);

/** What damage a held monster takes is multiplied by: its species' damage_bonus, or the rules' for its state; 1 for one not held. */
float HeldDamage(const Reaction *held, const PoiseSettings *settings, const Rules &rules);

} // namespace dc::combat
