#pragma once

#include <string>

#include "fishing/framework.hpp"
#include "hooks/hooks.hpp"

/**
 * The fishing framework's hooks (docs/HOOKS.md, "The hooks"). Like the framework, they need no game headers.
 */
namespace dc::fishing {

/**
 * The least and most size, in tenths, and the most points a catch's before handlers may give. The game's species go on the save's
 * leaderboard, whose row on the record board (game:fish_records) draws the three digits of the game's own sizes (up to 300, 360 with
 * the best rod's Heft); a pack's species, which the leaderboard doesn't take, may have four.
 */
inline constexpr int kLeastCatchSize = 1;
inline constexpr int kMostCatchSize = 999;
inline constexpr int kMostCustomCatchSize = 9999;
inline constexpr int kMostCatchPoints = 9999; // the most fishing points the save keeps (CSaveData::AddFishingPoint)

/**
 * vanilla:fishing.catch: a fish the fight has landed (Session::Tick, FightResult::Landed), on that tick after the fight's own draws
 * and before the bait is taken, the fish is held up or anything is given. Before handlers may change its size and points, or
 * cancel it: the fish then gets away as a snapped line lets it go. After handlers hear the catch as given, from Publish, beside
 * OnCatch's listeners.
 */
struct FishCatch {
    const Species *species = nullptr; /**< Fixed: its model was loaded as the hook was set. */
    /** In tenths of a size unit, as Catch and the records keep it: what before handlers change, 1 to 999 for the game's species
        and 9,999 for a pack's. The fish's model follows it. */
    int size = 0;
    /** Fish points: what before handlers change, 0 to 9,999. They don't follow a changed size. */
    int          points = 0;
    const Place *place = nullptr;
    std::string  bait; /**< The bait's item ID; empty for a bare hook. */
    std::string  rod;  /**< The rod's item ID. */
    TimeOfDay    time = TimeOfDay::Day;
    bool         kept = false; /**< After handlers only: the outcome gave it as an item. Before, false. */
    bool         cancelled = false;
};

hooks::Event<FishCatch> &CatchHook();

/**
 * Runs the before handlers on a landed fish and checks what they leave: only the size, the points and the cancel come back. A size or
 * points no handler changed stays the game's; a changed size is kept to 1 to 999 tenths (9,999 for a pack's species), changed points
 * to 0 to 9,999. True when the catch goes ahead; otherwise the cancelled handlers have heard it.
 */
bool CatchGoesAhead(FishCatch &fish);

/**
 * The game's side of the after half: tells the after handlers of a catch as it was given (Publish(const Catch &)). No handler, no
 * work.
 */
void CatchWasGiven(const Catch &fish);

/**
 * A published catch as the hook's handlers see it.
 */
FishCatch FishCatchFrom(const Catch &fish);

/**
 * Whether a refused catch takes the bait with it: only where the place's fight leaves it on until the fish is landed (tension),
 * decided without a roll. A fight that took it as the hook was set (retail's) has none left to lose.
 */
bool RefusedTakesBait(const FightStage &fight);

/**
 * vanilla:fishing.lost: a fish that got away, for any cause: Cross on a nibble, a fish that let go of the hook, a snapped line,
 * a catch the hook refused. A notice: only after handlers hear it, from Publish(const Lost &), beside OnLost's listeners.
 */
struct FishLost {
    const Species *species = nullptr; /**< Cross on a nibble: the fish eating the bait; null only where no fish is eating it. */
    const Place   *place = nullptr;
    std::string    bait; /**< The bait's item ID; empty for a bare hook. */
    LossCause      why = LossCause::LetGo;
    bool           bait_lost = false;
};

hooks::Event<FishLost> &LostHook();

/**
 * The game's side of the notice: tells its after handlers of a fish that got away (Publish(const Lost &)). No handler, no work.
 */
void FishWasLost(const Lost &fish);

/**
 * A published loss as the hook's handlers see it.
 */
FishLost FishLostFrom(const Lost &fish);

} // namespace dc::fishing
