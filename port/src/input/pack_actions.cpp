#include "input/pack_actions.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cctype>
#include <format>
#include <mutex>
#include <ranges>
#include <utility>

#include "platform/config.hpp"
#include "platform/input.hpp"
#include "platform/window.hpp"

namespace dc::input::pack_actions {

namespace {

std::string Lower(std::string_view text) {
    std::string lower(text);
    std::ranges::transform(lower, lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return lower;
}

struct State {
    std::vector<Action>                                          actions;
    std::vector<Context>                                         stack;
    std::map<std::string, std::vector<std::string>, std::less<>> player;
    bool                                                         given = false; /**< Whether the player's choices were given yet. */
    std::uint64_t                                                generation = 0;
    std::uint64_t                                                tokens = 0;
};

State &Held() {
    static State state;
    return state;
}

// The presses the window's events saw since the last tick, by source: a key-down (not a repeat), a mouse button's or a gamepad
// button's. The events may be pumped on another thread than the tick's.
struct Downs {
    std::mutex          lock;
    std::vector<Source> seen;
};

Downs &Pending() {
    static Downs downs;
    return downs;
}

void OnEvent(const SDL_Event &event) {
    std::optional<Source> source;
    if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat) {
        source = Source{.kind = Source::Kind::Key, .code = static_cast<int>(event.key.scancode)};
    } else if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN) {
        source = Source{.kind = Source::Kind::Mouse, .code = static_cast<int>(event.button.button)};
    } else if (event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
        source = Source{.kind = Source::Kind::Button, .code = static_cast<int>(event.gbutton.button)};
    }
    if (source) {
        Downs                 &downs = Pending();
        const std::scoped_lock held(downs.lock);
        // Enough for any tick; past it, a press is still seen as its source becoming held.
        if (downs.seen.size() < 256) {
            downs.seen.push_back(*source);
        }
    }
}

void Listen() {
    static const bool listening = [] {
        WindowAddEventHook(OnEvent);
        return true;
    }();
    (void) listening;
}

// What follows from an action's sources: their names, read each tick, and whether one is the game's.
void Named(Action &action) {
    action.names.clear();
    for (const Source &source : action.sources) {
        action.names.push_back(NameOf(source));
    }
    action.shared = std::ranges::any_of(action.sources, [](const Source &source) { return !GameActionOn(source).empty(); });
}

// The sources an action is on: the player's choice for it, where every name of it reads, else its defaults.
void Resolve(Action &action, const State &state) {
    action.sources = action.defaults;
    action.player = false;
    if (const auto chosen = state.player.find(action.id); chosen != state.player.end()) {
        std::vector<Source> sources;
        for (const std::string &name : chosen->second) {
            const std::optional<Source> source = Parse(name);
            if (!source) {
                sources.clear();
                break;
            }
            sources.push_back(*source);
        }
        if (!sources.empty()) {
            action.sources = std::move(sources);
            action.player = true;
        }
    }
    Named(action);
}

bool AnyDown(const Action &action) {
    return std::ranges::any_of(action.names, [](const std::string &name) { return InputBindSourceHeld(name); });
}

// The names a game action's label lists ("F, Mouse1, Gamepad:guide"), split.
std::vector<std::string_view> Names(std::string_view label) {
    std::vector<std::string_view> names;
    while (!label.empty()) {
        const std::size_t comma = label.find(", ");
        names.push_back(label.substr(0, comma));
        label = comma == std::string_view::npos ? std::string_view() : label.substr(comma + 2);
    }
    return names;
}

} // namespace

