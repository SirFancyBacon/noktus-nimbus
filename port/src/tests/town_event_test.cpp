#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <format>
#include <iterator>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "dataalloc.hpp"
#include "ebattle.hpp"
#include "edit.hpp"
#include "editloop.hpp"
#include "editloop3.hpp"
#include "hooks/hooks.hpp"
#include "itemdata.hpp"
#include "platform/mod_report.hpp"
#include "quest/host.hpp"
#include "runscript.hpp"
#include "town/hooks.hpp"

namespace dc::test {

using namespace dc::platform;
using town::EventReason;

namespace {

std::vector<mod_report::Entry> Problems() {
    std::vector<mod_report::Entry> found;
    std::ranges::copy_if(mod_report::Entries(), std::back_inserter(found), [](const mod_report::Entry &entry) { return entry.kind == mod_report::Kind::Problem; });
    return found;
}

bool HasTwo(int program) {
    return program == 130 || program == 140;
}

bool HasAll(int /*program*/) {
    return true;
}

bool HasAllBut150(int program) {
    return program != 150;
}

bool NoTalk(int /*program*/) {
    return false;
}

// Program 177 is a villager's own talk program.
bool Talk177(int program) {
    return program == 177;
}

// Program 140 is another door's.
bool Door140(int program) {
    return program == 140;
}

// A script of programs 130 and 140, with no villager's talk program among them, and a door that starts 140.
const town::EventPrograms &TwoPrograms() {
    static const town::EventPrograms programs{.has = HasTwo, .talk = NoTalk, .door = Door140};
    return programs;
}

// The hook starts afresh (no handlers, nothing latched, no refusal said), and its handlers, which hold a test's locals, are
// taken away however the test ends.
struct Cleared {
    Cleared() {
        town::ForgetEventStarts();
        mod_report::Clear();
    }

    ~Cleared() {
        town::EventStartHook().Clear();
        town::ForgetEventStarts();
        mod_report::Clear();
    }

