#include "town/hooks.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstring>
#include <format>
#include <optional>
#include <print>
#include <set>
#include <string>
#include <string_view>
#include <utility>

#include "app/gameloop.hpp"
#include "ebattle.hpp"
#include "edit.hpp"
#include "editloop.hpp"
#include "editloop3.hpp"
#include "main.hpp"
#include "platform/mod_report.hpp"
#include "quest/host.hpp"
#include "runscript.hpp"

namespace dc::town {

namespace {

constexpr std::string_view kHook = "vanilla:town.event_start";

// The words the declaration's reason takes, in EventReason's order.
constexpr std::array<std::string_view, 22> kReasons = {
    "arrival",
    "interior_arrival",
    "leave_interior",
    "talk",
    "auto_talk",
    "talk_choice",
    "item_shown",
    "hour",
    "gate",
    "door",
    "spot",
    "ladder",
    "ground",
    "poly",
    "part_completed",
    "georama_menu",
    "town_complete",
    "story_request",
    "chain",
    "map_jump",
    "fishing",
    "debug",
};

static_assert(kReasons.size() == static_cast<std::size_t>(EventReason::Debug) + 1);

std::string_view ReasonWord(EventReason reason) {
    return kReasons[static_cast<std::size_t>(reason)];
}

hooks::Declaration EventStartDeclared() {
    return {
        .id = std::string(kHook),
        .kind = hooks::Kind::Event,
        .input = {{.name = "map", .type = "number"},
                  {.name = "town", .type = "town"},
                  {.name = "interior", .type = "interior"},
                  {.name = "script", .type = "event_script"},
                  {.name = "reason", .type = "event_reason"},
                  {.name = "program", .type = "number"},
                  {.name = "villager", .type = "number"},
                  {.name = "item", .type = "item_or_none"},
                  {.name = "can_cancel", .type = "flag"},
                  {.name = "can_change", .type = "flag"},
                  {.name = "outcome", .type = "event_outcome"}},
        .output = {{.name = "program", .type = "number"}},
        .cancellable = true,
        .summary = "A town's or interior's event program about to start, with the reason it was asked for. Before handlers may cancel "
                   "it or give another program of the same script, where the reason allows; after handlers hear it once its first "
                   "tick has run.",
    };
}

hooks::Event<EventStart> g_event_start(EventStartDeclared());

// What a refused cancel or change was, reported once a session for each reason.
enum class Refused {
    Cancel,
    Change,
    NoProgram,
    NotADoors,
    Reserved
};

std::set<std::pair<EventReason, Refused>> g_reported;

void ReportRefused(const EventStart &start, Refused refused, int told) {
    if (!g_reported.insert({start.reason, refused}).second) {
        return;
    }
    std::string text;
    switch (refused) {
        case Refused::Cancel:
            text = std::format("{}: a handler cancelled program {} ({}), which can't be cancelled; it starts", kHook, start.program,
                               ReasonWord(start.reason));
            break;
        case Refused::Change:
            text = std::format("{}: a handler gave program {} for {} ({}), whose program can't be changed; the game's starts", kHook, told,
                               start.program, ReasonWord(start.reason));
            break;
        case Refused::NoProgram:
            text = std::format("{}: a handler gave program {} for {} ({}), which isn't a program the script has; the game's starts", kHook, told,
                               start.program, ReasonWord(start.reason));
            break;
        case Refused::NotADoors:
            text = std::format("{}: a handler gave program {} for door {}, which no other door here starts; the game's starts", kHook, told,
                               start.program);
            break;
        case Refused::Reserved:
            text = std::format("{}: a handler gave program {} for {} ({}), which another reason starts; the game's starts", kHook, told,
                               start.program, ReasonWord(start.reason));
            break;
    }
    std::println("hooks: {} (said once a session)", text);
    platform::mod_report::Add(platform::mod_report::Kind::Problem, kHook, text);
}

EventLatch g_latch;

// The start that went ahead and its after handlers haven't heard, for EventStartRan.
std::optional<EventStart> g_unheard;

// The game's numbers for an asking.
EventStart InPlay(const EventAsk &ask, int program) {
    EventStart start{.map = game::MapNo,
                     .interior = ask.interior,
                     .system = ask.system,
                     .reason = ask.reason,
                     .program = program,
                     .can_cancel = CancelAllowed(ask.reason),
                     .can_change = ChangeAllowed(ask.reason)};
    if (ask.interior) {
        start.interior_name = std::string(game::EdInteriorName, strnlen(game::EdInteriorName, sizeof(game::EdInteriorName)));
    }
    switch (ask.reason) {
        case EventReason::ItemShown:
            start.item = game::EventScriptItemGet();
            [[fallthrough]];
        case EventReason::Talk:
        case EventReason::AutoTalk:
        case EventReason::TalkChoice:
            start.villager = game::EdNowTalkCharaInfoID();
            break;
        default:
            break;
    }
    return start;
}

// What a cancelled start leaves undone: a talk's hold on the Mayor's supplies, which its first tick would have released; an item
// shown's item, which its program would have taken.
void Undone(EventReason reason) {
    if (reason == EventReason::Talk || reason == EventReason::AutoTalk) {
        quest::QuestHostTalkOpened();
    }
    if (reason == EventReason::ItemShown) {
        game::EventScriptSetItemGet(-1);
    }
}

bool HasProgram(int program) {
    return game::EdEventScript.check_program(program) != 0;
}

// A villager's own talk program on this map (the map script's TALK_EVENT), which EdMoveChara starts after EdTalkModeInit.
bool VillagerTalkProgram(int program) {
    return std::ranges::any_of(game::EdVillagerInfo, [program](const game::VILLAGER_INFO &villager) { return villager.talk_event_no == program; });
}

// A program a door point of the map starts (EdInitGotoInterior's minimum_progress), on one the take would find open now
// (CheckEventPoint: enabled, its completion flag clear, its frame drawn, its hours); not the gate, whose program is its own.
bool DoorProgram(int program) {
    for (int i = 0; i < game::EdMoveCharaInfo.point_count; i++) {
        game::ED_EVENT_POINT *point = &game::EdMoveCharaInfo.points[i];
        if (point->event_type == game::ED_EVENT_POINT_DOOR && point->minimum_progress == program && std::string_view(point->destination) != "dungeon" &&
            game::CheckEventPoint(point, game::EdMoveCharaInfo.time) != 0) {
            return true;
        }
    }
    return false;
}

const EventPrograms &LoadedPrograms() {
    static const EventPrograms programs{.has = HasProgram, .talk = VillagerTalkProgram, .door = DoorProgram};
    return programs;
}

} // namespace

hooks::Event<EventStart> &EventStartHook() {
    return g_event_start;
}

bool CancelAllowed(EventReason reason) {
    switch (reason) {
        case EventReason::Talk:
        case EventReason::AutoTalk:
        case EventReason::TalkChoice:
        case EventReason::ItemShown:
        case EventReason::Gate:
        case EventReason::Door:
        case EventReason::Spot:
        case EventReason::Ground:
        case EventReason::Poly:
        case EventReason::GeoramaMenu:
        case EventReason::Debug:
            return true;
        default:
            return false;
    }
}

bool ChangeAllowed(EventReason reason) {
    switch (reason) {
        case EventReason::Door:
        case EventReason::Debug:
            return true;
        default:
            return false;
    }
}

bool ReservedProgram(int program) {
    constexpr std::array kReserved = {128, 0x83, 0xB, 0x84, 0x85, 0x86, 0x100};
    return std::ranges::contains(kReserved, program) || (program >= 200 && program < 300);
}

ChangeCheck CheckChange(const EventStart &game, int told, const EventPrograms &programs) {
    if (told == game.program) {
        return ChangeCheck::Same;
    }
    if (!ChangeAllowed(game.reason)) {
        return ChangeCheck::Refused;
    }
    if (told <= 0 || told == game::kEventItemGet || !programs.has(told)) {
        return ChangeCheck::NoProgram;
    }
    if (game.reason == EventReason::Door) {
        return programs.door(told) ? ChangeCheck::Kept : ChangeCheck::NotADoors;
    }
    if (ReservedProgram(told) || programs.talk(told)) {
        return ChangeCheck::Reserved;
    }
    return ChangeCheck::Kept;
}

bool EventStartGoesAhead(EventStart &start, const EventPrograms &programs) {
    start.can_cancel = CancelAllowed(start.reason);
    start.can_change = ChangeAllowed(start.reason);
    start.outcome = EventOutcome::Running;
    start.cancelled = false;
    EventStart told = start;
    g_event_start.RunBefore(told);
    // Only the outputs come back (the program, and the cancel); what the start is stays the game's.
    if (told.cancelled) {
        if (start.can_cancel) {
            start.cancelled = true;
            g_event_start.RunCancelled(start);
            return false;
        }
        ReportRefused(start, Refused::Cancel, told.program);
    }
    switch (CheckChange(start, told.program, programs)) {
        case ChangeCheck::Same:
            break;
        case ChangeCheck::Kept:
            start.program = told.program;
            break;
        case ChangeCheck::Refused:
            ReportRefused(start, Refused::Change, told.program);
            break;
        case ChangeCheck::NoProgram:
            ReportRefused(start, Refused::NoProgram, told.program);
            break;
        case ChangeCheck::NotADoors:
            ReportRefused(start, Refused::NotADoors, told.program);
            break;
        case ChangeCheck::Reserved:
            ReportRefused(start, Refused::Reserved, told.program);
            break;
    }
    return true;
}

void EventStarted(const EventStart &start) {
    g_event_start.RunAfter(start);
}

const EventStart *EventLatch::Held(const Asked &now, std::int64_t frame) {
    if (!kept_ || asked_ != now || frame != frame_ + 1) {
        return nullptr;
    }
    frame_ = frame;
    return &decided_;
}

void EventLatch::Keep(const Asked &now, std::int64_t frame, const EventStart &decided) {
    asked_ = now;
    frame_ = frame;
    decided_ = decided;
    kept_ = true;
}

bool EventStartTakes(const EventAsk &ask, int &program) {
    g_unheard.reset();
    EventStart         start = InPlay(ask, program);
    const Asked        now{.reason = ask.reason, .system = ask.system, .interior = ask.interior, .map = start.map, .villager = start.villager, .program = program};
    const std::int64_t frame = app::GameFrameCount();
    // Asked again on the next frame: the decision taken holds, and handlers have heard it.
    if (const EventStart *held = g_latch.Held(now, frame)) {
        if (held->cancelled) {
            Undone(held->reason);
            return false;
        }
        program = held->program;
        return true;
    }
    const bool goes = EventStartGoesAhead(start, LoadedPrograms());
    g_latch.Keep(now, frame, start);
    if (!goes) {
        Undone(start.reason);
        return false;
    }
    program = start.program;
    g_unheard = std::move(start);
    return true;
}

void ForgetEventStarts() {
    g_latch.Clear();
    g_reported.clear();
    g_unheard.reset();
}

void EventStartRan(int run) {
    if (!g_unheard) {
        return;
    }
    EventStart start = std::move(*g_unheard);
    g_unheard.reset();
    start.outcome = EventOutcome::Missing;
    if (run > 0) {
        start.outcome = EventOutcome::Running;
    } else if (run == 0) {
        start.outcome = EventOutcome::Ended;
    }
    EventStarted(start);
}

} // namespace dc::town
