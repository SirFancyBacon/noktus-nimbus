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

// The characters who aim (an aimed view of their own, its hands' key table): Xiao, Ruby, Osmond.
constexpr std::array<bool, 6> kAims = {false, true, false, true, false, true};

// What a document may hold: an attack can't reach past the world, nor scale damage without bound (the product is held below an int's top
// where it's used, game/action_events.cpp), nor a character hold more events than a tick can look through; the rest are kept to sizes a
// tick or a camera can carry.
constexpr float       kMostRadius = 1000.0f;
constexpr float       kMostDamageScale = 100.0f;
constexpr std::size_t kMostEvents = 4096;
constexpr int         kMostTicks = 3600;
constexpr float       kMostPush = 100.0f;
constexpr int         kMostStep = 99;
constexpr double      kMostHitValue = 1000.0;

std::array<std::vector<Event>, 6> g_events;
std::array<std::vector<Event>, 6> g_aimed;
std::array<std::optional<Body>, 6> g_bodies;

double Number(const Json &object, const char *key, const std::string &where) {
    const auto found = object.find(key);
    if (found == object.end() || !found->is_number() || !std::isfinite(found->get<double>())) {
        throw std::runtime_error(std::format("{}: {} must be a number", where, key));
    }
    return found->get<double>();
}

// A number from `low` to `high`.
float Within(const Json &object, const char *key, double low, double high, const std::string &where) {
    const double value = Number(object, key, where);
    if (value < low || value > high) {
        throw std::runtime_error(std::format("{}: {} must be from {} to {}", where, key, low, high));
    }
    return static_cast<float>(value);
}

// A whole number from `low` to `high`.
int Whole(const Json &object, const char *key, int low, int high, const std::string &where) {
    const double value = Number(object, key, where);
    if (value != std::floor(value) || value < low || value > high) {
        throw std::runtime_error(std::format("{}: {} must be a whole number from {} to {}", where, key, low, high));
    }
    return static_cast<int>(value);
}

std::string Point(const Json &json, const std::string &where) {
    if (!json.is_string() || json.get<std::string>().empty()) {
        throw std::runtime_error(std::format("{}: a point must be a frame's name", where));
    }
    return json.get<std::string>();
}

Knockback ParseKnockback(const Json &json, const std::string &where) {
    if (!json.is_object()) {
        throw std::runtime_error(std::format("{}: knockback must be an object of speed and decay", where));
    }
    return Knockback{Within(json, "speed", 0.0, kMostPush, where), Within(json, "decay", 0.0, kMostPush, where)};
}

// What an attack's or a shot's hits are (combat/hits.hpp): its move where it isn't retail's, its step, its poise and stamina damage.
void ParseHitValues(const Json &json, Event &event, const std::string &where, std::vector<std::string_view> &known) {
    if (const auto move = json.find("move"); move != json.end()) {
        static constexpr std::array<std::string_view, 5> kEventMoves = {"combo", "finisher", "charged", "special", "shot"};
        if (!move->is_string() || !std::ranges::contains(kEventMoves, move->get<std::string>())) {
            throw std::runtime_error(std::format("{}: move must be combo, finisher, charged, special or shot", where));
        }
        event.move = move->get<std::string>();
    }
    if (json.contains("step")) {
        event.step = Whole(json, "step", 1, kMostStep, where);
    }
    if (json.contains("poise")) {
        event.poise = Within(json, "poise", 0.0, kMostHitValue, where);
    }
    if (json.contains("stamina")) {
        event.stamina = Within(json, "stamina", 0.0, kMostHitValue, where);
    }
    known.insert(known.end(), {"move", "step", "poise", "stamina"});
}

