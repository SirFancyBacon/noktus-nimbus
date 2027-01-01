#include "combat/monsters.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <map>
#include <print>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>

#include "enemies/custom.hpp"
#include "enemies/species.hpp"
#include "platform/native_config.hpp"

namespace dc::combat::monsters {

using Json = nlohmann::json;
namespace native_config = platform::native_config;

namespace {

constexpr const char         *kPath = "combat/monsters.json";
constexpr native_config::Kind kKind{.name = "combat_monsters"};

constexpr std::array<std::string_view, 6> kCharacters = {"toan", "xiao", "goro", "ruby", "ungaga", "osmond"};

// What a document may hold: a sphere can't reach past the world, nor a frame lie past the timeline's floats' whole numbers.
constexpr float  kMostRadius = 1000.0f;
constexpr double kMostFrame = 100000.0;

std::map<int, Species> g_species;

double Number(const Json &object, const char *key, double low, double high, const std::string &where) {
    const auto found = object.find(key);
    if (found == object.end() || !found->is_number() || !std::isfinite(found->get<double>())) {
        throw std::runtime_error(std::format("{}: {} must be a number", where, key));
    }
    const double value = found->get<double>();
    if (value < low || value > high) {
        throw std::runtime_error(std::format("{}: {} must be from {} to {}", where, key, low, high));
    }
    return value;
}

int Whole(const Json &object, const char *key, double low, double high, const std::string &where) {
    const double value = Number(object, key, low, high, where);
    if (value != std::floor(value)) {
        throw std::runtime_error(std::format("{}: {} must be a whole number", where, key));
    }
    return static_cast<int>(value);
}

std::string Point(const Json &object, const std::string &where) {
    const auto found = object.find("point");
    if (found == object.end() || !found->is_string() || found->get<std::string>().empty()) {
        throw std::runtime_error(std::format("{}: point must be a frame of the model's", where));
    }
    return found->get<std::string>();
}

// A shape's points: `point` for a sphere, or `capsule`, its two ends (docs/COMBAT_ACTIONS.md, "Capsules"); one of them.
std::pair<std::string, std::string> Shape(const Json &object, const std::string &where) {
    const auto capsule = object.find("capsule");
    if (capsule == object.end()) {
        return {Point(object, where), {}};
    }
    if (object.contains("point")) {
        throw std::runtime_error(std::format("{}: a point or a capsule, not both", where));
    }
    if (!capsule->is_array() || capsule->size() != 2 || !(*capsule)[0].is_string() || !(*capsule)[1].is_string() ||
        (*capsule)[0].get<std::string>().empty() || (*capsule)[1].get<std::string>().empty()) {
        throw std::runtime_error(std::format("{}: capsule must be two frames of the model's, its ends", where));
    }
    return {(*capsule)[0].get<std::string>(), (*capsule)[1].get<std::string>()};
}

float Radius(const Json &object, const std::string &where) {
    const auto radius = static_cast<float>(Number(object, "radius", 0.0, kMostRadius, where));
    if (!(radius > 0.0f)) {
        throw std::runtime_error(std::format("{}: radius must be above 0", where));
    }
    return radius;
}

std::string Name(const Json &object) {
    const auto found = object.find("name");
    return found != object.end() && found->is_string() ? found->get<std::string>() : std::string();
}

const Json &List(const Json &entry, const char *key, std::size_t most, const std::string &where) {
    const Json &list = entry.at(key);
    if (!list.is_array()) {
        throw std::runtime_error(std::format("{}: {} must be a list", where, key));
    }
    if (list.size() > most) {
        throw std::runtime_error(std::format("{}: {} holds at most {} (a monster's slots)", where, key, most));
    }
    return list;
}

Species ParseSpecies(const Json &entry, const std::string &where) {
    if (!entry.is_object()) {
        throw std::runtime_error(std::format("{}: must be an object of lists", where));
    }
    Species species;
    if (entry.contains("attacks")) {
        species.attacks.emplace();
        for (const Json &json : List(entry, "attacks", kMostAttacks, where)) {
            const std::string at = std::format("{} attack", where);
            if (!json.is_object()) {
                throw std::runtime_error(std::format("{}: must be an object", at));
            }
            Attack attack;
            attack.action = Whole(json, "action", 0, 255, at);
            attack.name = Name(json);
            attack.after = Number(json, "after", -kMostFrame, kMostFrame, at);
            attack.until = Number(json, "until", -kMostFrame, kMostFrame, at);
            if (attack.until < attack.after) {
                throw std::runtime_error(std::format("{}: it ends before it starts", at));
            }
            std::tie(attack.point, attack.end) = Shape(json, at);
            attack.radius = Radius(json, at);
            attack.damage = Whole(json, "damage", 0, 1000000, at);
            attack.flags = json.contains("flags") ? Whole(json, "flags", 0, 2147483647.0, at) : 0;
            attack.kind = json.contains("kind") ? Whole(json, "kind", 0, 255, at) : 0;
            attack.angle = json.contains("angle") ? static_cast<float>(Number(json, "angle", -360.0, 360.0, at)) : 0.0f;
            attack.poise = json.contains("poise") ? static_cast<float>(Number(json, "poise", 0.0, 1000.0, at)) : 0.0f;
            attack.stamina = json.contains("stamina") ? static_cast<float>(Number(json, "stamina", 0.0, 1000.0, at)) : 0.0f;
            native_config::NoteUnknown(json, {"action", "name", "after", "until", "point", "capsule", "radius", "damage", "flags", "kind", "angle", "poise", "stamina"});
            species.attacks->push_back(std::move(attack));
        }
    }
    if (entry.contains("body")) {
        species.body.emplace();
        for (const Json &json : List(entry, "body", kMostBody, where)) {
            const std::string at = std::format("{} body", where);
            if (!json.is_object()) {
                throw std::runtime_error(std::format("{}: must be an object", at));
            }
            Body body;
            std::tie(body.point, body.end) = Shape(json, at);
            body.radius = Radius(json, at);
            body.name = Name(json);
            if (json.contains("action") || json.contains("after") || json.contains("to")) {
                body.action = Whole(json, "action", 0, 255, at);
                body.after = Number(json, "after", -kMostFrame, kMostFrame, at);
                body.to = Number(json, "to", -kMostFrame, kMostFrame, at);
                if (body.to < body.after) {
                    throw std::runtime_error(std::format("{}: it ends before it starts", at));
                }
            }
            if (const auto taken = json.find("damage_taken"); taken != json.end()) {
                if (!taken->is_object()) {
                    throw std::runtime_error(std::format("{}: damage_taken must be an object of characters' percents", at));
                }
                for (const auto &[key, value] : taken->items()) {
                    const auto character = std::ranges::find(kCharacters, key);
                    if (character == kCharacters.end()) {
                        throw std::runtime_error(std::format("{}: {} isn't a character", at, key));
                    }
                    body.damage_taken[static_cast<std::size_t>(character - kCharacters.begin())] = Whole(*taken, key.c_str(), 0, 100000, at);
                }
            }
            native_config::NoteUnknown(json, {"point", "capsule", "radius", "name", "action", "after", "to", "damage_taken"});
            species.body->push_back(std::move(body));
        }
    }
    if (entry.contains("guard")) {
        species.guard.emplace();
        for (const Json &json : List(entry, "guard", kMostGuards, where)) {
            const std::string at = std::format("{} guard", where);
            if (!json.is_object()) {
                throw std::runtime_error(std::format("{}: must be an object", at));
            }
            Guard guard;
            guard.action = Whole(json, "action", 0, 255, at);
            guard.name = Name(json);
            // Whole frames: the game keeps a guard's window as whole frames.
            guard.from = Whole(json, "from", -kMostFrame, kMostFrame, at);
            guard.to = Whole(json, "to", -kMostFrame, kMostFrame, at);
            if (guard.to < guard.from) {
                throw std::runtime_error(std::format("{}: it ends before it starts", at));
            }
            native_config::NoteUnknown(json, {"action", "name", "from", "to"});
            species.guard->push_back(guard);
        }
    }
    if (entry.contains("move")) {
        species.move.emplace();
        for (const Json &json : List(entry, "move", kMostMoves, where)) {
            const std::string at = std::format("{} move", where);
            if (!json.is_object()) {
                throw std::runtime_error(std::format("{}: must be an object", at));
            }
            species.move->push_back({Point(json, at), Radius(json, at)});
            native_config::NoteUnknown(json, {"point", "radius"});
        }
    }
    native_config::NoteUnknown(entry, {"attacks", "body", "guard", "move"});
    return species;
}

// A document's species, each by its table entry.
std::map<int, Species> Parse(const Json &document) {
    const auto monsters = document.find("monsters");
    if (monsters == document.end() || !monsters->is_object()) {
        throw std::runtime_error("monsters must be an object of species by their IDs");
    }
    std::map<int, Species> out;
    for (const auto &[id, entry] : monsters->items()) {
        const int species = enemies::SpeciesEntry(id);
        if (species < 0) {
            throw std::runtime_error(std::format("{} isn't a species (docs/ENEMIES.md)", id));
        }
        out[species] = ParseSpecies(entry, id);
    }
    native_config::NoteUnknown(document, {"schema_version", "kind", "monsters"});
    return out;
}

} // namespace

void LoadMonsters() {
    g_species.clear();
    // A species a later pack names again replaces the earlier pack's: a conflict, said (docs/DOCUMENTS.md, "What is reported").
    native_config::Changes changes;
    native_config::ReadEach(kPath, kKind, [&changes](const Json &document) {
        for (auto &[entry, species] : Parse(document)) {
            g_species[entry] = std::move(species);
        }
        for (const auto &[id, entry] : document.at("monsters").items()) {
            changes.Set(std::format("{} spheres", id), entry); // the ID as the species has it: Parse found it
        }
        changes.Commit();
    });
}

const Species *Find(int entry) {
    if (const auto found = g_species.find(entry); found != g_species.end()) {
        return &found->second;
    }
    // A custom species the document doesn't name has its base's spheres, on its base's model.
    const int base = enemies::SpeciesBase(entry);
    const auto found = base != entry && base >= 0 ? g_species.find(base) : g_species.end();
    return found == g_species.end() ? nullptr : &found->second;
}

bool LoadMonstersText(std::string_view text, std::string *why) {
    g_species.clear();
    const Json document = Json::parse(text, nullptr, false);
    try {
        if (document.is_discarded() || document.value("kind", "") != kKind.name || document.value("schema_version", 0) != kKind.version) {
            throw std::runtime_error("not a monsters' document of this version");
        }
        g_species = Parse(document);
        return true;
    } catch (const std::exception &error) {
        if (why != nullptr) {
            *why = error.what();
        }
    }
    return false;
}

namespace {

// A float as the shortest number that reads back as it.
double Short(float value) {
    return std::stod(std::format("{}", value));
}

} // namespace

Json ToJson(const Species &species) {
    Json entry = Json::object();
    const auto shape = [](const std::string &point, const std::string &end) {
        return end.empty() ? Json{{"point", point}} : Json{{"capsule", {point, end}}};
    };
    const auto named = [](Json &json, const std::string &name) {
        if (!name.empty()) {
            json["name"] = name;
        }
    };
    if (species.attacks) {
        Json list = Json::array();
        for (const Attack &attack : *species.attacks) {
            Json json = {{"action", attack.action}};
            named(json, attack.name);
            json.update({{"after", attack.after}, {"until", attack.until}});
            json.update(shape(attack.point, attack.end));
            json.update({{"radius", Short(attack.radius)}, {"damage", attack.damage}, {"flags", attack.flags}, {"kind", attack.kind}});
            if (attack.angle != 0.0f) {
                json["angle"] = Short(attack.angle);
            }
            if (attack.poise != 0.0f) {
                json["poise"] = Short(attack.poise);
            }
            if (attack.stamina != 0.0f) {
                json["stamina"] = Short(attack.stamina);
            }
            list.push_back(std::move(json));
        }
        entry["attacks"] = std::move(list);
    }
    if (species.body) {
        Json list = Json::array();
        for (const Body &body : *species.body) {
            Json json = shape(body.point, body.end);
            json["radius"] = Short(body.radius);
            if (body.action) {
                json["action"] = *body.action;
                named(json, body.name);
                json.update({{"after", body.after}, {"to", body.to}});
            }
            Json taken = Json::object();
            for (std::size_t i = 0; i < kCharacters.size(); i++) {
                if (body.damage_taken[i] != 100) {
                    taken[std::string(kCharacters[i])] = body.damage_taken[i];
                }
            }
            if (!taken.empty()) {
                json["damage_taken"] = std::move(taken);
            }
            list.push_back(std::move(json));
        }
        entry["body"] = std::move(list);
    }
    if (species.guard) {
        Json list = Json::array();
        for (const Guard &guard : *species.guard) {
            Json json = {{"action", guard.action}};
            named(json, guard.name);
            json.update({{"from", guard.from}, {"to", guard.to}});
            list.push_back(std::move(json));
        }
        entry["guard"] = std::move(list);
    }
    if (species.move) {
        Json list = Json::array();
        for (const Move &move : *species.move) {
            list.push_back({{"point", move.point}, {"radius", Short(move.radius)}});
        }
        entry["move"] = std::move(list);
    }
    return entry;
}

} // namespace dc::combat::monsters