    Cleared(const Cleared &) = delete;
    Cleared &operator=(const Cleared &) = delete;
};

// A loaded script of two programs, 130 and 140, as EdEventScript's program table reads it (RS_PROG_HEADER, then RS_PROGDATA).
void LoadTwoPrograms() {
    static std::array<int, 9> script = {0, 0, 0, 5 * static_cast<int>(sizeof(int)), 2, 130, 0, 140, 0};
    game::EdEventScript.reload(reinterpret_cast<game::RS_PROG_HEADER *>(script.data()));
}

const char *OutcomeWord(town::EventOutcome outcome) {
    switch (outcome) {
        case town::EventOutcome::Running:
            return "running";
        case town::EventOutcome::Ended:
            return "ended";
        case town::EventOutcome::Missing:
            return "missing";
    }
    return "";
}

} // namespace

TEST(TownEventStart, EachReasonTakesACancelAndAChangeOrNot) {
    struct Expected {
        EventReason reason;
        bool        cancel;
        bool        change;
    };

    // The owner's choices (roadmap E1, E3, T1): the story and the player's place refuse both; talks may only be cancelled, and a
    // villager speaking first (mostly the story's) not even that, as vanilla:dialog.talk refuses it; what's asked
    // each frame the player stands there may only be cancelled, as a changed program would start again the frame it ended; a door
    // may take only another door's program, and the debug paths any.
    const std::vector<Expected> table = {
        {EventReason::Arrival,         false, false},
        {EventReason::InteriorArrival, false, false},
        {EventReason::LeaveInterior,   false, false},
        {EventReason::Talk,            true,  false},
        {EventReason::AutoTalk,        false, false},
        {EventReason::TalkChoice,      true,  false},
        {EventReason::ItemShown,       true,  false},
        {EventReason::Hour,            false, false},
        {EventReason::Gate,            true,  false},
        {EventReason::Door,            true,  true },
        {EventReason::Spot,            true,  false},
        {EventReason::Ladder,          false, false},
        {EventReason::Ground,          true,  false},
        {EventReason::Poly,            true,  false},
        {EventReason::PartCompleted,   false, false},
        {EventReason::GeoramaMenu,     true,  false},
        {EventReason::TownComplete,    false, false},
        {EventReason::StoryRequest,    false, false},
        {EventReason::Chain,           false, false},
        {EventReason::MapJump,         false, false},
        {EventReason::Fishing,         false, false},
        {EventReason::Debug,           true,  true },
    };
    ASSERT_EQ(table.size(), static_cast<std::size_t>(EventReason::Debug) + 1) << "every reason is listed";
    for (const Expected &one : table) {
        EXPECT_EQ(town::CancelAllowed(one.reason), one.cancel) << static_cast<int>(one.reason);
        EXPECT_EQ(town::ChangeAllowed(one.reason), one.change) << static_cast<int>(one.reason);
    }
}

TEST(TownEventStart, AChangedProgramMustBeOneTheReasonMayChangeTo) {
    using town::ChangeCheck;
    // A door: only another door's program.
    const town::EventStart door{.reason = EventReason::Door, .program = 130};
    EXPECT_EQ(town::CheckChange(door, 130, TwoPrograms()), ChangeCheck::Same);
    EXPECT_EQ(town::CheckChange(door, 140, TwoPrograms()), ChangeCheck::Kept);
    EXPECT_EQ(town::CheckChange(door, 150, TwoPrograms()), ChangeCheck::NoProgram) << "a program the script lacks";
    EXPECT_EQ(town::CheckChange(door, 0, TwoPrograms()), ChangeCheck::NoProgram);
    EXPECT_EQ(town::CheckChange(door, -1, TwoPrograms()), ChangeCheck::NoProgram);
    const town::EventPrograms any{.has = HasAll, .talk = Talk177, .door = Door140};
    for (const int other : {130 + 1, 300, 0x100, 210, 177}) {
        EXPECT_EQ(town::CheckChange(door, other, any), ChangeCheck::NotADoors) << other;
    }
    EXPECT_EQ(town::CheckChange(door, game::kEventItemGet, any), ChangeCheck::NoProgram) << "the port's item-get program";

    // The debug paths: any program the script has, but those the reserved list and the villagers' talks hold.
    const town::EventStart debug{.reason = EventReason::Debug, .program = 150};
    EXPECT_EQ(town::CheckChange(debug, 300, any), ChangeCheck::Kept);
    EXPECT_EQ(town::CheckChange(debug, 130, any), ChangeCheck::Kept);
    for (const int reserved : {128, 0x83, 0xB, 0x84, 0x85, 0x86, 0x100, 200, 250, 299}) {
        EXPECT_EQ(town::CheckChange(debug, reserved, any), ChangeCheck::Reserved) << reserved;
        EXPECT_TRUE(town::ReservedProgram(reserved)) << reserved;
    }
    EXPECT_EQ(town::CheckChange(debug, 177, any), ChangeCheck::Reserved) << "a villager's own talk program";
    for (const int free : {130, 150, 199, 300}) {
        EXPECT_FALSE(town::ReservedProgram(free)) << free;
    }

    // Every other reason refuses a change.
    for (const EventReason reason : {EventReason::Talk, EventReason::Gate, EventReason::Spot, EventReason::Ground, EventReason::Poly, EventReason::GeoramaMenu}) {
        const town::EventStart start{.reason = reason, .program = 130};
        EXPECT_EQ(town::CheckChange(start, 140, any), ChangeCheck::Refused) << static_cast<int>(reason);
    }
}

TEST(TownEventStart, NoHandlerLeavesTheStartAsTheGamesAndTheLastWordWins) {
    const Cleared                   cleared;
    hooks::Event<town::EventStart> &hook = town::EventStartHook();
    ASSERT_FALSE(hook.Active()) << "no handler: the one branch";

    town::EventStart start{.map = 0, .reason = EventReason::Door, .program = 130};
    EXPECT_TRUE(town::EventStartGoesAhead(start, TwoPrograms()));
    EXPECT_EQ(start.program, 130);
    EXPECT_TRUE(start.can_cancel);
    EXPECT_TRUE(start.can_change);

    std::vector<std::string> heard;
    hook.AddBefore(
        [&](town::EventStart &told) {
            heard.push_back("first");
            told.cancelled = true;
            told.program = 140;
            // Not outputs: the game keeps its own.
            told.reason = EventReason::Debug;
            told.map = 3;
        },
        5, "first");
    hook.AddBefore(
        [&](town::EventStart &told) {
            heard.push_back(std::format("second sees {}", told.program));
            told.cancelled = false;
        },
        0, "second");
    hook.AddAfter([&](const town::EventStart &told) { heard.push_back(std::format("after {} map {}", told.program, told.map)); }, 0, "after");
    hook.AddCancelled([&](const town::EventStart &) { heard.push_back("cancelled"); }, 0, "cancelled");

    // The second undoes the first's cancel and keeps its program.
    start = {.map = 0, .reason = EventReason::Door, .program = 130};
    EXPECT_TRUE(town::EventStartGoesAhead(start, TwoPrograms()));
    EXPECT_EQ(start.program, 140);
    EXPECT_EQ(start.reason, EventReason::Door);
    EXPECT_EQ(start.map, 0);
    town::EventStarted(start);
    EXPECT_EQ(heard, (std::vector<std::string>{"first", "second sees 140", "after 140 map 0"}));
    EXPECT_TRUE(Problems().empty());
}

TEST(TownEventStart, ACancelTheReasonRefusesGoesAheadAndIsSaidOnce) {
    const Cleared                   cleared;
    hooks::Event<town::EventStart> &hook = town::EventStartHook();
    std::vector<std::string>        heard;
    hook.AddBefore(
        [](town::EventStart &told) {
            told.cancelled = true;
            told.program = 140;
        },
        0, "cancels");
    hook.AddCancelled([&](const town::EventStart &told) { heard.push_back(std::format("cancelled {}", told.cancelled)); }, 0, "cancelled");

    // Arrival: neither cancelled nor changed, and said once a session.
    for (int i = 0; i < 2; i++) {
        town::EventStart start{.reason = EventReason::Arrival, .program = 130};
        EXPECT_TRUE(town::EventStartGoesAhead(start, TwoPrograms()));
        EXPECT_EQ(start.program, 130);
        EXPECT_FALSE(start.cancelled);
    }
    EXPECT_TRUE(heard.empty()) << "a refused cancel isn't heard as one";
    const std::vector<mod_report::Entry> problems = Problems();
    ASSERT_EQ(problems.size(), 2u) << "the cancel and the change, each once";
    EXPECT_TRUE(problems[0].message.contains("can't be cancelled")) << problems[0].message;
    EXPECT_TRUE(problems[1].message.contains("can't be changed")) << problems[1].message;

    // A talk: cancelled, and its cancelled handlers hear it so.
    town::EventStart talk{.reason = EventReason::Talk, .program = 0x100};
    EXPECT_FALSE(town::EventStartGoesAhead(talk, TwoPrograms()));
    EXPECT_TRUE(talk.cancelled);
    EXPECT_EQ(talk.program, 0x100);
    EXPECT_EQ(heard, (std::vector<std::string>{"cancelled true"}));
}

TEST(TownEventStart, AProgramTheChangeCantGiveLeavesTheGamesAndIsSaid) {
    const Cleared cleared;
    int           give = 150;
    town::EventStartHook().AddBefore([&](town::EventStart &told) { told.program = give; }, 0, "changes");
    const town::EventPrograms programs{.has = HasAllBut150, .talk = Talk177, .door = Door140};

    // A door given one the script lacks, then one no other door starts (the gate's, a map jump's arrival); the debug paths given
    // another reason's (the talk opener, a villager's talk program). Each refusal is said once.
    const std::vector<std::pair<EventReason, int>> given = {
        {EventReason::Door,  150  },
        {EventReason::Door,  130  },
        {EventReason::Door,  300  },
        {EventReason::Debug, 0x100},
        {EventReason::Debug, 177  },
    };
    for (const auto &[reason, program] : given) {
        give = program;
        town::EventStart start{.reason = reason, .program = 120};
        EXPECT_TRUE(town::EventStartGoesAhead(start, programs));
        EXPECT_EQ(start.program, 120) << program;
    }
    const std::vector<mod_report::Entry> problems = Problems();
    ASSERT_EQ(problems.size(), 3u);
    EXPECT_TRUE(problems[0].message.contains("isn't a program the script has")) << problems[0].message;
    EXPECT_TRUE(problems[1].message.contains("no other door here starts")) << problems[1].message;
    EXPECT_TRUE(problems[2].message.contains("another reason starts")) << problems[2].message;
}

TEST(TownEventStart, TheLatchHoldsTheSameAskingOnConsecutiveFrames) {
    town::EventLatch       latch;
    const town::Asked      gate{.reason = EventReason::Gate, .program = 130};
    const town::EventStart decided{.reason = EventReason::Gate, .program = 140, .cancelled = true};
    EXPECT_EQ(latch.Held(gate, 10), nullptr) << "nothing kept yet";
    latch.Keep(gate, 10, decided);
    EXPECT_EQ(latch.Held(gate, 10), nullptr) << "the same frame isn't the next";
    const town::EventStart *held = latch.Held(gate, 11);
    ASSERT_NE(held, nullptr);
    EXPECT_TRUE(held->cancelled);
    EXPECT_EQ(held->program, 140);
    EXPECT_NE(latch.Held(gate, 12), nullptr) << "kept on, frame by frame";
    EXPECT_EQ(latch.Held(gate, 14), nullptr) << "a frame without it ends it";

    latch.Keep(gate, 20, decided);
    EXPECT_EQ(latch.Held({.reason = EventReason::Gate, .program = 131}, 21), nullptr) << "another program";
    latch.Keep(gate, 30, decided);
    EXPECT_EQ(latch.Held({.reason = EventReason::Spot, .program = 130}, 31), nullptr) << "another reason";
    latch.Keep(gate, 40, decided);
    EXPECT_EQ(latch.Held({.reason = EventReason::Gate, .system = true, .program = 130}, 41), nullptr) << "another script";
    latch.Keep(gate, 50, decided);
    EXPECT_EQ(latch.Held({.reason = EventReason::Gate, .interior = true, .program = 130}, 51), nullptr) << "in an interior";
    latch.Keep(gate, 60, decided);
    EXPECT_EQ(latch.Held({.reason = EventReason::Gate, .map = 3, .program = 130}, 61), nullptr) << "on another map";
    latch.Keep(gate, 70, decided);
    EXPECT_EQ(latch.Held({.reason = EventReason::Gate, .villager = 2, .program = 130}, 71), nullptr) << "another villager";
    latch.Keep(gate, 80, decided);
    latch.Clear();
    EXPECT_EQ(latch.Held(gate, 81), nullptr);
}

TEST(TownEventStart, TheGamesSideRunsTheProgramHandlersLeaveAndTellsTheOutcome) {
    const Cleared cleared;
    LoadTwoPrograms();
    std::vector<std::string>        heard;
    hooks::Event<town::EventStart> &hook = town::EventStartHook();
    hook.AddBefore(
        [](town::EventStart &told) {
            if (told.reason == EventReason::Debug) {
                told.program = 140;
            } else {
                told.cancelled = true;
            }
        },
        0, "before");
    hook.AddAfter([&](const town::EventStart &told) { heard.push_back(std::format("after {} {}", told.program, OutcomeWord(told.outcome))); }, 0, "after");

    // A debug program changed to one the loaded script has; the after handlers hear its first tick, once.
    int program = 130;
    EXPECT_TRUE(town::EventStartTakes({.reason = EventReason::Debug}, program));
    EXPECT_EQ(program, 140);
    town::EventStartRan(1);
    town::EventStartRan(1);
    EXPECT_EQ(heard, (std::vector<std::string>{"after 140 running"}));

    // An item shown, cancelled: its item is forgotten, and nothing is heard after.
    heard.clear();
    game::EventScriptSetItemGet(5);
    program = game::kEventItemGet;
    EXPECT_FALSE(town::EventStartTakes({.reason = EventReason::ItemShown}, program));
    EXPECT_EQ(game::EventScriptItemGet(), -1);
    town::EventStartRan(0);
    EXPECT_TRUE(heard.empty());
}

TEST(TownEventStart, ADoorTakesOnlyAnotherOpenDoorsProgram) {
    const Cleared cleared;
    LoadTwoPrograms();
    // Three door points as the town's step leaves them: an open door starting 130, a closed one starting 140, and the gate, also
    // given 140, whose program isn't a door's. Neither the closed door nor the gate offers its program.
    static std::array<game::ED_EVENT_POINT, 3> points{};
    points[0] = {.enabled = 1, .event_type = game::ED_EVENT_POINT_DOOR, .minimum_progress = 130};
    points[1] = {.enabled = 0, .event_type = game::ED_EVENT_POINT_DOOR, .minimum_progress = 140};
    points[2] = {.enabled = 1, .event_type = game::ED_EVENT_POINT_DOOR, .minimum_progress = 140};
    std::ranges::copy(std::string_view("dungeon"), points[2].destination);
    game::EdMoveCharaInfo.points = points.data();
    game::EdMoveCharaInfo.point_count = static_cast<int>(points.size());
    game::EdMoveCharaInfo.time = 12.0f;

    int give = 140;
    town::EventStartHook().AddBefore([&](town::EventStart &told) { told.program = give; }, 0, "changes");
    int program = 130;
    EXPECT_TRUE(town::EventStartTakes({.reason = EventReason::Door}, program));
    EXPECT_EQ(program, 130) << "140 only behind a closed door and the gate";

    points[1].enabled = 1;
    program = 130;
    EXPECT_TRUE(town::EventStartTakes({.reason = EventReason::Door}, program));
    EXPECT_EQ(program, 140) << "another open door's";
    game::EdMoveCharaInfo.points = nullptr;
    game::EdMoveCharaInfo.point_count = 0;
}

TEST(TownEventStart, ACancelledTalkReleasesTheMayorsHold) {
    const Cleared cleared;
    LoadTwoPrograms();
    town::EventStartHook().AddBefore([](town::EventStart &told) { told.cancelled = true; }, 0, "cancels");
    // The talk with Norune's Mayor holds his supplies back from his script until its first tick, which a cancel never brings.
    quest::QuestHostTalkStarting(0, 13);
    ASSERT_EQ(quest::QuestHostPlayerAllItemCheck(game::ITEM_BREAD), 1) << "held";
    int program = 0x100;
    EXPECT_FALSE(town::EventStartTakes({.reason = EventReason::Talk}, program));
    EXPECT_EQ(quest::QuestHostPlayerAllItemCheck(game::ITEM_BREAD), 0) << "released";

    // A villager speaking first isn't cancelled: the program goes ahead, and the hold stays for its first tick to end.
    quest::QuestHostTalkStarting(0, 13);
    program = 0x100;
    EXPECT_TRUE(town::EventStartTakes({.reason = EventReason::AutoTalk}, program));
    EXPECT_EQ(quest::QuestHostPlayerAllItemCheck(game::ITEM_BREAD), 1) << "still held";
    quest::QuestHostTalkOpened();
}

TEST(TownEventStart, EdEventInitTakesTheGamesPathForACancelAndOnlyTownsAskTheHook) {
    const Cleared cleared;
    // A script with no programs: whatever's asked is missing, and nothing runs.
    alignas(16) static std::array<int, 8>          script = {0, 0, 0, 6 * static_cast<int>(sizeof(int)), 0, 0, 0, 0};
    alignas(16) static std::array<u_char, 0x10000> memory{};
    game::CDataAlloc2<1>                           arena;
    arena.base = memory.data();
    arena.buffer = memory.data();
    arena.used = 0;
    arena.limit = static_cast<int>(memory.size() / 16);
    char *data = reinterpret_cast<char *>(script.data());
    ASSERT_EQ(game::EdSetEventScript(data, nullptr, &arena), 1);

    // No handler: the game's path for a program the script lacks.
    const town::EventAsk talk{.reason = EventReason::Talk};
    game::simple_event = 0;
    EXPECT_EQ(game::EdEventInit(999, &arena, data, &talk), 0);
    EXPECT_EQ(game::simple_event, 1);

    std::vector<std::string>        heard;
    hooks::Event<town::EventStart> &hook = town::EventStartHook();
    hook.AddBefore(
        [&](town::EventStart &told) {
            // The hook comes after the event's resets: a return code left from an earlier talk is gone.
            heard.push_back(std::format("before {} return {}", told.program, static_cast<int>(game::EdEventInfo.return_code)));
            told.cancelled = told.reason == EventReason::Talk;
        },
        0, "before");
    hook.AddAfter([&](const town::EventStart &told) { heard.push_back(std::format("after {} {}", told.program, OutcomeWord(told.outcome))); }, 0, "after");

    // The dungeon's system programs give no ask: they never reach the hook.
    EXPECT_EQ(game::EdEventInit(999, &arena, data), 0);
    EXPECT_TRUE(heard.empty());

    // A cancelled talk: nothing runs, the simple path, and the return code left from an earlier talk doesn't stand, so the take opens
    // no talk.
    game::EdEventInfo.return_code = game::ED_EVENT_RETURN_TALK;
    game::simple_event = 0;
    EXPECT_EQ(game::EdEventInit(0x100, &arena, data, &talk), 0);
    EXPECT_EQ(game::simple_event, 1);
    EXPECT_EQ(game::EdEventInfo.return_code, game::ED_EVENT_RETURN_NONE);
    EXPECT_EQ(heard, (std::vector<std::string>{"before 256 return 0"}));

    // A door that goes ahead: its program is missing, and the after handlers hear so.
    heard.clear();
    game::EdEventInfo.return_code = game::ED_EVENT_RETURN_TALK;
    const town::EventAsk door{.reason = EventReason::Door};
    EXPECT_EQ(game::EdEventInit(999, &arena, data, &door), 0);
    EXPECT_EQ(heard, (std::vector<std::string>{"before 999 return 0", "after 999 missing"}));
}

} // namespace dc::test