Event ParseEvent(const Json &json, std::size_t character, int action, const std::string &name, const std::string &where) {
    if (!json.is_object()) {
        throw std::runtime_error(std::format("{}: an event must be an object", where));
    }
    Event event;
    event.action = action;
    event.name = name;
    const std::string type = json.value("type", "");
    if (json.contains("from") == json.contains("after")) {
        throw std::runtime_error(std::format("{}: an event starts at from or just after after, one of them", where));
    }
    event.after = json.contains("after");
    event.from = Number(json, event.after ? "after" : "from", where);
    if (json.contains("to") == json.contains("until")) {
        throw std::runtime_error(std::format("{}: an event ends at to or short of until, one of them", where));
    }
    event.until = json.contains("until");
    event.to = Number(json, event.until ? "until" : "to", where);
    if (event.to < event.from) {
        throw std::runtime_error(std::format("{}: an event ends before it starts", where));
    }
    if (const auto in_action = json.find("in_action"); in_action != json.end()) {
        if (!in_action->is_boolean()) {
            throw std::runtime_error(std::format("{}: in_action must be true or false", where));
        }
        event.in_action = in_action->get<bool>();
    }
    if (const auto charge = json.find("charge"); charge != json.end()) {
        // Only Ruby's spell's charge is measured so far (its 60 ticks).
        if (character != 3) {
            throw std::runtime_error(std::format("{}: only Ruby's charge is measured (charge)", where));
        }
        if (*charge == "full") {
            event.charge = Charge::Full;
        } else if (*charge == "short") {
            event.charge = Charge::Short;
        } else {
            throw std::runtime_error(std::format("{}: charge must be full or short", where));
        }
    }
    std::vector<std::string_view> known = {"type", "from", "after", "to", "until", "in_action", "charge"};
    if (type == "attack") {
        event.type = Event::Type::Attack;
        const auto points = json.find("points");
        const auto capsules = json.find("capsules");
        if (points != json.end()) {
            if (!points->is_array()) {
                throw std::runtime_error(std::format("{}: points must be a list of the weapon's frames", where));
            }
            for (const Json &point : *points) {
                event.points.push_back(Point(point, where));
            }
        }
        if (capsules != json.end()) {
            if (!capsules->is_array()) {
                throw std::runtime_error(std::format("{}: capsules must be a list of pairs of the weapon's frames", where));
            }
            for (const Json &capsule : *capsules) {
                if (!capsule.is_array() || capsule.size() != 2) {
                    throw std::runtime_error(std::format("{}: a capsule is two of the weapon's frames, its ends", where));
                }
                event.capsules.push_back({Point(capsule[0], where), Point(capsule[1], where)});
            }
        }
        if (event.points.empty() && event.capsules.empty()) {
            throw std::runtime_error(std::format("{}: an attack needs its points or capsules (the weapon's frames, \"dcol1\")", where));
        }
        event.radius = static_cast<float>(Number(json, "radius", where));
        if (!(event.radius > 0.0f) || !(event.radius <= kMostRadius)) {
            throw std::runtime_error(std::format("{}: an attack's radius must be above 0, and at most {}", where, kMostRadius));
        }
        if (json.contains("damage")) {
            event.damage = Within(json, "damage", 0.0, kMostDamageScale, where);
        }
        if (json.contains("attack")) {
            // Below 10: a hit's id is its owner's number times 10 and its attack's.
            event.attack = Whole(json, "attack", 0, 9, where);
        }
        if (const auto knockback = json.find("knockback"); knockback != json.end()) {
            event.knockback = ParseKnockback(*knockback, where);
        }
        known.insert(known.end(), {"points", "capsules", "radius", "damage", "attack", "knockback"});
        ParseHitValues(json, event, where, known);
    } else if (type == "sound") {
        event.type = Event::Type::Sound;
        event.sound = Whole(json, "sound", 0, 65535, where);
        known.push_back("sound");
    } else if (type == "trail") {
        event.type = Event::Type::Trail;
        event.hold = Whole(json, "hold", 0, kMostTicks, where);
        event.fade = Within(json, "fade", 1.0, 1000.0, where);
        event.fade_out = Within(json, "fade_out", 1.0, 1000.0, where);
        known.insert(known.end(), {"hold", "fade", "fade_out"});
    } else if (type == "move") {
        event.type = Event::Type::Move;
        event.power = Within(json, "power", -kMostPush, kMostPush, where);
        event.power_decay = Within(json, "decay", 0.0, kMostPush, where);
        known.insert(known.end(), {"power", "decay"});
    } else if (type == "shake") {
        event.type = Event::Type::Shake;
        event.shake = Within(json, "height", 0.0, kMostPush, where);
        event.shake_decay = Within(json, "decay", 0.0, kMostPush, where);
        event.shake_frames = Whole(json, "frames", 0, kMostTicks, where);
        known.insert(known.end(), {"height", "decay", "frames"});
    } else if (type == "leap") {
        event.type = Event::Type::Leap;
        event.gravity = Within(json, "gravity", 0.001, 10.0, where);
        event.leap_frames = Within(json, "frames", 1.0, kMostTicks, where);
        known.insert(known.end(), {"gravity", "frames"});
    } else if (type == "wear") {
        event.type = Event::Type::Wear;
        event.wear = Within(json, "amount", 0.0, kMostPush, where);
        known.push_back("amount");
    } else if (type == "shot") {
        event.type = Event::Type::Shot;
        const std::string shot = json.value("shot", "");
        if (json.contains("damage")) {
            event.damage = Within(json, "damage", 0.0, kMostDamageScale, where);
        }
        known.insert(known.end(), {"shot", "damage"});
        ParseHitValues(json, event, where, known);
        if (shot == "pebble" || shot == "shockwave") {
            event.shot = shot == "pebble" ? Shot::Pebble : Shot::Shockwave;
            event.points.push_back(Point(json.contains("point") ? json.at("point") : Json(), where));
            known.push_back("point");
            if (event.shot == Shot::Pebble) {
                event.speed = Within(json, "speed", 0.0, kMostPush, where);
                known.push_back("speed");
            } else if (const auto knockback = json.find("knockback"); knockback != json.end()) {
                event.knockback = ParseKnockback(*knockback, where);
                known.push_back("knockback");
            }
        } else if (shot == "spell") {
            // Ruby's own: it reads and keeps her spell's place and way (ruby_effect_pos, ruby_effect_vec).
            if (character != 3) {
                throw std::runtime_error(std::format("{}: a spell is Ruby's alone", where));
            }
            event.shot = Shot::Spell;
            if (const auto twin = json.find("twin"); twin != json.end()) {
                if (!twin->is_boolean()) {
                    throw std::runtime_error(std::format("{}: twin must be true or false", where));
                }
                event.twin = twin->get<bool>();
            }
            known.push_back("twin");
        } else {
            throw std::runtime_error(std::format("{}: a shot must be a pebble, a spell or a shockwave", where));
        }
    } else if (type == "end_charge_glow") {
        // The glow her charge lit (ruby_effect_id).
        if (character != 3) {
            throw std::runtime_error(std::format("{}: end_charge_glow is Ruby's alone", where));
        }
        event.type = Event::Type::EndChargeGlow;
    } else if (type == "armor") {
        event.type = Event::Type::Armor;
        event.armor = Within(json, "armor", 0.0, kMostHitValue, where);
        if (!(event.armor > 0.0f)) {
            throw std::runtime_error(std::format("{}: an armor event's armor must be above 0", where));
        }
        known.push_back("armor");
    } else if (type == "invincible") {
        event.type = Event::Type::Invincible;
    } else {
        throw std::runtime_error(
            std::format("{}: an event's type must be attack, sound, trail, move, shake, leap, wear, shot, end_charge_glow, armor or invincible", where));
    }
    native_config::NoteUnknown(json, [&](std::string_view key) { return std::ranges::find(known, key) != known.end(); });
    return event;
}

