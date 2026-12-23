// nlohmann/json before the game headers, whose one-letter macros it cannot stand.
#include "world/vegetation.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <format>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "crowns.hpp"
#include "data/stand_ins.hpp"
#include "platform/native_config.hpp"

namespace dc::world::vegetation {

using Json = nlohmann::json;
namespace native_config = platform::native_config;

namespace {

constexpr const char         *kPath = "visuals/vegetation.json";
constexpr native_config::Kind kKind{.name = "vegetation"};

// A row's fields that are the plants' own, beside the stand-in rule's (data::stand_ins::kFields).
constexpr std::array<std::string_view, 7> kOwnFields = {"trunk", "rock", "bark", "moss", "overgrown", "mat", "fringe"};

std::string Text(const Json &row, const char *key) {
    const Json &value = native_config::At(row, key);
    if (!value.is_string() || value.get<std::string>().empty()) {
        throw std::runtime_error(std::format("{} must be a name", key));
    }
    return value.get<std::string>();
}

// The rules of the document used, every one, for a later claim of another kind to take some away from or give back (stand_ins::Claim).
std::vector<game::crowns::Rule> g_read;

// The plants' engine given the rules read that the claims keep.
void Use(const std::vector<bool> &kept) {
    std::vector<game::crowns::Rule> crowns;
    for (std::size_t i = 0; i < g_read.size() && i < kept.size(); i++) {
        if (kept[i]) {
            crowns.push_back(g_read[i]);
        }
    }
    game::crowns::SetRules(std::move(crowns));
}

} // namespace

void Load() {
    std::vector<game::crowns::Rule>    used;
    std::vector<data::stand_ins::Rule> claimed;
    std::string                        source; // the document used, as the log names it; empty where none is
    native_config::Read(kPath, kKind, [&](const Json &document) {
        std::vector<game::crowns::Rule>    read;
        std::vector<data::stand_ins::Rule> stood;
        if (document.contains("crowns")) {
            for (const Json &row : native_config::Array(document, "crowns")) {
                // The model framework's stand-in rule (data/stand_ins.hpp): which cards, what model, how it's laid; then the plants' own.
                const data::stand_ins::Rule stand_in = data::stand_ins::Read(row);
                game::crowns::Rule          rule;
                rule.picture = stand_in.picture;
                rule.region = stand_in.region;
                rule.model = stand_in.model;
                rule.only_joining = stand_in.only_joining;
                rule.by_corners = stand_in.by_corners;
                rule.each_card = stand_in.each_card;
                rule.poles = stand_in.poles;
                if (row.contains("trunk")) {
                    const Json &trunk = native_config::At(row, "trunk");
                    if (!trunk.is_boolean()) {
                        throw std::runtime_error(std::format("{}: trunk must be true or false", rule.picture));
                    }
                    rule.trunk = trunk.get<bool>();
                    if (rule.trunk && (rule.poles || rule.each_card)) {
                        throw std::runtime_error(std::format("{}: a rule is one of each_card, poles and trunk", rule.picture));
                    }
                }
                if (row.contains("rock")) {
                    const Json &rock = native_config::At(row, "rock");
                    if (!rock.is_boolean()) {
                        throw std::runtime_error(std::format("{}: rock must be true or false", rule.picture));
                    }
                    rule.rock = rock.get<bool>();
                    if (rule.rock && (rule.poles || rule.each_card || rule.trunk)) {
                        throw std::runtime_error(std::format("{}: a rule is one of each_card, poles, trunk and rock", rule.picture));
                    }
                }
                if (row.contains("bark")) {
                    const Json &bark = native_config::At(row, "bark");
                    if (!bark.is_boolean()) {
                        throw std::runtime_error(std::format("{}: bark must be true or false", rule.picture));
                    }
                    rule.bark = bark.get<bool>();
                    if (rule.bark && (rule.poles || rule.each_card || rule.trunk || rule.rock)) {
                        throw std::runtime_error(std::format("{}: a rule is one of each_card, poles, trunk, rock and bark", rule.picture));
                    }
                }
                if (row.contains("overgrown")) {
                    const Json &overgrown = native_config::At(row, "overgrown");
                    if (!overgrown.is_boolean()) {
                        throw std::runtime_error(std::format("{}: overgrown must be true or false", rule.picture));
                    }
                    rule.overgrown = overgrown.get<bool>();
                    if (rule.overgrown && (rule.poles || rule.each_card || rule.trunk || rule.rock || rule.bark)) {
                        throw std::runtime_error(std::format("{}: a rule is one of each_card, poles, trunk, rock, bark and overgrown", rule.picture));
                    }
                }
                if (row.contains("mat")) {
                    const Json &mat = native_config::At(row, "mat");
                    if (!mat.is_boolean()) {
                        throw std::runtime_error(std::format("{}: mat must be true or false", rule.picture));
                    }
                    rule.mat = mat.get<bool>();
                    if (rule.mat && (rule.poles || rule.each_card || rule.trunk || rule.rock || rule.bark || rule.overgrown)) {
                        throw std::runtime_error(std::format("{}: a rule is one of each_card, poles, trunk, rock, bark, overgrown and mat", rule.picture));
                    }
                }
                if (row.contains("fringe")) {
                    const Json &fringe = native_config::At(row, "fringe");
                    if (!fringe.is_boolean()) {
                        throw std::runtime_error(std::format("{}: fringe must be true or false", rule.picture));
                    }
                    rule.fringe = fringe.get<bool>();
                    if (rule.fringe && (rule.poles || rule.each_card || rule.trunk || rule.rock || rule.bark || rule.overgrown || rule.mat)) {
                        throw std::runtime_error(std::format("{}: a rule is one of each_card, poles, trunk, rock, bark, overgrown, mat and fringe", rule.picture));
                    }
                }
                if (row.contains("moss")) {
                    const Json &moss = native_config::At(row, "moss");
                    if (!rule.bark) {
                        throw std::runtime_error(std::format("{}: moss is a bark rule's", rule.picture));
                    }
                    if (!moss.is_object()) {
                        throw std::runtime_error(std::format("{}: moss must be an object: way, thick, edge", rule.picture));
                    }
                    const std::string way = Text(moss, "way");
                    if (way != "u" && way != "v") {
                        throw std::runtime_error(std::format("{}: moss's way must be u or v", rule.picture));
                    }
                    game::crowns::MossPlace place{.way_u = way == "u",
                                                  .thick = native_config::Float(native_config::At(moss, "thick")),
                                                  .edge = native_config::Float(native_config::At(moss, "edge"))};
                    if (!(place.thick >= 0.0f && place.thick <= 1.0f && place.edge >= 0.0f && place.edge <= 1.0f && place.thick != place.edge)) {
                        throw std::runtime_error(std::format("{}: moss's thick and edge must be from 0 to 1, apart", rule.picture));
                    }
                    native_config::NoteUnknown(moss, {"way", "thick", "edge"}, "crowns.moss.");
                    rule.moss = place;
                }
                if (rule.by_corners && (rule.each_card || rule.poles || rule.trunk || rule.rock || rule.bark || rule.overgrown || rule.mat || rule.fringe)) {
                    throw std::runtime_error(std::format("{}: by_corners is a crown's, not with each_card, poles, trunk, rock, bark, overgrown, mat or fringe", rule.picture));
                }
                native_config::NoteUnknown(
                    row,
                    [](std::string_view name) {
                        return data::stand_ins::IsField(name) ||
                               std::ranges::find(kOwnFields, name) != kOwnFields.end();
                    },
                    "crowns.");
                read.push_back(std::move(rule));
                stood.push_back(stand_in);
            }
        }
        data::stand_ins::CheckOverlaps(stood);
        native_config::NoteUnknown(document, {"schema_version", "kind", "crowns"});
        // Used from here: its regions claimed once the reading is done, a rule over one another kind's document in a later pack stands in
        // for left out.
        used = std::move(read);
        claimed = std::move(stood);
        source = native_config::Current();
    });
    g_read = std::move(used);
    Use(data::stand_ins::Claim(kKind.name, source, claimed, Use));
}

} // namespace dc::world::vegetation
