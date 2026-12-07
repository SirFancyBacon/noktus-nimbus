#include "combat/actions.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <format>
#include <fstream>
#include <print>
#include <stdexcept>
#include <string>
#include <utility>

#include <nlohmann/json.hpp>

#include "platform/native_config.hpp"
#include "platform/paths.hpp"

namespace dc::combat {

using Json = nlohmann::json;
namespace native_config = platform::native_config;

namespace {

constexpr const char *kPath = "combat/actions.json";
constexpr native_config::Kind kKind{.name = "combat_actions"};

constexpr std::array<std::string_view, 6> kNames = {"toan", "xiao", "goro", "ruby", "ungaga", "osmond"};

// The characters whose actions' events the game plays so far (their attacks in charakey.cpp); the others' are read and said to be unused.
constexpr std::array<bool, 6> kPlayed = {true, false, true, false, true, false};

// What a document may hold: an attack can't reach past the world, nor scale damage without bound (the product is held below an int's top
// where it's used, charakey.cpp), nor a character hold more events than a tick can look through.
constexpr float       kMostRadius = 1000.0f;
constexpr float       kMostDamageScale = 100.0f;
constexpr std::size_t kMostEvents = 4096;

std::array<std::vector<Event>, 6> g_events;

double Number(const Json &object, const char *key, const std::string &where) {
    const auto found = object.find(key);
    if (found == object.end() || !found->is_number() || !std::isfinite(found->get<double>())) {
        throw std::runtime_error(std::format("{}: {} must be a number", where, key));
    }
    return found->get<double>();
}

// A whole number from `low` to `high`.
int Whole(const Json &object, const char *key, int low, int high, const std::string &where) {
    const double value = Number(object, key, where);
    if (value != std::floor(value) || value < low || value > high) {
        throw std::runtime_error(std::format("{}: {} must be a whole number from {} to {}", where, key, low, high));
    }
    return static_cast<int>(value);
}

Event ParseEvent(const Json &json, int action, const std::string &name, const std::string &where) {
    if (!json.is_object()) {
        throw std::runtime_error(std::format("{}: an event must be an object", where));
    }
    Event event;
    event.action = action;
    event.name = name;
    const std::string type = json.value("type", "");
    event.from = Number(json, "from", where);
    if (json.contains("until") && json.contains("to")) {
        throw std::runtime_error(std::format("{}: an event ends at to or short of until, not both", where));
    }
    if (json.contains("until")) {
        event.to = Number(json, "until", where);
        event.until = true;
    } else {
        event.to = Number(json, "to", where);
    }
    if (event.to < event.from) {
        throw std::runtime_error(std::format("{}: an event ends before it starts", where));
    }
    std::vector<std::string_view> known = {"type", "from", "to", "until"};
    if (type == "attack") {
        event.type = Event::Type::Attack;
        const auto points = json.find("points");
        if (points == json.end() || !points->is_array() || points->empty()) {
            throw std::runtime_error(std::format("{}: an attack needs its points (the weapon's frames, \"dcol1\")", where));
        }
        for (const Json &point : *points) {
            if (!point.is_string() || point.get<std::string>().empty()) {
                throw std::runtime_error(std::format("{}: a point must be a frame's name", where));
            }
            event.points.push_back(point.get<std::string>());
        }
        event.radius = static_cast<float>(Number(json, "radius", where));
        if (!(event.radius > 0.0f) || !(event.radius <= kMostRadius)) {
            throw std::runtime_error(std::format("{}: an attack's radius must be above 0, and at most {}", where, kMostRadius));
        }
        if (json.contains("damage")) {
            event.damage = static_cast<float>(Number(json, "damage", where));
            if (!(event.damage >= 0.0f) || !(event.damage <= kMostDamageScale)) {
                throw std::runtime_error(std::format("{}: an attack's damage scale must be from 0 to {}", where, kMostDamageScale));
            }
        }
        if (json.contains("attack")) {
            // Below 10: a hit's id is its owner's number times 10 and its attack's.
            event.attack = Whole(json, "attack", 0, 9, where);
        }
        if (const auto knockback = json.find("knockback"); knockback != json.end()) {
            if (!knockback->is_object()) {
                throw std::runtime_error(std::format("{}: knockback must be an object of speed and decay", where));
            }
            event.knockback = Knockback{static_cast<float>(Number(*knockback, "speed", where)), static_cast<float>(Number(*knockback, "decay", where))};
        }
        known.insert(known.end(), {"points", "radius", "damage", "attack", "knockback"});
    } else if (type == "sound") {
        event.type = Event::Type::Sound;
        event.sound = Whole(json, "sound", 0, 65535, where);
        known.push_back("sound");
    } else {
        throw std::runtime_error(std::format("{}: an event's type must be attack or sound", where));
    }
    native_config::NoteUnknown(json, [&](std::string_view key) { return std::ranges::find(known, key) != known.end(); });
    return event;
}

std::array<std::vector<Event>, 6> Parse(const Json &document) {
    std::array<std::vector<Event>, 6> out;
    const auto                        characters = document.find("characters");
    if (characters == document.end() || !characters->is_object()) {
        throw std::runtime_error("characters must be an object of each character's actions");
    }
    for (const auto &[key, character] : characters->items()) {
        const auto index = std::ranges::find(kNames, key);
        if (index == kNames.end()) {
            throw std::runtime_error(std::format("{} isn't a character (toan, xiao, goro, ruby, ungaga, osmond)", key));
        }
        const auto actions = character.find("actions");
        if (!character.is_object() || actions == character.end() || !actions->is_array()) {
            throw std::runtime_error(std::format("{}: its actions must be a list", key));
        }
        std::vector<Event> &events = out[static_cast<std::size_t>(index - kNames.begin())];
        for (const Json &action : *actions) {
            if (!action.is_object() || !action.contains("action")) {
                throw std::runtime_error(std::format("{}: an action needs its number in the key table (\"action\")", key));
            }
            const int         number = Whole(action, "action", 0, 255, key);
            const std::string name = action.value("name", "");
            const std::string where = std::format("{} action {}", key, number);
            const auto        list = action.find("events");
            if (list == action.end() || !list->is_array()) {
                throw std::runtime_error(std::format("{}: its events must be a list", where));
            }
            for (const Json &event : *list) {
                if (events.size() >= kMostEvents) {
                    throw std::runtime_error(std::format("{}: more than {} events", key, kMostEvents));
                }
                events.push_back(ParseEvent(event, number, name, where));
            }
            native_config::NoteUnknown(action, [](std::string_view k) { return k == "action" || k == "name" || k == "events"; });
        }
        native_config::NoteUnknown(character, [](std::string_view k) { return k == "actions"; });
        if (!kPlayed[static_cast<std::size_t>(index - kNames.begin())] && !events.empty()) {
            std::println(stderr, "combat: {}'s actions' events aren't played yet (docs/COMBAT_ACTIONS.md): left as the game's", key);
        }
    }
    native_config::NoteUnknown(document, [](std::string_view k) { return k == "schema_version" || k == "kind" || k == "characters"; });
    return out;
}

// An event's frame on the character's timeline: its action's first plus its own, as retail's literal frames are (a double rounded to the
// float the game compares with, so 820 and 5.3 make 825.3f).
float Placed(float start, double frame) {
    return static_cast<float>(static_cast<double>(start) + frame);
}

} // namespace

void LoadActions() {
    g_events = {};
    if (native_config::Read(kPath, kKind, [](const Json &document) { g_events = Parse(document); })) {
        return;
    }
    // Data set up before the document was the game's: the copy shipped beside it, which a setup publishes (assets/gameplay), as combat
    // can't do without it.
    const std::filesystem::path shipped = PathsExecutable().parent_path() / "assets" / "gameplay" / kPath;
    std::ifstream               file(shipped, std::ios::binary);
    const Json                  document = Json::parse(file, nullptr, false);
    if (document.is_discarded() || document.value("kind", "") != kKind.name || document.value("schema_version", 0) != kKind.version) {
        std::println(stderr, "combat: no actions' document in the data or beside the game ({}): characters' attacks do nothing", PathsDisplay(shipped));
        return;
    }
    try {
        g_events = Parse(document);
    } catch (const std::exception &error) {
        std::println(stderr, "combat: {}: {}", PathsDisplay(shipped), error.what());
    }
}

bool LoadActionsText(std::string_view text, std::string *why) {
    g_events = {};
    const Json document = Json::parse(text, nullptr, false);
    try {
        if (document.is_discarded() || document.value("kind", "") != kKind.name || document.value("schema_version", 0) != kKind.version) {
            throw std::runtime_error("not an actions' document of this version");
        }
        g_events = Parse(document);
        return true;
    } catch (const std::exception &error) {
        if (why != nullptr) {
            *why = error.what();
        }
    }
    return false;
}

std::vector<const Event *> ActiveEvents(Character character, float time, const std::function<std::optional<float>(int action)> &start) {
    std::vector<const Event *> active;
    // Each action's start asked once a call.
    std::array<std::optional<std::optional<float>>, 256> starts;
    for (const Event &event : g_events[static_cast<std::size_t>(character)]) {
        std::optional<std::optional<float>> &known = starts[static_cast<std::size_t>(event.action)];
        if (!known) {
            known = start(event.action);
        }
        const std::optional<float> first = *known;
        if (!first) {
            continue;
        }
        const float from = Placed(*first, event.from);
        const float to = Placed(*first, event.to);
        if (time >= from && (event.until ? time < to : time <= to)) {
            active.push_back(&event);
        }
    }
    return active;
}

const std::vector<Event> &Events(Character character) {
    return g_events[static_cast<std::size_t>(character)];
}

std::string_view CharacterName(Character character) {
    return kNames[static_cast<std::size_t>(character)];
}

} // namespace dc::combat