void ParseActions(const Json &actions, std::size_t character, const std::string &where, std::vector<Event> &events) {
    if (!actions.is_array()) {
        throw std::runtime_error(std::format("{}: must be a list", where));
    }
    for (const Json &action : actions) {
        if (!action.is_object() || !action.contains("action")) {
            throw std::runtime_error(std::format("{}: an action needs its number in the key table (\"action\")", where));
        }
        const int         number = Whole(action, "action", 0, 255, where);
        const std::string name = action.value("name", "");
        const std::string at = std::format("{} action {}", where, number);
        const auto        list = action.find("events");
        if (list == action.end() || !list->is_array()) {
            throw std::runtime_error(std::format("{}: its events must be a list", at));
        }
        for (const Json &event : *list) {
            if (events.size() >= kMostEvents) {
                throw std::runtime_error(std::format("{}: more than {} events", where, kMostEvents));
            }
            events.push_back(ParseEvent(event, character, number, name, at));
        }
        native_config::NoteUnknown(action, [](std::string_view k) { return k == "action" || k == "name" || k == "events"; });
    }
}

struct Tracks {
    std::array<std::vector<Event>, 6>  actions;
    std::array<std::vector<Event>, 6>  aimed;
    std::array<std::optional<Body>, 6> bodies;
};

