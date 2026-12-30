#include <gtest/gtest.h>

#include <algorithm>
#include <vector>

// The hooks (nlohmann/json) before the game headers, whose one-letter macros it cannot stand.
#include "dungeon/hooks.hpp"

#include "dngstatusdata.hpp"
#include "dungeon/limits.hpp"
#include "savedata.hpp"
#include "userstatus.hpp"

namespace dc::test {

using namespace dc::game;

namespace {

alignas(64) CSaveData g_save;

// A new game's status with no limit rolled, so a test rolls its own.
CDngStatusData &StatusWithoutRolls() {
    g_save.Initialize();
    CDngStatusData &status = *g_save.GetDngStatus();
    for (auto &zones : status.res_limit_zone_id) {
        std::ranges::fill(zones, static_cast<char>(RES_LIMIT_ZONE_NONE));
    }
    return status;
}

} // namespace

TEST(DungeonLimits, TheFloorsTheScriptsAlwaysLimitNeedNoRoll) {
    const CDngStatusData &status = StatusWithoutRolls();
    EXPECT_EQ(dungeon::FloorLimit(status, 0, 6), RES_LIMIT_ZONE_NO_WEAPON_CHANGE);
    EXPECT_EQ(dungeon::FloorLimit(status, 0, 10), RES_LIMIT_ZONE_XIAO);
    EXPECT_EQ(dungeon::FloorLimit(status, 1, 3), RES_LIMIT_ZONE_XIAO);
    EXPECT_EQ(dungeon::FloorLimit(status, 1, 11), RES_LIMIT_ZONE_GORO);
    EXPECT_EQ(dungeon::FloorLimit(status, 2, 4), RES_LIMIT_ZONE_XIAO);
    EXPECT_EQ(dungeon::FloorLimit(status, 2, 11), RES_LIMIT_ZONE_RUBY);
    EXPECT_EQ(dungeon::FloorLimit(status, 3, 4), RES_LIMIT_ZONE_GORO);
    EXPECT_EQ(dungeon::FloorLimit(status, 3, 12), RES_LIMIT_ZONE_UNGAGA);
    EXPECT_EQ(dungeon::FloorLimit(status, 4, 3), RES_LIMIT_ZONE_RUBY);
    EXPECT_EQ(dungeon::FloorLimit(status, 4, 10), RES_LIMIT_ZONE_OSMOND);
    // The Gallery of Time's 300 to 356 Years Ago call each character in turn.
    EXPECT_EQ(dungeon::FloorLimit(status, 5, 18), RES_LIMIT_ZONE_XIAO);
    EXPECT_EQ(dungeon::FloorLimit(status, 5, 19), RES_LIMIT_ZONE_GORO);
    EXPECT_EQ(dungeon::FloorLimit(status, 5, 20), RES_LIMIT_ZONE_RUBY);
    EXPECT_EQ(dungeon::FloorLimit(status, 5, 21), RES_LIMIT_ZONE_UNGAGA);
    EXPECT_EQ(dungeon::FloorLimit(status, 5, 22), RES_LIMIT_ZONE_OSMOND);
    EXPECT_EQ(dungeon::FloorLimit(status, 0, 0), RES_LIMIT_ZONE_NONE);
    EXPECT_EQ(dungeon::FloorLimit(status, 2, 5), RES_LIMIT_ZONE_NONE);
}

TEST(DungeonLimits, ARolledLimitShowsWhereTheFloorsScriptAppliesIt) {
    CDngStatusData &status = StatusWithoutRolls();
    status.res_limit_zone_id[1][5] = RES_LIMIT_ZONE_THIRST;
    status.res_limit_zone_id[4][2] = RES_LIMIT_ZONE_NO_WEAPON_CHANGE;
    EXPECT_EQ(dungeon::FloorLimit(status, 1, 5), RES_LIMIT_ZONE_THIRST);
    EXPECT_EQ(dungeon::FloorLimit(status, 4, 2), RES_LIMIT_ZONE_NO_WEAPON_CHANGE);

    // A fixed map's floor and the boss's never reach _SET_RES_LIMMIT_ZONE.
    status.res_limit_zone_id[1][8] = RES_LIMIT_ZONE_THIRST;
    status.res_limit_zone_id[2][17] = RES_LIMIT_ZONE_THIRST;
    EXPECT_EQ(dungeon::FloorLimit(status, 1, 8), RES_LIMIT_ZONE_NONE);
    EXPECT_EQ(dungeon::FloorLimit(status, 2, 17), RES_LIMIT_ZONE_NONE);

    // The script's own limit is set after the rolled one, and wins.
    status.res_limit_zone_id[1][3] = RES_LIMIT_ZONE_THIRST;
    EXPECT_EQ(dungeon::FloorLimit(status, 1, 3), RES_LIMIT_ZONE_XIAO);
    status.res_limit_zone_id[5][20] = RES_LIMIT_ZONE_NO_WEAPON_CHANGE;
    EXPECT_EQ(dungeon::FloorLimit(status, 5, 20), RES_LIMIT_ZONE_RUBY);

    EXPECT_EQ(dungeon::FloorLimit(status, 6, 0), RES_LIMIT_ZONE_NONE) << "the Demon Shaft has no limits";
    EXPECT_EQ(dungeon::FloorLimit(status, 1, -1), RES_LIMIT_ZONE_NONE);
    EXPECT_EQ(dungeon::FloorLimit(status, 1, 30), RES_LIMIT_ZONE_NONE);
}

TEST(DungeonLimits, EachLimitIsToldByTheMessageRetailShowsOnArrival) {
    int insert = 0;
    EXPECT_EQ(dungeon::FloorLimitMessage(RES_LIMIT_ZONE_XIAO, insert), 0xB);
    EXPECT_EQ(insert, 0x33) << "Xiao's name";
    EXPECT_EQ(dungeon::FloorLimitMessage(RES_LIMIT_ZONE_NO_WEAPON_CHANGE, insert), 0xD);
    EXPECT_EQ(insert, -1);
    EXPECT_EQ(dungeon::FloorLimitMessage(RES_LIMIT_ZONE_THIRST, insert), 0xE);
    EXPECT_EQ(dungeon::FloorLimitMessage(RES_LIMIT_ZONE_NONE, insert), -1);
}

TEST(DungeonLimits, AHandlersLimitIsSetAsTheFloorStartsAndStandsInForTheScriptsFixedOne) {
    CDngStatusData &status = StatusWithoutRolls();
    struct Cleared {
        ~Cleared() { dungeon::FloorLimitHook().Clear(); }
    } const cleared;

    // No handler: nothing changes.
    status.cur_georama = 1;
    status.cur_floor = 3;
    status.res_limit_zone_current = RES_LIMIT_ZONE_NONE;
    dungeon::AskFloorLimit(status);
    EXPECT_EQ(status.res_limit_zone_current, RES_LIMIT_ZONE_NONE);
    EXPECT_EQ(dungeon::ScriptedFloorLimit(status, RES_LIMIT_ZONE_XIAO), RES_LIMIT_ZONE_XIAO);

    std::vector<dungeon::FloorLimitAsk> asked;
    dungeon::FloorLimitHook().Add(
        [&asked](dungeon::FloorLimitAsk &ask) {
            asked.push_back(ask);
            if (ask.dungeon == 1 && ask.floor == 4) {
                ask.limit = RES_LIMIT_ZONE_NONE; // the forest's fourth floor, Xiao's, free
            } else if (ask.dungeon == 1 && ask.floor == 2) {
                ask.limit = RES_LIMIT_ZONE_THIRST;
            } else if (ask.dungeon == 1 && ask.floor == 5) {
                ask.limit = 7; // not a limit
            } else if (ask.dungeon == 1 && ask.floor == 6) {
                ask.limit = RES_LIMIT_ZONE_GORO; // a character's limit the game doesn't give
            }
        },
        0, "test");

    // The fixed floor: asked with the script's limit, set as it starts, and given in place of the script's own after.
    dungeon::AskFloorLimit(status);
    ASSERT_EQ(asked.size(), 1u);
    EXPECT_EQ(asked[0].limit, RES_LIMIT_ZONE_XIAO);
    EXPECT_TRUE(asked[0].fixed);
    EXPECT_EQ(status.res_limit_zone_current, RES_LIMIT_ZONE_NONE);
    EXPECT_EQ(dungeon::ScriptedFloorLimit(status, RES_LIMIT_ZONE_XIAO), RES_LIMIT_ZONE_NONE);
    EXPECT_EQ(dungeon::ScriptedFloorLimit(status, RES_LIMIT_ZONE_GORO), RES_LIMIT_ZONE_GORO) << "another limit than the fixed one is the script's";

    // A rolled floor: set as it starts; the script sets no fixed limit there, so one it set would be its own.
    status.cur_floor = 1;
    status.res_limit_zone_current = RES_LIMIT_ZONE_NONE;
    dungeon::AskFloorLimit(status);
    EXPECT_FALSE(asked.back().fixed);
    EXPECT_EQ(status.res_limit_zone_current, RES_LIMIT_ZONE_THIRST);
    EXPECT_EQ(dungeon::ScriptedFloorLimit(status, RES_LIMIT_ZONE_NONE), RES_LIMIT_ZONE_NONE);

    // A value that isn't a limit leaves the game's.
    status.cur_floor = 4;
    status.res_limit_zone_current = RES_LIMIT_ZONE_NONE;
    dungeon::AskFloorLimit(status);
    EXPECT_EQ(status.res_limit_zone_current, RES_LIMIT_ZONE_NONE);

    // A character's limit only as the game gives it.
    status.cur_floor = 5;
    dungeon::AskFloorLimit(status);
    EXPECT_EQ(status.res_limit_zone_current, RES_LIMIT_ZONE_NONE);

    // The Demon Shaft is never asked.
    const std::size_t before = asked.size();
    status.cur_georama = 6;
    status.cur_floor = 0;
    dungeon::AskFloorLimit(status);
    EXPECT_EQ(asked.size(), before);
}

TEST(DungeonLimits, TheFloorSelectAsksEachFloorOnceAnOpening) {
    CDngStatusData &status = StatusWithoutRolls();
    struct Cleared {
        ~Cleared() { dungeon::FloorLimitHook().Clear(); }
    } const cleared;
    EXPECT_EQ(dungeon::ShownFloorLimit(status, 1, 3), RES_LIMIT_ZONE_XIAO) << "no handler: the game's";

    int calls = 0;
    dungeon::FloorLimitHook().Add(
        [&calls](dungeon::FloorLimitAsk &ask) {
            calls++;
            ask.limit = RES_LIMIT_ZONE_THIRST;
        },
        0, "test");
    dungeon::ForgetShownLimits();
    for (int frame = 0; frame < 3; frame++) {
        EXPECT_EQ(dungeon::ShownFloorLimit(status, 1, 3), RES_LIMIT_ZONE_THIRST);
        EXPECT_EQ(dungeon::ShownFloorLimit(status, 1, 4), RES_LIMIT_ZONE_THIRST);
    }
    EXPECT_EQ(calls, 2);
    dungeon::ForgetShownLimits();
    dungeon::ShownFloorLimit(status, 1, 3);
    EXPECT_EQ(calls, 3);

    // A boss's floor, built from a fixed map, is never limited nor asked.
    EXPECT_EQ(dungeon::ShownFloorLimit(status, 1, 8), RES_LIMIT_ZONE_NONE);
    EXPECT_EQ(calls, 3);

    // A handler added while the select is open: each floor is asked again.
    dungeon::FloorLimitHook().Add([](dungeon::FloorLimitAsk &ask) { ask.limit = RES_LIMIT_ZONE_NO_WEAPON_CHANGE; }, -1, "later");
    EXPECT_EQ(dungeon::ShownFloorLimit(status, 1, 3), RES_LIMIT_ZONE_NO_WEAPON_CHANGE);
    EXPECT_EQ(calls, 4);
}

} // namespace dc::test
