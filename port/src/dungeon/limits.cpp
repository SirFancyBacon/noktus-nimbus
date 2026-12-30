#include "dungeon/limits.hpp"

// nlohmann/json (through the hooks) before the game headers, whose one-letter macros it cannot stand.
#include "dungeon/hooks.hpp"

#include <algorithm>
#include <array>
#include <cstdint>

#include "dngstatusdata.hpp"
#include "userstatus.hpp"

namespace dc::dungeon {

using namespace dc::game;

namespace {

/**
 * A floor a dungeon's script always limits.
 */
struct FixedLimit {
    int dungeon;
    int floor; /**< Counted from 0, as cur_floor. */
    int limit; /**< A ResLimitZone. */
};

// Retail's floor scripts (dun/script/dNN/event.stb, program 100) set these with _SET_LIMMIT_ZONE as
// the floor starts, after _SET_RES_LIMMIT_ZONE has applied any rolled one, so they win over it.
constexpr std::array kFixedLimits = {
    FixedLimit{0, 6,  RES_LIMIT_ZONE_NO_WEAPON_CHANGE},
    FixedLimit{0, 10, RES_LIMIT_ZONE_XIAO            },
    FixedLimit{1, 3,  RES_LIMIT_ZONE_XIAO            },
    FixedLimit{1, 11, RES_LIMIT_ZONE_GORO            },
    FixedLimit{2, 4,  RES_LIMIT_ZONE_XIAO            },
    FixedLimit{2, 11, RES_LIMIT_ZONE_RUBY            },
    FixedLimit{3, 4,  RES_LIMIT_ZONE_GORO            },
    FixedLimit{3, 12, RES_LIMIT_ZONE_UNGAGA          },
    FixedLimit{4, 3,  RES_LIMIT_ZONE_RUBY            },
    FixedLimit{4, 10, RES_LIMIT_ZONE_OSMOND          },
    FixedLimit{5, 18, RES_LIMIT_ZONE_XIAO            },
    FixedLimit{5, 19, RES_LIMIT_ZONE_GORO            },
    FixedLimit{5, 20, RES_LIMIT_ZONE_RUBY            },
    FixedLimit{5, 21, RES_LIMIT_ZONE_UNGAGA          },
    FixedLimit{5, 22, RES_LIMIT_ZONE_OSMOND          },
};

/**
 * The floors of each dungeon the scripts build from a fixed map, the boss's included, where
 * _SET_RES_LIMMIT_ZONE is not reached, so a limit rolled for them never applies. Counted from 0.
 */
constexpr std::array<std::array<int, 3>, 6> kFixedMapFloors = {
    {
     {3, 7, 14},
     {8, 16, -1},
     {8, 17, -1},
     {8, 17, -1},
     {7, 14, -1},
     {24, -1, -1},
     }
};

bool FixedLimitFloor(int dungeon, int floor) {
    return std::ranges::any_of(kFixedLimits, [&](const FixedLimit &fixed) { return fixed.dungeon == dungeon && fixed.floor == floor; });
}

// The floor a handler gave another limit as it started, and the fixed limit it stands in place of; dungeon -1 none.
struct Asked {
    int dungeon = -1;
    int floor = -1;
    int game = RES_LIMIT_ZONE_NONE;
    int limit = RES_LIMIT_ZONE_NONE;
    bool fixed = false; // the script sets its fixed limit after: the handler's stands in for it
};
Asked g_asked;

// What ShownFloorLimit has asked since the floor select opened: by dungeon and floor, -2 not yet asked.
std::array<std::array<signed char, 25>, 6> g_shown = {};
bool                                       g_shown_valid = false;
std::uint64_t                              g_shown_handlers = 0; // the handlers they're the answers of (hooks::Point::Signature)

// A floor the script builds from a fixed map (a boss's): never limited, and never asked.
bool FixedMapFloor(int dungeon, int floor) {
    return dungeon >= 0 && dungeon < static_cast<int>(kFixedMapFloors.size()) && std::ranges::contains(kFixedMapFloors[dungeon], floor);
}

int Asking(const CDngStatusData &status, int dungeon, int floor) {
    const int game = FloorLimit(status, dungeon, floor);
    return RunFloorLimit({.dungeon = dungeon, .floor = floor + 1, .limit = game, .fixed = FixedLimitFloor(dungeon, floor)});
}

} // namespace

int FloorLimit(const CDngStatusData &status, int dungeon, int floor) {
    if (dungeon < 0 || dungeon >= static_cast<int>(kFixedMapFloors.size()) || floor < 0) {
        return RES_LIMIT_ZONE_NONE;
    }
    for (const FixedLimit &fixed : kFixedLimits) {
        if (fixed.dungeon == dungeon && fixed.floor == floor) {
            return fixed.limit;
        }
    }
    for (const int fixed_map : kFixedMapFloors[dungeon]) {
        if (fixed_map == floor) {
            return RES_LIMIT_ZONE_NONE;
        }
    }
    if (floor >= static_cast<int>(std::size(status.res_limit_zone_id[dungeon]))) {
        return RES_LIMIT_ZONE_NONE;
    }
    // char is unsigned on arm64, where -1 would come back as 255.
    return static_cast<signed char>(status.res_limit_zone_id[dungeon][floor]);
}

int FloorLimitMessage(int limit, int &insert) {
    insert = -1;
    // As CDngMessageMan::LimmitZone picks them; a character's name is message 0x32 on.
    if (limit >= RES_LIMIT_ZONE_TOAN && limit <= RES_LIMIT_ZONE_OSMOND) {
        insert = 0x32 + limit;
        return 0xB;
    }
    if (limit == RES_LIMIT_ZONE_NO_WEAPON_CHANGE) {
        return 0xD;
    }
    if (limit == RES_LIMIT_ZONE_THIRST) {
        return 0xE;
    }
    return -1;
}

void AskFloorLimit(CDngStatusData &status) {
    g_asked = {};
    const int dungeon = status.cur_georama;
    const int floor = status.cur_floor;
    if (!FloorLimitHook().Active() || dungeon < 0 || dungeon >= static_cast<int>(kFixedMapFloors.size()) || floor < 0) {
        return;
    }
    const int game = FloorLimit(status, dungeon, floor);
    const int limit = Asking(status, dungeon, floor);
    if (limit == game) {
        return;
    }
    // Set before the floor is built, which reads it (a character's door); a fixed floor's script sets its own after, which this stands in for.
    status.res_limit_zone_current = limit;
    g_asked = {.dungeon = dungeon, .floor = floor, .game = game, .limit = limit, .fixed = FixedLimitFloor(dungeon, floor)};
}

int ScriptedFloorLimit(const CDngStatusData &status, int scripted) {
    if (g_asked.fixed && g_asked.dungeon == status.cur_georama && g_asked.floor == status.cur_floor && scripted == g_asked.game) {
        return g_asked.limit;
    }
    return scripted;
}

int ShownFloorLimit(const CDngStatusData &status, int dungeon, int floor) {
    if (!FloorLimitHook().Active() || dungeon < 0 || dungeon >= static_cast<int>(g_shown.size()) || floor < 0 ||
        floor >= static_cast<int>(g_shown[0].size()) || FixedMapFloor(dungeon, floor)) {
        return FloorLimit(status, dungeon, floor);
    }
    // Asked again where the handlers changed (a script's added or gone) while the select is open.
    if (!g_shown_valid || g_shown_handlers != FloorLimitHook().Signature()) {
        g_shown_handlers = FloorLimitHook().Signature();
        for (auto &row : g_shown) {
            row.fill(-2);
        }
        g_shown_valid = true;
    }
    signed char &shown = g_shown[dungeon][floor];
    if (shown == -2) {
        shown = static_cast<signed char>(Asking(status, dungeon, floor));
    }
    return shown;
}

void ForgetShownLimits() {
    g_shown_valid = false;
}

} // namespace dc::dungeon
