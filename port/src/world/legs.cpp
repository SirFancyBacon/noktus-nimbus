// nlohmann/json before the game headers, whose one-letter macros it cannot stand.
#include "world/legs.hpp"

#include <nlohmann/json.hpp>

#include <format>
#include <map>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "enemies/custom.hpp"
#include "enemies/species.hpp"
#include "platform/native_config.hpp"

namespace dc::world::legs {

using Json = nlohmann::json;
namespace native_config = platform::native_config;
using game::foot_ik::LegNames;

namespace {

constexpr const char         *kPath = "visuals/legs.json";
constexpr native_config::Kind kKind{.name = "legs"};

std::map<int, std::vector<LegNames>> g_monsters;

// A frame's name as a document gives it.
std::string Frame(const Json &value, const std::string &what) {
    if (!value.is_string() || value.get<std::string>().empty()) {
        throw std::runtime_error(std::format("{} must be a frame's name", what));
    }
    return value.get<std::string>();
}

// `where` names the leg (`monsters.vanilla:dran[0]`).
LegNames ParseLeg(const Json &row, const std::string &where) {
    if (!row.is_object()) {
        throw std::runtime_error(std::format("{} must be an object", where));
    }
    LegNames leg;
    leg.hip = Frame(native_config::At(row, "hip"), where + ".hip");
    leg.knee = Frame(native_config::At(row, "knee"), where + ".knee");
    leg.ankle = Frame(native_config::At(row, "ankle"), where + ".ankle");
    if (row.contains("foot")) {
        leg.foot = Frame(row["foot"], where + ".foot");
    }
    if (row.contains("toe")) {
        leg.toe = Frame(row["toe"], where + ".toe");
    }
    if (row.contains("carried")) {
        for (const Json &joint : native_config::Array(row, "carried")) {
            leg.carried.push_back(Frame(joint, where + ".carried"));
        }
        if (leg.carried.size() > game::foot_ik::kMostCarriedJoints) {
            throw std::runtime_error(std::format("{} carries at most {} joints", where, game::foot_ik::kMostCarriedJoints));
        }
    }
    // Each frame once in a leg (a foot may be its ankle's frame, as one left out is): one named twice would be turned twice.
    std::vector<std::string> frames = {leg.hip, leg.knee, leg.ankle};
    if (!leg.foot.empty() && leg.foot != leg.ankle) {
        frames.push_back(leg.foot);
    }
    if (!leg.toe.empty()) {
        frames.push_back(leg.toe);
    }
    frames.insert(frames.end(), leg.carried.begin(), leg.carried.end());
    for (std::size_t i = 0; i < frames.size(); ++i) {
        for (std::size_t j = i + 1; j < frames.size(); ++j) {
            if (frames[i] == frames[j]) {
                throw std::runtime_error(std::format("{} names {} twice", where, frames[i]));
            }
        }
    }
    native_config::NoteUnknown(row, {"hip", "knee", "ankle", "foot", "toe", "carried"}, where + ".");
    return leg;
}

// A document's species, each by its table entry.
std::map<int, std::vector<LegNames>> Parse(const Json &document) {
    const auto monsters = document.find("monsters");
    if (monsters == document.end() || !monsters->is_object()) {
        throw std::runtime_error("monsters must be an object of species by their IDs");
    }
    std::map<int, std::vector<LegNames>> out;
    for (const auto &[id, legs] : monsters->items()) {
        const int species = enemies::SpeciesEntry(id);
        if (species < 0) {
            throw std::runtime_error(std::format("{} isn't a species (docs/ENEMIES.md)", id));
        }
        if (!legs.is_array() || (!legs.empty() && legs.size() != 2 && legs.size() != 4)) {
            throw std::runtime_error(std::format("{}'s legs must be a list of two or four (the hind pair first), or none", id));
        }
        std::vector<LegNames> read;
        for (std::size_t i = 0; i < legs.size(); ++i) {
            read.push_back(ParseLeg(legs[i], std::format("monsters.{}[{}]", id, i)));
        }
        out[species] = std::move(read);
    }
    native_config::NoteUnknown(document, {"schema_version", "kind", "monsters"});
    return out;
}

} // namespace

void Load() {
    g_monsters.clear();
    // A species a later pack names again replaces the earlier pack's: a conflict, said (docs/DOCUMENTS.md, "What is reported").
    native_config::Changes changes;
    native_config::ReadEach(kPath, kKind, [&changes](const Json &document) {
        for (auto &[entry, legs] : Parse(document)) {
            g_monsters[entry] = std::move(legs);
        }
        for (const auto &[id, legs] : document.at("monsters").items()) {
            changes.Set(std::format("{} legs", id), legs); // the ID as the species has it: Parse found it
        }
        changes.Commit();
    });
}

const std::vector<LegNames> *ForMonster(int entry) {
    if (const auto found = g_monsters.find(entry); found != g_monsters.end()) {
        return &found->second;
    }
    // A custom species walks on its base's legs, its base's model.
    const int base = enemies::SpeciesBase(entry);
    const auto found = base != entry && base >= 0 ? g_monsters.find(base) : g_monsters.end();
    return found == g_monsters.end() ? nullptr : &found->second;
}

bool LoadText(std::string_view text, std::string *why) {
    g_monsters.clear();
    const Json document = Json::parse(text, nullptr, false);
    try {
        if (document.is_discarded() || document.value("kind", "") != kKind.name || document.value("schema_version", 0) != kKind.version) {
            throw std::runtime_error("not a legs document of this version");
        }
        g_monsters = Parse(document);
        return true;
    } catch (const std::exception &error) {
        if (why != nullptr) {
            *why = error.what();
        }
    }
    return false;
}

} // namespace dc::world::legs
