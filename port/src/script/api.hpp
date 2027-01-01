#pragma once

/**
 * @file
 * The calls scripts make into the game (docs/SCRIPTING.md, "Calls"; roadmap/MOD_API_LUAU.md, slice L5): one catalog, from which the host
 * binds each as game.<domain>.<name>, and which --dump-script-api writes with the events (tools/datapacks/script_api.json), so the
 * declarations modders check against can't drift from what the game binds. Names and shapes are Jeffie's API's (pr16, tools/modapi/ops)
 * where they fit; a call fails as nil, message, code.
 */

#include <cstdint>
#include <filesystem>
#include <span>
#include <string_view>

struct lua_State;

namespace dc::script {

/** When a call may be made. */
enum class Phase : std::uint8_t {
    Any,  /**< Whenever a script runs. */
    Play, /**< While a save is being played (quest::IGame::InPlay): not on the title, nor as the game starts. */
    Save, /**< While a save is being played, from the moment it loads, its events on the title included (game.save's store calls, which
             check it themselves: script/state.hpp). */
    Free, /**< While the player walks freely (quest::IGame::FreePlay): no menu, talk, event, fishing or game over the game's own code is in
             the middle of, which wouldn't expect the save to change under it. Calls that change the save. */
};

/** How a call takes its arguments. */
enum class Args : std::uint8_t {
    None,          /**< Nothing. */
    Table,         /**< One table of named fields, of Call::fields only. */
    OptionalTable, /**< Nothing, or such a table. */
    Positional,    /**< Its own list (the runtime's calls), which it checks itself. */
};

/** What a call does to the game, as Jeffie's API names it: game.read or game.write. */
enum class Permission : std::uint8_t {
    Read,
    Write,
};

struct Call {
    std::string_view domain;  /**< game.<domain> */
    std::string_view name;    /**< game.<domain>.<name> */
    std::string_view summary; /**< One line: what it does. */
    std::string_view takes;   /**< Its arguments, as a Luau parameter list: "(request: {id: string, count: number?})". */
    std::string_view returns; /**< What it returns when it succeeds, as a Luau type. */
    Phase            phase = Phase::Play;
    Permission       permission = Permission::Read;
    int (*function)(lua_State *thread) = nullptr;
    Args             args = Args::None;
    std::string_view fields; /**< A table's field names, space-separated: any other is refused, so a misspelt one doesn't pass unseen. */
    std::string_view since = "1.0.0"; /**< The game's version it came in (X.Y.Z): docs/MODDING.md, "What stays working". */
};

/** The runtime's own calls (events, hooks, waiting), which script/host.cpp makes. */
std::span<const Call> RuntimeCalls();

/** The frameworks' calls (script/calls.cpp). */
std::span<const Call> GameCalls();

/** game.save.*: a pack's state in saves (script/state.cpp). */
std::span<const Call> StateCalls();

/** Every call, the runtime's and the frameworks'. */
std::span<const Call> Calls();

/** Writes every call and event (script::Events) to file as JSON, as --dump-script-api does. False when it can't be written. */
bool DumpCalls(const std::filesystem::path &file);

/** The ID of the pack whose script is making a call on thread; empty with none running. */
std::string_view CallingPack(lua_State *thread);

/** The event a subscription to name by the pack whose script runs on thread reaches: the game's name for it (by its name, its alias,
    or for a pack written for MoonFactory that pack's meaning); empty for one the game doesn't send. routed: the pack's meaning led
    elsewhere (docs/SCRIPTING.md, "Packs written for MoonFactory"). */
std::string_view SubscribedEvent(lua_State *thread, std::string_view name, bool &routed);

/** Counts a call of a kind the pack whose script runs on thread makes this tick, and returns its count, 1 up (0 with none running). */
int CountThisTick(lua_State *thread, std::string_view kind);

/** A call's failure, as the API returns it: nil, message, code ("invalid_argument", "phase_violation", "failed"). */
int Fail(lua_State *thread, std::string_view message, const char *code);

} // namespace dc::script
