// vanilla:world.map_jump (world/hooks.hpp).
#include <gtest/gtest.h>

#include <format>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "app/gameloop.hpp"
#include "battlemenu.hpp"
#include "editloop.hpp"
#include "gamemode.hpp"
#include "main.hpp"
#include "mainselect.hpp"
#include "platform/mod_report.hpp"
#include "savedata.hpp"
#include "world/hooks.hpp"
#include "world/transition.hpp"

namespace dc::test {

using namespace dc::app;
using namespace dc::game;
using namespace dc::platform;
using world::JumpReason;
using world::MapJumpRequest;

namespace {

std::vector<mod_report::Entry> Problems() {
    std::vector<mod_report::Entry> found;
    for (const mod_report::Entry &entry : mod_report::Entries()) {
        if (entry.kind == mod_report::Kind::Problem) {
            found.push_back(entry);
        }
    }
    return found;
}

std::string Told(const char *half, const MapJumpRequest &jump) {
    return std::format("{} {} {}->{} event {}{}", half, world::JumpReasonName(jump.reason), jump.from, jump.to, jump.event, jump.cancelled ? " cancelled" : "");
}

// A save in Norune with the world map held (the first dungeon cleared), Matataki and the Divine Beast Cave reached, and the game's
// map numbers as a town leaves them.
class MapJumpTest : public ::testing::Test {
protected:
    alignas(64) static inline CSaveData save;
    CSaveData               *saved_data = nullptr;
    std::vector<std::string> heard;

    void SetUp() override {
        mod_report::Clear();
        saved_data = SaveData;
        save.Initialize();
        SaveData = &save;
        save.VisitMap(0, 1);
        save.VisitMap(1, 1);
        save.QuestDungeon(0, 1);
        save.GetDngStatus()->special_flag_238 = 1;
        EdInteriorFlag = 0;
        MapNo = 0;
        OldMapNo = -1;
        NextMapNo = -1;
        StartEventNo = -1;
    }

    void TearDown() override {
        world::MapJumpHook().Clear();
        world::ForgetMapJump();
        SaveData = saved_data;
        mod_report::Clear();
    }