std::optional<Source> Parse(std::string_view name) {
    const std::string lower = Lower(name);
    if (lower.size() == 6 && lower.starts_with("mouse") && lower[5] >= '1' && lower[5] <= '5') {
        return Source{.kind = Source::Kind::Mouse, .code = lower[5] - '0'};
    }
    if (lower.starts_with("gamepad:")) {
        const std::string button = lower.substr(8);
        if (button == "lefttrigger" || button == "righttrigger") {
            return Source{.kind = Source::Kind::Trigger, .code = button == "lefttrigger" ? 0 : 1};
        }
        const SDL_GamepadButton found = SDL_GetGamepadButtonFromString(button.c_str());
        if (found == SDL_GAMEPAD_BUTTON_INVALID) {
            return std::nullopt;
        }
        return Source{.kind = Source::Kind::Button, .code = static_cast<int>(found)};
    }
    const int scancode = InputScancodeFromName(name);
    if (scancode <= 0 || scancode == SDL_SCANCODE_ESCAPE) {
        return std::nullopt;
    }
    return Source{.kind = Source::Kind::Key, .code = scancode};
}

std::string NameOf(const Source &source) {
    switch (source.kind) {
        case Source::Kind::Key: {
            const char *name = SDL_GetScancodeName(static_cast<SDL_Scancode>(source.code));
            return name != nullptr ? name : "";
        }
        case Source::Kind::Mouse:
            return std::format("Mouse{}", source.code);
        case Source::Kind::Button: {
            const char *name = SDL_GetGamepadStringForButton(static_cast<SDL_GamepadButton>(source.code));
            return std::format("Gamepad:{}", name != nullptr ? name : "");
        }
        case Source::Kind::Trigger:
            return source.code == 0 ? "Gamepad:lefttrigger" : "Gamepad:righttrigger";
    }
    return {};
}

std::string GameActionOn(const Source &source) {
    for (const std::string &name : platform::ConfigGet().mouse_release_keys) {
        if (Parse(name) == source) {
            return "mouse_release";
        }
    }
    for (const InputActionInfo &info : InputActions()) {
        for (std::string_view name : Names(InputBindingLabel(info.action))) {
            if (Parse(name) == source) {
                return std::string(info.action);
            }
        }
        if (info.pad) {
            for (const std::string &button : InputPadBindingNames(info.action)) {
                if (Parse("Gamepad:" + button) == source) {
                    return std::string(info.action);
                }
            }
        }
    }
    return {};
}

Bound Bind(const std::string &id, const std::string &pack, std::string label, std::string context, std::vector<Source> defaults) {
    Listen();
    State &state = Held();
    // The player's choices as config.json holds them, until a change of it gives them (main.cpp's ApplyConfigChange).
    if (!state.given) {
        SetPlayerBindings(platform::ConfigGet().pack_key_bindings);
    }
    const auto found = std::ranges::find(state.actions, id, &Action::id);
    if (found != state.actions.end()) {
        // Bound again: what changed changes, and a press not yet taken stays while its keys and context do (a script binding as it
        // enters each map, or each tick, loses nothing and costs nothing).
        Action &action = *found;
        if (action.label != label) {
            action.label = std::move(label);
            state.generation++; // its row's label
        }
        if (action.context != context) {
            action.context = std::move(context);
            action.presses = 0;
        }
        if (action.defaults != defaults) {
            const std::vector<Source> before = action.sources;
            action.defaults = std::move(defaults);
            Resolve(action, state);
            if (action.sources != before) {
                action.presses = 0;
                action.was_down = AnyDown(action);
            }
        }
        return Bound::Replaced;
    }
    if (std::ranges::count(state.actions, pack, &Action::pack) >= static_cast<long>(kMostActions)) {
        return Bound::TooMany;
    }
    Action fresh{.id = id, .pack = pack, .label = std::move(label), .context = std::move(context), .defaults = std::move(defaults)};
    Resolve(fresh, state);
    // As it is now, so a source held already isn't taken for a press.
    fresh.was_down = AnyDown(fresh);
    state.generation++;
    state.actions.push_back(std::move(fresh));
    return Bound::Added;
}

bool Unbind(std::string_view id) {
    State     &state = Held();
    const auto found = std::ranges::find(state.actions, id, &Action::id);
    if (found == state.actions.end()) {
        return false;
    }
    state.actions.erase(found);
    state.generation++;
    return true;
}

