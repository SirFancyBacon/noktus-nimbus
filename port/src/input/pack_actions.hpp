#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

/**
 * Packs' own named actions (docs/SCRIPTING.md, `input.bind`): each on 1 to 8 keys, mouse buttons or gamepad buttons, counted only while
 * the player walks freely and only while its context is the active one (`input.context_push`). The script's keys are defaults: the
 * player rebinds an action on the pack's Mods page, and that choice (config.json's input.pack_bindings) wins. A default the game's own
 * bindings use is refused; the player may choose one on purpose. Presses are counted from the window's events, so a tap shorter than a
 * tick isn't lost, and from a source becoming held, for scripted input.
 */
namespace dc::input::pack_actions {

inline constexpr std::size_t kMostKeys = 8;
inline constexpr std::size_t kMostActions = 32; /**< A pack's. */
inline constexpr std::size_t kMostContexts = 64;
inline constexpr std::size_t kMostPackContexts = 16;
inline constexpr std::size_t kMostLocalId = 64;
inline constexpr std::size_t kMostLabel = 24;

/** "default", the context every pack's actions are in unless they name one. */
inline constexpr std::string_view kDefaultContext = "default";

/** A key, mouse button or gamepad button by its name as config.json and the Controls page spell it ("F", "Mouse2", "Gamepad:a"). */
struct Source {
    enum class Kind : std::uint8_t {
        Key,
        Mouse,
        Button,
        Trigger
    };
    Kind kind = Kind::Key;
    int  code = 0; /**< The scancode, the mouse button (1 to 5), the SDL gamepad button, or 0 left trigger, 1 right. */

    bool operator==(const Source &) const = default;
};

/** A name as a source, any case; none for a name that's no key, button or trigger, and for Escape, which is the game's to go back. */
std::optional<Source> Parse(std::string_view name);

/** A source's name, as Parse reads it back. */
std::string NameOf(const Source &source);

/** The game's own action a source is bound to now ("square", "fps_toggle", or "mouse_release" for a key that gives the cursor back); empty
 * for none. */
std::string GameActionOn(const Source &source);

struct Action {
    std::string              id; /**< pack:local */
    std::string              pack;
    std::string              label;   /**< As the Mods page shows it. */
    std::string              context; /**< "default" or pack:context */
    std::vector<Source>      defaults;
    std::vector<Source>      sources;        /**< Those it's on now: the player's choice where made, else the defaults. */
    std::vector<std::string> names;          /**< The sources' names, as InputBindSourceHeld reads them, made as they change. */
    bool                     shared = false; /**< Whether one of the sources is the game's too, as the game's bindings were last given. */
    bool                     player = false; /**< Whether sources are the player's choice. */
    int                      presses = 0;
    bool                     held = false;     /**< Held at the last tick, its context active, in free play. */
    bool                     was_down = false; /**< Any source held at the last tick, whatever the game was doing. */
};

enum class Bound : std::uint8_t {
    Added,
    Replaced,
    TooMany
};

/** Binds a pack's action (its sources checked already), replacing one by the ID; the player's choice for it, where made, still wins. */
Bound Bind(const std::string &id, const std::string &pack, std::string label, std::string context, std::vector<Source> defaults);

/** Removes a pack's action; false for none by the ID. */
bool Unbind(std::string_view id);

/** An action by its ID; null for none. */
const Action *Find(std::string_view id);

/** Every action, by pack in the order bound. */
const std::vector<Action> &Actions();

/** Whether a context is the active one: the top of the stack, or "default" with the stack empty. */
bool Active(std::string_view context);

/** Takes one of an action's presses: false with none, or its context not active (which throws its presses away). */
bool Consume(std::string_view id);

struct Context {
    std::string id; /**< pack:context */
    std::string token;
    std::string owner;
};

enum class Pushed : std::uint8_t {
    Pushed,
    Full,
    PackFull
};

/** Pushes a pack's context, making it the active one; its token, to pop it with, in token. */
Pushed Push(const std::string &id, const std::string &pack, std::string &token);

/** Pops one of a pack's contexts by its token, wherever it stands; its ID, or empty for no such token of the pack's. */
std::string Pop(std::string_view token, std::string_view pack);

/** The context stack, oldest first. */
const std::vector<Context> &Stack();

/** The active context's ID. */
std::string_view ActiveContext();

/** The player's choices from config.json (action ID to source names), applied to the actions bound and kept for those bound later. */
void SetPlayerBindings(const std::map<std::string, std::vector<std::string>> &bindings);

/** An action's sources as text, "F, Gamepad:a"; "None" for none. */
std::string Label(const Action &action);

/** Whether one of an action's sources is the game's too (only the player can have chosen it so). */
bool Shared(const Action &action);

/** The game's own bindings changed (the Bindings page, config.json): which actions share a key with them is worked out again. */
void GameBindingsChanged();

/** Counts once a tick, before the scripts run (script::Deliver): free is whether the player walks freely. */
void Tick(bool free);

/** Takes a pack's actions and contexts away, as its scripts stop. */
void RemovePack(std::string_view pack);

/** Changes whenever an action is bound, relabelled or removed, for the Mods page to be made again. */
std::uint64_t Generation();

/** Forgets every action, context and choice (between tests). */
void Clear();

} // namespace dc::input::pack_actions