    // After and cancelled handlers that write down what they hear.
    void Listen() {
        world::MapJumpHook().AddAfter([this](const MapJumpRequest &jump) { heard.push_back(Told("after", jump)); }, 0, "test");
        world::MapJumpHook().AddCancelled([this](const MapJumpRequest &jump) { heard.push_back(Told("cancelled", jump)); }, 0, "test");
    }
};

} // namespace

TEST(MapJumpHook, OnlyTheWorldMapAndScriptsCancelAndOnlyTheyAndTheGateChange) {
    EXPECT_TRUE(world::MapJumpRules(JumpReason::WorldMap).cancel);
    EXPECT_TRUE(world::MapJumpRules(JumpReason::WorldMap).change);
    EXPECT_TRUE(world::MapJumpRules(JumpReason::Script).cancel) << "a script's transition, as the Move menu's";
    EXPECT_TRUE(world::MapJumpRules(JumpReason::Script).change);
    EXPECT_EQ(world::JumpReasonName(JumpReason::Script), "script");
    EXPECT_EQ(world::JumpReasonName(JumpReason::Other), "other");
    EXPECT_FALSE(world::MapJumpRules(JumpReason::DungeonGate).cancel);
    EXPECT_TRUE(world::MapJumpRules(JumpReason::DungeonGate).change);
    for (const JumpReason reason : {JumpReason::Event, JumpReason::Escape, JumpReason::LeaveDungeon, JumpReason::GameOver, JumpReason::Load, JumpReason::Title,
                                    JumpReason::Reload, JumpReason::Developer, JumpReason::Other}) {
        EXPECT_FALSE(world::MapJumpRules(reason).cancel) << world::JumpReasonName(reason);
        EXPECT_FALSE(world::MapJumpRules(reason).change) << world::JumpReasonName(reason);
    }
    EXPECT_EQ(world::JumpReasonName(JumpReason::LeaveDungeon), "leave_dungeon");
    // The world map's places: towns, fields and dungeons; the Demon Shaft is its field, 60, not 206.
    EXPECT_EQ(world::WorldPlace(0), WORLD_PLACE_NORUNE);
    EXPECT_EQ(world::WorldPlace(200), WORLD_PLACE_DIVINE_BEAST_CAVE);
    EXPECT_EQ(world::WorldPlace(60), WORLD_PLACE_DEMON_SHAFT);
    for (const int map : {206, 99, 300, 400, 800, 801, 1000, -1}) {
        EXPECT_EQ(world::WorldPlace(map), -1) << map;
    }
}

TEST(MapJumpHook, ResolveKeepsOnlyWhatTheReasonLets) {
    const auto           open = [](int map) { return map != 3; };
    const MapJumpRequest world_map{.from = 0, .to = 1, .reason = JumpReason::WorldMap, .can_cancel = true, .can_change = true};
    MapJumpRequest       told = world_map;
    told.cancelled = true;
    EXPECT_FALSE(world::ResolveMapJump(world_map, told, open).go);
    told = world_map;
    told.to = 201;
    EXPECT_EQ(world::ResolveMapJump(world_map, told, open).to, 201);
    // Not a world place, or one the world map doesn't offer now: the game's.
    for (const int map : {206, 99, 300, 800, 3}) {
        told.to = map;
        const world::JumpAnswer answer = world::ResolveMapJump(world_map, told, open);
        EXPECT_TRUE(answer.go);
        EXPECT_EQ(answer.to, 1) << map;
    }
    // A gate changes but doesn't cancel; a story, an escape or a game over does neither.
    MapJumpRequest gate{.from = 0, .to = 200, .reason = JumpReason::DungeonGate};
    told = gate;
    told.to = 0;
    told.cancelled = true;
    EXPECT_TRUE(world::ResolveMapJump(gate, told, open).go);
    EXPECT_EQ(world::ResolveMapJump(gate, told, open).to, 0);
    for (const JumpReason reason : {JumpReason::Event, JumpReason::Escape, JumpReason::GameOver}) {
        const MapJumpRequest game{.from = 200, .to = 0, .reason = reason};
        told = game;
        told.to = 1;
        told.cancelled = true;
        const world::JumpAnswer answer = world::ResolveMapJump(game, told, open);
        EXPECT_TRUE(answer.go);
        EXPECT_EQ(answer.to, 0);
    }
}

TEST_F(MapJumpTest, NoHandlerIsRetailsMapJump) {
    ASSERT_FALSE(world::MapJumpHook().Active());
    EXPECT_TRUE(world::RequestMapJump(3, 300, JumpReason::Event));
    EXPECT_EQ(NextMapNo, 3);
    EXPECT_EQ(StartEventNo, 300);
    EXPECT_EQ(world::AskMapJump(42, -1, JumpReason::WorldMap), std::optional<int>(42));
    GameFollowMapJump();
    EXPECT_EQ(MapNo, 3);
    EXPECT_EQ(OldMapNo, 0);
}

TEST_F(MapJumpTest, TheWorldMapIsCancelledUnlessTheLastWordUndoesIt) {
    Listen();
    world::MapJumpHook().AddBefore(
        [this](MapJumpRequest &jump) {
            heard.push_back(Told("before", jump) + (jump.can_cancel ? " can cancel" : ""));
            jump.cancelled = true;
            jump.event = 77; // not an output: the game keeps its own
        },
        5, "first");
    EXPECT_FALSE(world::RequestMapJump(1, -1, JumpReason::WorldMap));
    EXPECT_EQ(NextMapNo, -1) << "cancelled: NextMapNo untouched";
    EXPECT_EQ(heard, (std::vector<std::string>{"before world_map 0->1 event -1 can cancel", "cancelled world_map 0->1 event -1 cancelled"}));
    // Nothing to follow: the after handlers hear nothing.
    heard.clear();
    GameFollowMapJump();
    EXPECT_TRUE(heard.empty());

    // A later handler undoes the cancel: it goes ahead, and is heard once taken.
    world::MapJumpHook().AddBefore([](MapJumpRequest &jump) { jump.cancelled = false; }, -1, "undo");
    EXPECT_TRUE(world::RequestMapJump(1, -1, JumpReason::WorldMap));
    EXPECT_EQ(NextMapNo, 1);
    EXPECT_EQ(StartEventNo, -1);
    heard.clear();
    GameFollowMapJump();
    EXPECT_EQ(heard, (std::vector<std::string>{"after world_map 0->1 event -1"}));
}

TEST_F(MapJumpTest, AJumpThatCantBeCancelledGoesAheadAndIsHeardTaken) {
    Listen();
    world::MapJumpHook().AddBefore(
        [](MapJumpRequest &jump) {
            jump.cancelled = true;
            jump.to = 1;
        },
        0, "stop");
    MapNo = 203;
    for (const JumpReason reason : {JumpReason::GameOver, JumpReason::Event, JumpReason::Escape}) {
        heard.clear();
        NextMapNo = -1;
        MapNo = 203;
        EXPECT_TRUE(world::RequestMapJump(3, -1, reason));
        EXPECT_EQ(NextMapNo, 3) << world::JumpReasonName(reason);
        GameFollowMapJump();
        EXPECT_EQ(heard, (std::vector<std::string>{std::format("after {} 203->3 event -1", world::JumpReasonName(reason))}));
    }
    // A load from the title asks too, and goes ahead.
    heard.clear();
    MapNo = 800;
    NextMapNo = -1;
    EXPECT_TRUE(world::RequestMapJump(2, -1, JumpReason::Load));
    EXPECT_EQ(NextMapNo, 2);
}

TEST_F(MapJumpTest, AChangedMapHoldsOnlyForAPlaceTheWorldMapOffers) {
    Listen();
    int change_to = 200;
    world::MapJumpHook().AddBefore([&change_to](MapJumpRequest &jump) { jump.to = change_to; }, 0, "change");
    // The Divine Beast Cave has been entered: offered.
    EXPECT_TRUE(world::RequestMapJump(1, -1, JumpReason::WorldMap));
    EXPECT_EQ(NextMapNo, 200);
    GameFollowMapJump();
    EXPECT_EQ(heard, (std::vector<std::string>{"after world_map 0->200 event -1"}));
    EXPECT_EQ(main_select_menu_no, 0) << "the dungeon is followed from the map the hook left";

    // Not a place, or one not reached (Queens), or the Demon Shaft's dungeon number: the game's map.
    for (const int map : {206, 99, 300, 800, 2}) {
        MapNo = 0;
        NextMapNo = -1;
        change_to = map;
        EXPECT_TRUE(world::RequestMapJump(1, -1, JumpReason::WorldMap));
        EXPECT_EQ(NextMapNo, 1) << map;
    }
    // A story's jump keeps its map.
    change_to = 200;
    NextMapNo = -1;
    EXPECT_TRUE(world::RequestMapJump(1, 300, JumpReason::Event));
    EXPECT_EQ(NextMapNo, 1);
    EXPECT_EQ(StartEventNo, 300);
    // A gate may change to another place offered.
    MapNo = 1;
    NextMapNo = -1;
    change_to = 0;
    EXPECT_TRUE(world::RequestMapJump(201, -1, JumpReason::DungeonGate));
    EXPECT_EQ(NextMapNo, 0);
}

TEST_F(MapJumpTest, TheWorldMapOffersWhatItMarks) {
    // In Norune: not the place the player is in; Matataki reached, the Divine Beast Cave entered; Queens and the Wise Owl Forest not.
    EXPECT_FALSE(WorldMapOffers(WORLD_PLACE_NORUNE));
    EXPECT_TRUE(WorldMapOffers(WORLD_PLACE_MATATAKI));
    EXPECT_TRUE(WorldMapOffers(WORLD_PLACE_DIVINE_BEAST_CAVE));
    EXPECT_FALSE(WorldMapOffers(WORLD_PLACE_QUEENS));
    EXPECT_FALSE(WorldMapOffers(WORLD_PLACE_WISE_OWL_FOREST));
    EXPECT_FALSE(WorldMapOffers(-1));
    EXPECT_FALSE(WorldMapOffers(WORLD_PLACE_COUNT));
    MapNo = 1;
    EXPECT_TRUE(WorldMapOffers(WORLD_PLACE_NORUNE));
    EXPECT_FALSE(WorldMapOffers(WORLD_PLACE_MATATAKI));
}

TEST_F(MapJumpTest, MatatakiIsOfferedOnceTheWorldMapIsHeld) {
    save.VisitMap(1, -1);
    ASSERT_EQ(save.VisitMap(1, 0), 0);
    EXPECT_TRUE(WorldMapOffers(WORLD_PLACE_MATATAKI));
}

TEST_F(MapJumpTest, WorldMapOffersLeavesTheMenusPointersAsTheyWere) {
    alignas(64) static CSaveData other;
    CDngStatusData *const        status = other.GetDngStatus();
    BtlMenuSaveDataPt = &other;
    BtlMenuStatusPt = status;
    EXPECT_TRUE(WorldMapOffers(WORLD_PLACE_MATATAKI));
    EXPECT_EQ(BtlMenuSaveDataPt, &other);
    EXPECT_EQ(BtlMenuStatusPt, status);
    // Null before any menu has opened: read from the save all the same, and null again after.
    BtlMenuSaveDataPt = nullptr;
    BtlMenuStatusPt = nullptr;
    EXPECT_TRUE(WorldMapOffers(WORLD_PLACE_MATATAKI));
    EXPECT_EQ(BtlMenuSaveDataPt, nullptr);
    EXPECT_EQ(BtlMenuStatusPt, nullptr);
}

TEST_F(MapJumpTest, BeforeTheWorldMapIsHeldOrInAnInteriorNoPlaceIsOffered) {
    // Only the first dungeon's question: the world map isn't held yet.
    save.GetDngStatus()->special_flag_238 = 0;
    EXPECT_FALSE(WorldMapOffers(WORLD_PLACE_MATATAKI));
    EXPECT_FALSE(WorldMapOffers(WORLD_PLACE_DIVINE_BEAST_CAVE));
    world::MapJumpHook().AddBefore([](MapJumpRequest &jump) { jump.to = 1; }, 0, "change");
    EXPECT_TRUE(world::RequestMapJump(200, -1, JumpReason::WorldMap));
    EXPECT_EQ(NextMapNo, 200);
    // Travel locked: the first dungeon not yet entered.
    save.QuestDungeon(0, -1);
    ASSERT_EQ(save.QuestDungeon(0, 0), 0);
    EXPECT_FALSE(WorldMapOffers(WORLD_PLACE_MATATAKI));
    // In an interior, even with the world map held.
    save.QuestDungeon(0, 1);
    save.GetDngStatus()->special_flag_238 = 1;
    ASSERT_TRUE(WorldMapOffers(WORLD_PLACE_MATATAKI));
    EdInteriorFlag = 1;
    EXPECT_FALSE(WorldMapOffers(WORLD_PLACE_MATATAKI));
    EdInteriorFlag = 0;
}

TEST_F(MapJumpTest, TheSameJumpAskedAgainIsAskedOnce) {
    Listen();
    int asked = 0;
    world::MapJumpHook().AddBefore(
        [&asked](MapJumpRequest &jump) {
            asked++;
            if (jump.reason == JumpReason::WorldMap) {
                jump.to = 200;
            }
        },
        0, "count");
    // The town menu's world map, then its system program's _MAP_JUMP to the argument it was given.
    EXPECT_TRUE(world::RequestMapJump(1, -1, JumpReason::WorldMap));
    EXPECT_TRUE(world::RequestMapJump(NextMapNo, -1, JumpReason::Event));
    EXPECT_EQ(asked, 1);
    EXPECT_EQ(NextMapNo, 200);
    GameFollowMapJump();
    EXPECT_EQ(heard, (std::vector<std::string>{"after world_map 0->200 event -1"}));

    // The edge's world map asked as it closes, then the edge program's own _MAP_JUMP.
    asked = 0;
    heard.clear();
    MapNo = 0;
    NextMapNo = -1;
    EXPECT_EQ(world::AskMapJump(1, -1, JumpReason::WorldMap), std::optional<int>(200));
    EXPECT_EQ(NextMapNo, -1) << "asked, not made: the program makes it";
    EXPECT_TRUE(world::RequestMapJump(200, -1, JumpReason::Event));
    EXPECT_EQ(asked, 1);
    // A different map the second time is asked again, and the last wins.
    EXPECT_TRUE(world::RequestMapJump(3, -1, JumpReason::Event));
    EXPECT_EQ(asked, 2);
    EXPECT_EQ(NextMapNo, 3);
    GameFollowMapJump();
    EXPECT_EQ(heard, (std::vector<std::string>{"after event 0->3 event -1"}));

    // Dropped by the developer menu: a later request for the same map is asked again.
    asked = 0;
    EXPECT_EQ(world::AskMapJump(1, -1, JumpReason::WorldMap), std::optional<int>(200));
    world::ForgetMapJump();
    EXPECT_TRUE(world::RequestMapJump(200, -1, JumpReason::Event));
    EXPECT_EQ(asked, 2);
}

TEST_F(MapJumpTest, TheEdgesCancelIsRetailsStay) {
    Listen();
    int asked = 0;
    world::MapJumpHook().AddBefore(
        [&asked](MapJumpRequest &jump) {
            asked++;
            jump.cancelled = true;
        },
        0, "stay");
    EXPECT_EQ(world::AskMapJump(1, -1, JumpReason::WorldMap), std::nullopt);
    EXPECT_EQ(heard, (std::vector<std::string>{"cancelled world_map 0->1 event -1 cancelled"}));
    EXPECT_EQ(NextMapNo, -1);
    // The program is given the town the player is in; its own _MAP_JUMP to it isn't asked, and the town loading again isn't told.
    EXPECT_EQ(world::StayAfterCancel(), 0);
    EXPECT_TRUE(world::RequestMapJump(0, -1, JumpReason::Event));
    EXPECT_EQ(asked, 1);
    EXPECT_EQ(NextMapNo, 0);
    GameFollowMapJump();
    EXPECT_EQ(heard, (std::vector<std::string>{"cancelled world_map 0->1 event -1 cancelled"}));
    // With no handler, the stay is only the map.
    world::MapJumpHook().Clear();
    EXPECT_EQ(world::StayAfterCancel(), 0);
}

TEST_F(MapJumpTest, AJumpAskedByAHandlerSkipsTheHandlersAndAFailingOneIsSwitchedOff) {
    Listen();
    bool world_map = true;
    bool story = false;
    int  asked = 0;
    world::MapJumpHook().AddBefore(
        [&](MapJumpRequest &) {
            asked++;
            world_map = world::RequestMapJump(2, -1, JumpReason::WorldMap);
            story = world::RequestMapJump(4, -1, JumpReason::Event);
        },
        5, "nested");
    world::MapJumpHook().AddBefore([](MapJumpRequest &) { throw std::runtime_error("broken"); }, 0, "broken");
    EXPECT_TRUE(world::RequestMapJump(1, -1, JumpReason::WorldMap));
    EXPECT_EQ(asked, 1) << "the nested requests didn't reach the handlers";
    EXPECT_FALSE(world_map) << "one that can be cancelled is refused";
    EXPECT_TRUE(story) << "one that can't is made, its caller ending its loop";
    EXPECT_EQ(NextMapNo, 1) << "the outer request's map, made last";
    const std::vector<mod_report::Entry> problems = Problems();
    ASSERT_EQ(problems.size(), 3u);
    EXPECT_TRUE(problems[0].message.contains("refused")) << problems[0].message;
    EXPECT_TRUE(problems[1].message.contains("made without asking them")) << problems[1].message;
    EXPECT_TRUE(problems[2].message.contains("broken")) << problems[2].message;
    // An after handler's story jump is refused and reported: the jump just taken keeps its arrival program.
    world::MapJumpHook().AddAfter([&story](const MapJumpRequest &) { story = world::RequestMapJump(4, -1, JumpReason::Event); }, 0, "late");
    story = true;
    StartEventNo = 300;
    GameFollowMapJump();
    EXPECT_FALSE(story);
    EXPECT_EQ(NextMapNo, 1);
    EXPECT_EQ(StartEventNo, 300);
    EXPECT_EQ(asked, 1);
    ASSERT_EQ(Problems().size(), 4u);
    EXPECT_TRUE(Problems()[3].message.contains("refused")) << Problems()[3].message;
}

TEST_F(MapJumpTest, ACancelledHandlerCantSetAJumpWhileThePlayerStays) {
    bool made = true;
    world::MapJumpHook().AddBefore([](MapJumpRequest &jump) { jump.cancelled = true; }, 0, "stay");
    world::MapJumpHook().AddCancelled([&made](const MapJumpRequest &) { made = world::RequestMapJump(4, -1, JumpReason::Event); }, 0, "late");
    EXPECT_FALSE(world::RequestMapJump(1, -1, JumpReason::WorldMap));
    EXPECT_FALSE(made);
    EXPECT_EQ(NextMapNo, -1);
    ASSERT_EQ(Problems().size(), 1u);
    EXPECT_TRUE(Problems()[0].message.contains("refused")) << Problems()[0].message;
}

TEST_F(MapJumpTest, ANotedJumpsHandlersCantSetAnotherJump) {
    // A load or a developer's jump is only told: no caller's loop ends after it, so a jump its handlers ask for is refused, and no
    // arrival program is left for the town it reached.
    bool made = true;
    world::MapJumpHook().AddBefore([&made](MapJumpRequest &) { made = world::RequestMapJump(3, 300, JumpReason::Event); }, 0, "late");
    StartEventNo = -1;
    world::NoteMapJump(203, 2, JumpReason::Developer);
    EXPECT_FALSE(made);
    EXPECT_EQ(StartEventNo, -1);
    ASSERT_EQ(Problems().size(), 1u);
    EXPECT_TRUE(Problems()[0].message.contains("refused")) << Problems()[0].message;
}

TEST_F(MapJumpTest, AJumpTakenWithNoRequestHeardIsOther) {
    // Asked while no handler ran: nothing was recorded.
    EXPECT_TRUE(world::RequestMapJump(200, -1, JumpReason::DungeonGate));
    Listen();
    GameFollowMapJump();
    EXPECT_EQ(heard, (std::vector<std::string>{"after other 0->200 event -1"}));
}

TEST_F(MapJumpTest, HandlersClearedWhileARequestWaitsLeaveNothingBehind) {
    int asked = 0;
    world::MapJumpHook().AddBefore([&asked](MapJumpRequest &) { asked++; }, 0, "count");
    EXPECT_EQ(world::AskMapJump(1, -1, JumpReason::WorldMap), std::optional<int>(1));
    world::MapJumpHook().Clear();
    // The program's jump with no handler: plain MapJump, and the follow forgets the request.
    EXPECT_TRUE(world::RequestMapJump(1, -1, JumpReason::Event));
    GameFollowMapJump();
    // Handlers again: the same map is a new jump, asked.
    Listen();
    world::MapJumpHook().AddBefore([&asked](MapJumpRequest &) { asked++; }, 0, "count");
    MapNo = 0;
    EXPECT_TRUE(world::RequestMapJump(1, -1, JumpReason::Event));
    EXPECT_EQ(asked, 2);
    GameFollowMapJump();
    EXPECT_EQ(heard, (std::vector<std::string>{"after event 0->1 event -1"}));
}

TEST_F(MapJumpTest, LoadsAndTheReloadAreToldAsTaken) {
    Listen();
    std::vector<std::string> before;
    world::MapJumpHook().AddBefore(
        [&before](MapJumpRequest &jump) {
            before.push_back(Told("before", jump) + (jump.can_cancel || jump.can_change ? " may" : " told only"));
            jump.cancelled = true;
        },
        0, "listen");
    // No jump to follow: nothing heard.
    GameFollowMapJump();
    EXPECT_TRUE(heard.empty());

    // The pause menu's Load: noted before MapNo moves, heard as taken once its loop has ended.
    world::NoteMapJump(203, 2, JumpReason::Load);
    MapNo = 2;
    EXPECT_TRUE(heard.empty());
    GameFollowMapJump();
    EXPECT_EQ(before, (std::vector<std::string>{"before load 203->2 event -1 told only"}));
    EXPECT_EQ(heard, (std::vector<std::string>{"after load 203->2 event -1"}));
    // Told once.
    heard.clear();
    GameFollowMapJump();
    EXPECT_TRUE(heard.empty());

    // The language reload: the same map again, uncancellable.
    EXPECT_TRUE(world::RequestMapJump(MapNo, -1, JumpReason::Reload));
    EXPECT_EQ(NextMapNo, 2);
    GameFollowMapJump();
    EXPECT_EQ(heard, (std::vector<std::string>{"after reload 2->2 event -1"}));
}

// A script's transition goes to the world map's own map for a place: the towns' numbers, the dungeons' from 200, the Demon Shaft's its
// field; Dark Heaven Castle isn't on it.
TEST(MapJumpHook, ATransitionGoesToTheWorldMapsMapForAPlace) {
    EXPECT_EQ(world::TransitionMap(false, 0), 0);
    EXPECT_EQ(world::TransitionMap(false, 4), 4);
    EXPECT_EQ(world::TransitionMap(false, 5), -1) << "Dark Heaven Castle";
    EXPECT_EQ(world::TransitionMap(true, 0), 200);
    EXPECT_EQ(world::TransitionMap(true, 5), 205);
    EXPECT_EQ(world::TransitionMap(true, 6), 60);
    EXPECT_EQ(world::TransitionMap(true, 7), -1);
    EXPECT_EQ(world::TransitionMap(false, -1), -1);
    for (int town = 0; town < 5; town++) {
        EXPECT_GE(world::WorldPlace(world::TransitionMap(false, town)), 0) << town;
    }
    for (int dungeon = 0; dungeon < 7; dungeon++) {
        EXPECT_GE(world::WorldPlace(world::TransitionMap(true, dungeon)), 0) << dungeon;
    }
}

} // namespace dc::test
