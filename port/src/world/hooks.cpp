#include "world/hooks.hpp"

#include <array>
#include <cmath>
#include <cstddef>
#include <format>
#include <print>
#include <string>

#include "battlemenu.hpp"
#include "gamemode.hpp"
#include "main.hpp"
#include "platform/mod_report.hpp"
#include "world/transition.hpp"

namespace dc::world {

namespace {

constexpr std::array<std::string_view, 12> kReasons = {"world_map", "dungeon_gate", "event",     "escape", "leave_dungeon", "game_over",
                                                       "load",      "title",        "reload",    "developer", "script",   "other"};

hooks::Declaration MapJumpDeclared() {
    return {
        .id = "vanilla:world.map_jump",
        .kind = hooks::Kind::Event,
        .input = {{.name = "from", .type = "map"},
                  {.name = "to", .type = "map"},
                  {.name = "event", .type = "number"},
                  {.name = "reason", .type = "jump_reason"},
                  {.name = "can_cancel", .type = "flag"},
                  {.name = "can_change", .type = "flag"}},
        .output = {{.name = "to", .type = "map"}},
        .cancellable = true,
        .summary = "The game moving to another map (a town, a field, a dungeon, the opening, the title), as retail numbers them. Before "
                   "handlers hear it where it's asked for, while the old area runs; only the world map and a script's transition may be "
                   "cancelled, and only those and a dungeon gate may change the map, to a place the world map offers now. After handlers hear it once "
                   "taken, the old area gone and the new one not yet loaded.",
    };
}

// What a script's before handler sees of a jump, and the map it may change to (a whole number; MapJumpRules and the game's checks say
// whether this reason honours it, and where it may go).
std::vector<hooks::FieldAccess<MapJumpRequest>> MapJumpFields() {
    constexpr int                      kMostMap = 1000; // the ending's save, retail's highest map number
    hooks::FieldAccess<MapJumpRequest> to = hooks::WholeNumberField("to", "map", &MapJumpRequest::to, 0, kMostMap);
    to.set = [](MapJumpRequest &request, double value) { request.to = static_cast<int>(std::lround(value)); };
    hooks::FieldAccess<MapJumpRequest> reason{
        .field = {.name = "reason", .type = "jump_reason"}
    };
    reason.seen = [](const MapJumpRequest &request) { return std::string(JumpReasonName(request.reason)); };
    hooks::FieldAccess<MapJumpRequest> can_cancel{
        .field = {.name = "can_cancel", .type = "flag"}
    };
    can_cancel.flag = [](const MapJumpRequest &request) { return request.can_cancel; };
    hooks::FieldAccess<MapJumpRequest> can_change{
        .field = {.name = "can_change", .type = "flag"}
    };
    can_change.flag = [](const MapJumpRequest &request) { return request.can_change; };
    return {hooks::NumberField("from", &MapJumpRequest::from),
            std::move(to),
            hooks::NumberField("event", &MapJumpRequest::event),
            std::move(reason),
            std::move(can_cancel),
            std::move(can_change)};
}

hooks::Event<MapJumpRequest> g_map_jump(MapJumpDeclared(), MapJumpFields());

// The request a jump was last asked or noted with, until it's taken or dropped.
struct Pending {
    MapJumpRequest request;
    bool           noted = false; /**< A load that moved MapNo itself (NoteMapJump): told as taken at NotedMapJumpTaken. */
    bool           stay = false;  /**< A town edge's cancel turned into retail's stay (StayAfterCancel): its after half isn't told. */
};

std::optional<Pending> g_pending;
// Which of the hook's halves is running: a request its handlers make doesn't reach them.
enum class Half {
    None,
    Before,
    Noted, // a told-only jump's before handlers
    After,
    Cancelled,
};

Half g_running = Half::None;

// Whatever leaves a half's run, the hook isn't left running.
class Running {
public:
    explicit Running(Half half) { g_running = half; }

    ~Running() { g_running = Half::None; }