const Action *Find(std::string_view id) {
    const State &state = Held();
    const auto   found = std::ranges::find(state.actions, id, &Action::id);
    return found != state.actions.end() ? &*found : nullptr;
}

const std::vector<Action> &Actions() { return Held().actions; }

std::string_view ActiveContext() {
    const State &state = Held();
    return state.stack.empty() ? kDefaultContext : std::string_view(state.stack.back().id);
}

bool Active(std::string_view context) { return context == ActiveContext(); }

bool Consume(std::string_view id) {
    State     &state = Held();
    const auto found = std::ranges::find(state.actions, id, &Action::id);
    if (found == state.actions.end()) {
        return false;
    }
    if (!Active(found->context)) {
        found->presses = 0;
        return false;
    }
    if (found->presses <= 0) {
        return false;
    }
    found->presses--;
    return true;
}

Pushed Push(const std::string &id, const std::string &pack, std::string &token) {
    State &state = Held();
    if (state.stack.size() >= kMostContexts) {
        return Pushed::Full;
    }
    if (std::ranges::count(state.stack, pack, &Context::owner) >= static_cast<long>(kMostPackContexts)) {
        return Pushed::PackFull;
    }
    token = std::format("{}#{}", id, ++state.tokens);
    state.stack.push_back({.id = id, .token = token, .owner = pack});
    return Pushed::Pushed;
}

std::string Pop(std::string_view token, std::string_view pack) {
    State     &state = Held();
    const auto found = std::ranges::find(state.stack, token, &Context::token);
    if (found == state.stack.end() || found->owner != pack) {
        return {};
    }
    std::string id = found->id;
    state.stack.erase(found);
    return id;
}

const std::vector<Context> &Stack() { return Held().stack; }

void SetPlayerBindings(const std::map<std::string, std::vector<std::string>> &bindings) {
    State &state = Held();
    state.given = true;
    state.player = {bindings.begin(), bindings.end()};
    for (Action &action : state.actions) {
        const std::vector<Source> before = action.sources;
        Resolve(action, state);
        if (action.sources != before) {
            action.was_down = AnyDown(action);
            action.presses = 0;
        }
    }
}

std::string Label(const Action &action) {
    std::string text;
    for (const Source &source : action.sources) {
        if (!text.empty()) {
            text += ", ";
        }
        text += NameOf(source);
    }
    return text.empty() ? "None" : text;
}

bool Shared(const Action &action) { return action.shared; }

void GameBindingsChanged() {
    for (Action &action : Held().actions) {
        Named(action);
    }
}

void Tick(bool free) {
    std::vector<Source> seen;
    {
        Downs                 &downs = Pending();
        const std::scoped_lock held(downs.lock);
        seen.swap(downs.seen);
    }
    for (Action &action : Held().actions) {
        const bool down = AnyDown(action);
        const bool counts = free && Active(action.context);
        int        pressed = 0;
        for (const Source &source : seen) {
            pressed += std::ranges::count(action.sources, source) > 0 ? 1 : 0;
        }
        // A source becoming held is a press the events didn't show (scripted input, a trigger).
        if (pressed == 0 && down && !action.was_down) {
            pressed = 1;
        }
        action.was_down = down;
        action.held = counts && down;
        // Presses out of free play, or in a context not active, are thrown away rather than kept for later.
        action.presses = counts ? std::min(action.presses + pressed, 255) : 0;
    }
}

void RemovePack(std::string_view pack) {
    State &state = Held();
    if (std::erase_if(state.actions, [&](const Action &action) { return action.pack == pack; }) > 0) {
        state.generation++;
    }
    std::erase_if(state.stack, [&](const Context &context) { return context.owner == pack; });
}

std::uint64_t Generation() { return Held().generation; }

void Clear() {
    const std::uint64_t generation = Held().generation;
    Held() = {};
    Held().generation = generation + 1;
    const std::scoped_lock held(Pending().lock);
    Pending().seen.clear();
}

} // namespace dc::input::pack_actions