Tracks Parse(const Json &document) {
    Tracks     out;
    const auto characters = document.find("characters");
    if (characters == document.end() || !characters->is_object()) {
        throw std::runtime_error("characters must be an object of each character's actions");
    }
    for (const auto &[key, character] : characters->items()) {
        const auto index = std::ranges::find(kNames, key);
        if (index == kNames.end()) {
            throw std::runtime_error(std::format("{} isn't a character (toan, xiao, goro, ruby, ungaga, osmond)", key));
        }
        const auto number = static_cast<std::size_t>(index - kNames.begin());
        if (!character.is_object()) {
            throw std::runtime_error(std::format("{}: must be an object of its actions and body", key));
        }
        if (const auto actions = character.find("actions"); actions != character.end()) {
            ParseActions(*actions, number, key, out.actions[number]);
        }
        if (const auto aimed = character.find("aimed_actions"); aimed != character.end()) {
            if (!kAims[number]) {
                throw std::runtime_error(std::format("{}: only Xiao, Ruby and Osmond aim (aimed_actions)", key));
            }
            ParseActions(*aimed, number, std::format("{} aimed", key), out.aimed[number]);
        }
        if (const auto body = character.find("body"); body != character.end()) {
            if (!body->is_object()) {
                throw std::runtime_error(std::format("{}: body must be an object of height and radius", key));
            }
            const std::string where = std::format("{} body", key);
            Body made;
            made.height = Within(*body, "height", 0.0, kMostPush, where);
            if (!(made.height > 0.0f)) {
                throw std::runtime_error(std::format("{}: height must be above 0", where));
            }
            made.radius = body->contains("radius") ? Within(*body, "radius", 0.0, kMostPush, where) : 0.0f;
            if (const auto pivot = body->find("pivot"); pivot != body->end()) {
                const std::string at = std::format("{} pivot", where);
                if (!pivot->is_object()) {
                    throw std::runtime_error(std::format("{}: must be an object of point, most and level", at));
                }
                Pivot tilt;
                tilt.point = Point(pivot->contains("point") ? pivot->at("point") : Json(), at);
                tilt.most = pivot->contains("most") ? Within(*pivot, "most", 0.0, 60.0, at) : tilt.most;
                tilt.level = pivot->contains("level") ? Within(*pivot, "level", -kMostPush, kMostPush, at) : tilt.level;
                native_config::NoteUnknown(*pivot, [](std::string_view k) { return k == "point" || k == "most" || k == "level"; });
                made.pivot = std::move(tilt);
            }
            native_config::NoteUnknown(*body, [](std::string_view k) { return k == "height" || k == "radius" || k == "pivot"; });
            out.bodies[number] = made;
        }
        native_config::NoteUnknown(character, [](std::string_view k) { return k == "actions" || k == "aimed_actions" || k == "body"; });
    }
    native_config::NoteUnknown(document, [](std::string_view k) { return k == "schema_version" || k == "kind" || k == "characters"; });
    return out;
}

void Keep(Tracks tracks) {
    g_events = std::move(tracks.actions);
    g_aimed = std::move(tracks.aimed);
    g_bodies = tracks.bodies;
}

} // namespace

float Placed(float start, double frame) {
    return static_cast<float>(static_cast<double>(start) + frame);
}

void LoadActions() {
    Keep({});
    if (native_config::Read(kPath, kKind, [](const Json &document) { Keep(Parse(document)); })) {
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
        Keep(Parse(document));
    } catch (const std::exception &error) {
        std::println(stderr, "combat: {}: {}", PathsDisplay(shipped), error.what());
    }
}

bool LoadActionsText(std::string_view text, std::string *why) {
    Keep({});
    const Json document = Json::parse(text, nullptr, false);
    try {
        if (document.is_discarded() || document.value("kind", "") != kKind.name || document.value("schema_version", 0) != kKind.version) {
            throw std::runtime_error("not an actions' document of this version");
        }
        Keep(Parse(document));
        return true;
    } catch (const std::exception &error) {
        if (why != nullptr) {
            *why = error.what();
        }
    }
    return false;
}

std::vector<const Event *> ActiveEvents(Character character, bool aimed, float time, const std::function<std::optional<float>(int action)> &start) {
    std::vector<const Event *> active;
    // Each action's start asked once a call.
    std::array<std::optional<std::optional<float>>, 256> starts;
    for (const Event &event : Events(character, aimed)) {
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
        if ((event.after ? time > from : time >= from) && (event.until ? time < to : time <= to)) {
            active.push_back(&event);
        }
    }
    return active;
}

const std::vector<Event> &Events(Character character, bool aimed) {
    return (aimed ? g_aimed : g_events)[static_cast<std::size_t>(character)];
}

std::optional<Body> BodyOf(Character character) {
    return g_bodies[static_cast<std::size_t>(character)];
}

std::string_view CharacterName(Character character) {
    return kNames[static_cast<std::size_t>(character)];
}

} // namespace dc::combat
