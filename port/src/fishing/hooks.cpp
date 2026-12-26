// nlohmann/json (through the framework) before anything else, as the game's sources have it.
#include "fishing/hooks.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace dc::fishing {

namespace {

hooks::Declaration CatchDeclared() {
    return {
        .id = "vanilla:fishing.catch",
        .kind = hooks::Kind::Event,
        .input = {{.name = "species", .type = "fish"},
                  {.name = "size", .type = "number"},
                  {.name = "points", .type = "number"},
                  {.name = "place", .type = "fishing_place"},
                  {.name = "bait", .type = "item_or_none"},
                  {.name = "rod", .type = "item"},
                  {.name = "time", .type = "time_of_day"},
                  {.name = "kept", .type = "flag"}},
        .output = {{.name = "size", .type = "number"}, {.name = "points", .type = "number"}},
        .cancellable = true,
        .summary = "A fish the fight has landed, before anything is given: its size (tenths, 1 to 999; 9,999 for a pack's species) and "
                   "points (0 to 9,999). Cancelled, it gets away as a snapped line lets it go; after handlers hear the catch as given.",
    };
}

// What a script's before handler sees of a catch, and the size and points it may change (CatchGoesAhead keeps them in range).
std::vector<hooks::FieldAccess<FishCatch>> CatchFields() {
    const auto words = [](std::string name, std::string type, std::function<std::string(const FishCatch &)> seen) {
        hooks::FieldAccess<FishCatch> access{
            .field = {.name = std::move(name), .type = std::move(type)}
        };
        access.seen = std::move(seen);
        return access;
    };
    // The game's own range check comes after; this keeps the number a whole int on its way there.
    const auto whole = [](int FishCatch::*member) {
        return [member](FishCatch &fish, double value) { fish.*member = static_cast<int>(std::lround(std::clamp(value, -1000000.0, 1000000.0))); };
    };
    hooks::FieldAccess<FishCatch> size = hooks::NumberField("size", &FishCatch::size);
    size.set = whole(&FishCatch::size);
    hooks::FieldAccess<FishCatch> points = hooks::NumberField("points", &FishCatch::points);
    points.set = whole(&FishCatch::points);
    hooks::FieldAccess<FishCatch> kept{
        .field = {.name = "kept", .type = "flag"}
    };
    kept.flag = [](const FishCatch &fish) { return fish.kept; };
    return {words("species", "fish", [](const FishCatch &fish) { return fish.species != nullptr ? fish.species->id : std::string("none"); }),
            std::move(size),
            std::move(points),
            words("place", "fishing_place", [](const FishCatch &fish) { return fish.place != nullptr ? fish.place->id : std::string("none"); }),
            words("bait", "item_or_none", [](const FishCatch &fish) { return fish.bait.empty() ? std::string("none") : fish.bait; }),
            words("rod", "item", [](const FishCatch &fish) { return fish.rod; }),
            words("time", "time_of_day",
                  [](const FishCatch &fish) {
                      constexpr std::array<std::string_view, 4> kTimes = {"day", "evening", "night", "morning"};
                      const auto                                at = static_cast<std::size_t>(fish.time);
                      return std::string(at < kTimes.size() ? kTimes[at] : "none");
                  }),
            std::move(kept)};
}

hooks::Event<FishCatch> g_catch(CatchDeclared(), CatchFields());

hooks::Declaration LostDeclared() {
    return {
        .id = "vanilla:fishing.lost",
        .kind = hooks::Kind::Event,
        .input = {{.name = "species", .type = "fish_or_none"},
                  {.name = "place", .type = "fishing_place"},
                  {.name = "bait", .type = "item_or_none"},
                  {.name = "cause", .type = "loss_cause"},
                  {.name = "bait_lost", .type = "flag"}},
        .summary = "A fish that got away: Cross on a nibble (pressed_early), a fish that let go of the hook (let_go), a snapped line "
                   "(snapped) or a catch the catch hook refused (refused), and whether the bait went with it. A notice: only after "
                   "handlers hear it.",
    };
}

hooks::Event<FishLost> g_lost(LostDeclared());

} // namespace

hooks::Event<FishCatch> &CatchHook() {
    return g_catch;
}

bool CatchGoesAhead(FishCatch &fish) {
    fish.cancelled = false;
    FishCatch told = fish;
    g_catch.RunBefore(told);
    // Only the outputs come back, each the game's unless a handler changed it.
    if (told.size != fish.size) {
        const bool custom = fish.species != nullptr && fish.species->IsCustom();
        fish.size = std::clamp(told.size, kLeastCatchSize, custom ? kMostCustomCatchSize : kMostCatchSize);
    }
    if (told.points != fish.points) {
        fish.points = std::clamp(told.points, 0, kMostCatchPoints);
    }
    if (!told.cancelled) {
        return true;
    }
    fish.cancelled = true;
    g_catch.RunCancelled(fish);
    return false;
}

void CatchWasGiven(const Catch &fish) {
    if (g_catch.Active()) {
        g_catch.RunAfter(FishCatchFrom(fish));
    }
}

FishCatch FishCatchFrom(const Catch &fish) {
    return {.species = fish.species,
            .size = fish.size,
            .points = fish.points,
            .place = fish.place,
            .bait = std::string(fish.bait),
            .rod = std::string(fish.rod),
            .time = fish.time,
            .kept = fish.kept};
}

bool RefusedTakesBait(const FightStage &fight) {
    return fight.BaitStaysOn();
}

hooks::Event<FishLost> &LostHook() {
    return g_lost;
}

void FishWasLost(const Lost &fish) {
    if (g_lost.Active()) {
        g_lost.RunAfter(FishLostFrom(fish));
    }
}

FishLost FishLostFrom(const Lost &fish) {
    return {.species = fish.species, .place = fish.place, .bait = std::string(fish.bait), .why = fish.why, .bait_lost = fish.bait_lost};
}

} // namespace dc::fishing
