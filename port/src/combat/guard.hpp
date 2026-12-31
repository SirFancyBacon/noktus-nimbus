#pragma once

/**
 * @file
 * The player's guard (docs/COMBAT_FRAMEWORK.md, "Guard"): how long it has been up, whether a guarded hit came within the rules' perfect
 * guard, and what a hit's stamina cost does to the action gauge, a guarded hit costing more than the gauge holds breaking the guard.
 * The game's hit landing (BtCheckDamageProc) asks these; none of it changes a hit while no handler of vanilla:combat.player_damage
 * sets a cost. This header includes no PS2 headers.
 */

namespace dc::combat {

/**
 * Ticks since the character's guard began to rise, counted at each hit check: 0 while no guard is up. A guarded hit breaks the guard
 * off for a tick as the game raises it again; Carry keeps the count through that tick, so the guard counts as one guard.
 */
class GuardClock {
public:
    /** One hit check: whether the guard is up (raising, held or lowering) as it comes. */
    void Step(bool up);

    /** A guarded hit has broken the guard off: the count goes on through the next check, the guard raised again or not. */
    void Carry();

    /** No guard: the floor starts. */
    void Reset();

    int Ticks() const { return ticks_; }

private:
    int  ticks_ = 0;
    bool carried_ = false;
};

/** A hit's place in the guard, by the rules' perfect guard. */
enum class GuardTiming {
    None,    /**< Not guarded. */
    Held,    /**< Guarded. */
    Perfect, /**< Guarded within perfect_seconds of the guard beginning to rise. */
};

/** A hit's timing: guarded, and within perfect_seconds (0: no perfect guard) of the guard beginning to rise, guard_ticks ago. */
GuardTiming TimingOf(bool guarded, int guard_ticks, float perfect_seconds);

/** What a hit's stamina cost leaves the gauge. */
struct GaugeSpent {
    float gauge = 0.0f;    /**< The gauge after the cost, at least 0; 0 when the guard broke. */
    bool  broken = false;  /**< A guarded hit cost more than the gauge held: the guard broke. */
    bool  emptied = false; /**< The cost or the break left the gauge at 0: it has run out. */
};

/** What a hit costing cost (at least 0) leaves a gauge of gauge (after any refill), guarded or not. */
GaugeSpent SpendOnHit(float gauge, float cost, bool guarded);

} // namespace dc::combat