    Running(const Running &) = delete;
    Running &operator=(const Running &) = delete;
};

MapJumpRequest Request(int from, int to, int event, JumpReason reason) {
    const JumpRules rules = MapJumpRules(reason);
    return {.from = from, .to = to, .event = event, .reason = reason, .can_cancel = rules.cancel, .can_change = rules.change};
}

// Whether the world map would offer a map now: one of its places, and open (game::WorldMapOffers).
bool WorldMapOpen(int map) {
    const int place = WorldPlace(map);
    return place >= 0 && game::WorldMapOffers(place);
}

} // namespace

std::string_view JumpReasonName(JumpReason reason) {
    const auto index = static_cast<std::size_t>(reason);
    return index < kReasons.size() ? kReasons[index] : "other";
}

hooks::Event<MapJumpRequest> &MapJumpHook() {
    return g_map_jump;
}

JumpRules MapJumpRules(JumpReason reason) {
    switch (reason) {
        case JumpReason::WorldMap:
            // A cancel leaves the player walking where the Move menu was asked (nothing faded or spent yet); at a town edge, whose
            // program has walked the player and faded out, it's retail's own stay: the town the player is in, loaded again.
            return {.cancel = true, .change = true};
        case JumpReason::Script:
            // As the Move menu's: asked while the player walks, before anything has faded.
            return {.cancel = true, .change = true};
        case JumpReason::DungeonGate:
            // The gate's cancel waits for the gate's own program to be asked about (its fade isn't undone here).
            return {.cancel = false, .change = true};
        default:
            // A story's map, a spent escape, a game over, a load, the title: told, never changed.
            return {};
    }
}

int WorldPlace(int map) {
    for (int place = 0; place < game::WORLD_PLACE_COUNT; place++) {
        if (game::MenuGrobalMapNoTbl[place] == map) {
            return place;
        }
    }
    return -1;
}

JumpAnswer ResolveMapJump(const MapJumpRequest &game, const MapJumpRequest &told, const std::function<bool(int map)> &open) {
    const JumpRules rules = MapJumpRules(game.reason);
    if (told.cancelled && rules.cancel) {
        return {.go = false, .to = game.to};
    }
    if (told.cancelled) {
        std::println("world.map_jump: a {} jump can't be cancelled; it goes ahead", JumpReasonName(game.reason));
    }
    if (told.to == game.to) {
        return {.go = true, .to = game.to};
    }
    if (!rules.change) {
        std::println("world.map_jump: a {} jump can't change its map; {} stays, not {}", JumpReasonName(game.reason), game.to, told.to);
        return {.go = true, .to = game.to};
    }
    if (WorldPlace(told.to) < 0 || !open(told.to)) {
        std::println("world.map_jump: {} isn't a place the world map offers now; {} stays", told.to, game.to);
        return {.go = true, .to = game.to};
    }
    return {.go = true, .to = told.to};
}

std::optional<int> AskMapJump(int map, int event, JumpReason reason) {
    if (!g_map_jump.Active()) {
        return map;
    }
    if (g_running != Half::None) {
        // Asked from inside the hook's own handlers: they aren't asked again. From a before handler, a jump that can be cancelled
        // is refused (its caller carries on as after a cancel) and any other made as the game asked, since its caller ends its loop
        // whatever the answer; the outer request's jump, made after, has the last word. From an after or a cancelled handler every
        // jump is refused: the jump just taken (its arrival program with it), or the player staying, isn't the handlers' to undo.
        const bool        refused = g_running != Half::Before || MapJumpRules(reason).cancel;
        const std::string text = std::format("{}: a jump to {} asked for while its handlers run is {}", g_map_jump.Declared().id, map,
                                             refused ? "refused" : "made without asking them");
        std::println(stderr, "hooks: {}", text);
        platform::mod_report::Add(platform::mod_report::Kind::Problem, g_map_jump.Declared().id, text);
        return refused ? std::nullopt : std::optional<int>(map);
    }
    // The same jump asked again (the town menu's world map, then its system program's _MAP_JUMP; the edge's world map, then the
    // edge program's): asked once, its reason kept.
    if (g_pending && !g_pending->noted && g_pending->request.to == map && g_pending->request.event == event) {
        return map;
    }
    MapJumpRequest asked = Request(game::MapNo, map, event, reason);
    MapJumpRequest told = asked;
    {
        const Running running(Half::Before);
        g_map_jump.RunBefore(told);
    }
    // Only the outputs come back (the map, and the cancel), where the reason lets them.
    const JumpAnswer answer = ResolveMapJump(asked, told, WorldMapOpen);
    if (!answer.go) {
        g_pending.reset();
        asked.cancelled = true;
        const Running running(Half::Cancelled);
        g_map_jump.RunCancelled(asked);
        return std::nullopt;
    }
    asked.to = answer.to;
    g_pending = Pending{.request = asked};
    return asked.to;
}

bool RequestMapJump(int map, int event, JumpReason reason) {
    if (!g_map_jump.Active()) {
        game::MapJump(map, event);
        return true;
    }
    const std::optional<int> to = AskMapJump(map, event, reason);
    if (!to) {
        return false;
    }
    game::MapJump(*to, event);
    return true;
}

void NoteMapJump(int from, int to, JumpReason reason) {
    if (!g_map_jump.Active() || g_running != Half::None) {
        return;
    }
    // Told only: a load has already happened, so neither a cancel nor a change holds.
    MapJumpRequest asked = Request(from, to, -1, reason);
    MapJumpRequest told = asked;
    {
        // A told-only jump ends no loop of its caller's, so a jump asked from these handlers is refused, as from the after half.
        const Running running(Half::Noted);
        g_map_jump.RunBefore(told);
    }
    (void) ResolveMapJump(asked, told, WorldMapOpen);
    g_pending = Pending{.request = asked, .noted = true};
}

void MapJumpTaken(int from, int to, int event) {
    // A script's transition asked and not taken doesn't follow the player to the next map.
    ForgetTransition();
    std::optional<Pending> pending = std::exchange(g_pending, std::nullopt);
    if (!g_map_jump.Active() || g_running != Half::None) {
        return;
    }
    // As its request was heard; a jump no request was heard for (a handler added since) as other.
    const bool heard = pending && !pending->noted && pending->request.to == to;
    // A cancelled edge's stay: the cancelled handlers have heard it, and the town loading again isn't a jump they asked for.
    if (heard && pending->stay) {
        return;
    }
    MapJumpRequest taken = heard ? pending->request : Request(from, to, event, JumpReason::Other);
    taken.from = from;
    taken.event = event;
    const Running running(Half::After);
    g_map_jump.RunAfter(taken);
}

void NotedMapJumpTaken() {
    if (!g_pending || !g_pending->noted) {
        return;
    }
    const MapJumpRequest taken = std::exchange(g_pending, std::nullopt)->request;
    if (!g_map_jump.Active() || g_running != Half::None) {
        return;
    }
    const Running running(Half::After);
    g_map_jump.RunAfter(taken);
}

int StayAfterCancel() {
    if (g_map_jump.Active()) {
        g_pending = Pending{.request = Request(game::MapNo, game::MapNo, -1, JumpReason::WorldMap), .stay = true};
    }
    return game::MapNo;
}

void ForgetMapJump() {
    g_pending.reset();
}

} // namespace dc::world
