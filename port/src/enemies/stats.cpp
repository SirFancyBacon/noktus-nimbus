// nlohmann/json before the game headers, whose one-letter macros it cannot stand.
#include "enemies/stats.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <fstream>
#include <initializer_list>
#include <optional>
#include <print>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>

#include "combat/poise.hpp"
#include "enemies/custom.hpp"
#include "enemies/species.hpp"
#include "item/framework.hpp"
#include "item/host.hpp"
#include "monstorunit.hpp"
#include "platform/native_config.hpp"
#include "platform/paths.hpp"

namespace dc::enemies {

using Json = nlohmann::json;
namespace native_config = platform::native_config;

namespace {

constexpr const char         *kPath = "enemies/species.json";
constexpr const char         *kPatchPath = "enemies/species.patch.json";
constexpr native_config::Kind kKind{.name = "enemy_species"};
constexpr native_config::Kind kPatchKind{.name = "enemy_species_patch"};
constexpr int                 kSpecies = 167;
static_assert(sizeof(game::MonstorTable) / sizeof(game::MonstorTable[0]) == kSpecies);

// MonsterFamily's order: the weapons' busters' families.
constexpr std::array<std::string_view, 10> kFamilies = {"dino", "undead", "sea", "stone", "plant", "beast", "sky", "metal", "mimic", "mage"};
constexpr s16                              kMimic = 8;
// attachment_weight's order: the elements, as the hits name them.
constexpr std::array<std::string_view, 5> kElements = {"fire", "ice", "thunder", "wind", "holy"};
// effect_parameter's order: the characters.
constexpr std::array<std::string_view, 6> kCharacters = {"toan", "xiao", "goro", "ruby", "ungaga", "osmond"};

// A field's name, what it holds, and where.
constexpr std::array<std::string_view, 16> kFields = {"poise", "max_hp",       "defense",       "hardness",        "exp",     "money",
                                                       "money_chance", "steal_item",    "rare_item",       "drops",   "status_chance",
                                                       "item_damage_rate", "family",    "element_damage",  "damage_taken", "knockback"};

using Table = std::array<game::MONSTOR_MODEL, kSpecies>;

std::optional<Table> g_compiled; // the table as compiled, taken before the first document changes it

Table Compiled() {
    if (!g_compiled) {
        g_compiled.emplace();
        std::copy(std::begin(game::MonstorTable), std::end(game::MonstorTable), g_compiled->begin());
    }
    return *g_compiled;
}

// An item by its ID, the registry's or (not loaded, as the export runs) the vanilla one its number has; none (-1) null; 0, the game's
// empty item, which retail gives one species' rare drop (the Demon Shaft's cave bat: it takes the drop's place and drops nothing), 0.
Json ItemJson(int item) {
    if (item < 0) {
        return nullptr;
    }
    if (item == 0) {
        return 0;
    }
    const item::Def *def = item::Find(item);
    return def != nullptr ? Json(def->id) : Json(item::VanillaItemId(item));
}

Json Row(const game::MONSTOR_MODEL &model) {
    Json elements = Json::object();
    for (std::size_t i = 0; i < kElements.size(); i++) {
        elements[std::string(kElements[i])] = model.attachment_weight[i];
    }
    Json taken = Json::object();
    for (std::size_t i = 0; i < kCharacters.size(); i++) {
        taken[std::string(kCharacters[i])] = model.effect_parameter[i];
    }
    const auto family = static_cast<std::size_t>(model.attachment_kind);
    return {
        {"max_hp",           model.max_hp                                                               },
        {"defense",          model.defense                                                              },
        {"hardness",         model.hardness                                                             },
        {"exp",              model.exp                                                                  },
        {"money",            model.money                                                                },
        {"money_chance",     model.money_chance                                                         },
        {"steal_item",       ItemJson(model.steal_item)                                                 },
        {"rare_item",        ItemJson(model.rare_item)                                                  },
        {"drops",            model.drops_items != 0                                                     },
        {"status_chance",    model.status_chance                                                        },
        {"item_damage_rate", model.item_damage_rate                                                     },
        {"family",           family < kFamilies.size() ? Json(std::string(kFamilies[family])) : Json(nullptr)},
        {"element_damage",   std::move(elements)                                                        },
        {"damage_taken",     std::move(taken)                                                           },
        {"knockback",        model.knockback_scale                                                      },
    };
}

Json Document(const Table &table) {
    Json species = Json::object();
    for (int entry = 0; entry < kSpecies; entry++) {
        species[std::string(SpeciesId(entry))] = Row(table[static_cast<std::size_t>(entry)]);
    }
    return {
        {"schema_version", kKind.version     },
        {"kind",           kKind.name        },
        {"species",        std::move(species)}
    };
}

int Whole(const Json &value, std::string_view where, long long least, long long most) {
    const bool beyond = value.is_number_unsigned() && value.get<unsigned long long>() > static_cast<unsigned long long>(most);
    if (!value.is_number_integer() || beyond || value.get<long long>() < least || value.get<long long>() > most) {
        throw std::runtime_error(std::format("{} must be a whole number from {} to {}", where, least, most));
    }
    return static_cast<int>(value.get<long long>());
}

// 0, the game's empty item, is a rare drop's alone (retail's one use of it).
s16 Item(const Json &value, std::string_view where, bool empty_allowed) {
    if (value.is_null()) {
        return -1;
    }
    if (empty_allowed && value.is_number_integer() && value.get<long long>() == 0) {
        return 0;
    }
    const item::Def *def = value.is_string() ? item::Find(value.get_ref<const std::string &>()) : nullptr;
    if (def == nullptr) {
        throw std::runtime_error(std::format("{} names {}, which no item is", where, value.dump()));
    }
    return static_cast<s16>(def->number);
}

// A table of names to numbers (the elements', the characters'): every name where whole, any where patched.
// A patch notes each name it sets (part "<species> <field> <name>"), so packs setting different names of one table don't conflict.
template <std::size_t N>
void Named(const Json &value, std::string_view where, const std::array<std::string_view, N> &names, bool whole, long long least, long long most,
           s16 *out, native_config::Changes *changes, std::string_view part) {
    if (!value.is_object() || value.empty()) {
        throw std::runtime_error(std::format("{} must map names to numbers", where));
    }
    native_config::NoteUnknown(value, [&](std::string_view name) { return std::ranges::contains(names, name); }, std::format("{}.", where));
    for (std::size_t i = 0; i < N; i++) {
        const std::string name(names[i]);
        if (const auto found = value.find(name); found != value.end()) {
            out[i] = static_cast<s16>(Whole(*found, std::format("{}.{}", where, name), least, most));
            if (changes != nullptr) {
                changes->Set(std::format("{} {}", part, name), *found);
            }
        } else if (whole) {
            throw std::runtime_error(std::format("{} lacks {}", where, name));
        }
    }
}

using PoiseTable = std::array<std::optional<combat::PoiseSettings>, kSpecies>;

// A species' poise (combat/poise.hpp): null takes it away; an object sets the fields it names over what it had (in a whole document,
// nothing), the result needing its meter. A patch notes each field it sets, "<species> poise <field>".
void ApplyPoise(const Json &value, const std::string &where, std::optional<combat::PoiseSettings> &poise, native_config::Changes *changes) {
    const std::string at = std::format("{}.poise", where);
    if (value.is_null()) {
        poise.reset();
        if (changes != nullptr) {
            changes->Set(std::format("{} poise", where), value);
        }
        return;
    }
    if (!value.is_object() || value.empty()) {
        throw std::runtime_error(std::format("{} must be an object of the species' poise, or null for none", at));
    }
    native_config::NoteUnknown(value, {"meter", "flinch", "break", "immunity", "damage_bonus", "down"}, std::format("{}.", at));
    combat::PoiseSettings settings = poise.value_or(combat::PoiseSettings{});
    const auto            noted = [&](const char *name) {
        if (changes != nullptr) {
            changes->Set(std::format("{} poise {}", where, name), value[name]);
        }
    };
    const auto number = [&](const char *name, double least, double most, bool above) {
        const Json  &field = value[name];
        const double got = field.is_number() ? field.get<double>() : std::nan("");
        if (!std::isfinite(got) || got > most || (above ? got <= least : got < least)) {
            throw std::runtime_error(std::format("{}.{} must be a number {} {} and at most {}", at, name, above ? "above" : "from", least, most));
        }
        return static_cast<float>(got);
    };
    const auto word = [&](const char *name, std::initializer_list<std::string_view> words) {
        const Json &field = value[name];
        const auto  found = field.is_string() ? std::ranges::find(words, field.get<std::string>()) : words.end();
        if (found == words.end()) {
            throw std::runtime_error(std::format("{}.{} must be one of its words", at, name));
        }
        return static_cast<int>(found - words.begin());
    };
    if (value.contains("meter")) {
        settings.meter = number("meter", 0.0, 1000.0, true);
        noted("meter");
    }
    if (value.contains("flinch")) {
        settings.flinch = static_cast<combat::Flinch>(word("flinch", {"every", "heavy", "never"}));
        noted("flinch");
    }
    if (value.contains("break")) {
        settings.on_break = static_cast<combat::Break>(word("break", {"down", "stagger", "none"}));
        noted("break");
    }
    if (value.contains("immunity")) {
        settings.immunity = Whole(value["immunity"], std::format("{}.immunity", at), 0, 600);
        noted("immunity");
    }
    if (value.contains("damage_bonus")) {
        settings.damage_bonus = value["damage_bonus"].is_null() ? std::nullopt : std::optional(number("damage_bonus", 0.0, 100.0, false));
        noted("damage_bonus");
    }
    if (value.contains("down")) {
        const Json &down = value["down"];
        if (down.is_null()) {
            settings.down.reset();
        } else {
            if (!down.is_object()) {
                throw std::runtime_error(std::format("{}.down must be its down's frames, ground, still and upright, or null", at));
            }
            native_config::NoteUnknown(down, {"ground", "still", "upright"}, std::format("{}.down.", at));
            const auto frame = [&](const char *name) {
                if (!down.contains(name)) {
                    throw std::runtime_error(std::format("{}.down lacks {}", at, name));
                }
                return Whole(down[name], std::format("{}.down.{}", at, name), 0, 100000);
            };
            settings.down = combat::DownMarks{.ground = frame("ground"), .still = frame("still"), .upright = frame("upright")};
        }
        noted("down");
    }
    if (!(settings.meter > 0.0f)) {
        throw std::runtime_error(std::format("{} needs its meter", at));
    }
    poise = settings;
}

// One species' stats: every field where whole (a full document's), those it gives where patched; a patch says which it set.
// A mimic's family is what hides it in a chest as it spawns (SetupViewMonstor), so the mimics keep theirs and no other species takes it.
void Apply(const Json &row, std::string_view id, game::MONSTOR_MODEL &model, const game::MONSTOR_MODEL &compiled,
           std::optional<combat::PoiseSettings> &poise, bool whole, native_config::Changes *changes) {
    const std::string where(id);
    if (!row.is_object() || row.empty()) {
        throw std::runtime_error(std::format("{} must be an object of its stats", where));
    }
    native_config::NoteUnknown(row, [](std::string_view name) { return std::ranges::contains(kFields, name); }, std::format("{}.", where));
    const auto field = [&](const char *name, auto &&set) {
        if (const auto found = row.find(name); found != row.end()) {
            set(*found, std::format("{}.{}", where, name));
            // The tables note each name they set, themselves.
            if (changes != nullptr && std::string_view(name) != "element_damage" && std::string_view(name) != "damage_taken") {
                changes->Set(std::format("{} {}", where, name), *found);
            }
        } else if (whole) {
            throw std::runtime_error(std::format("{} lacks {}", where, name));
        }
    };
    // Its poise, which no species has as compiled: in a whole document too, only where it gives one.
    if (const auto found = row.find("poise"); found != row.end()) {
        ApplyPoise(*found, where, poise, changes);
    }
    field("max_hp", [&](const Json &v, const std::string &at) { model.max_hp = Whole(v, at, 1, 9999999); });
    field("defense", [&](const Json &v, const std::string &at) { model.defense = static_cast<s16>(Whole(v, at, 0, 32767)); });
    field("hardness", [&](const Json &v, const std::string &at) { model.hardness = static_cast<s16>(Whole(v, at, 0, 32767)); });
    field("exp", [&](const Json &v, const std::string &at) { model.exp = static_cast<s16>(Whole(v, at, 0, 32767)); });
    field("money", [&](const Json &v, const std::string &at) { model.money = Whole(v, at, 0, 65535); });
    field("money_chance", [&](const Json &v, const std::string &at) { model.money_chance = Whole(v, at, 0, 100); });
    field("steal_item", [&](const Json &v, const std::string &at) { model.steal_item = Item(v, at, false); });
    field("rare_item", [&](const Json &v, const std::string &at) { model.rare_item = Item(v, at, true); });
    field("drops", [&](const Json &v, const std::string &at) {
        if (!v.is_boolean()) {
            throw std::runtime_error(std::format("{} must be true or false", at));
        }
        model.drops_items = v.get<bool>() ? 1 : 0;
    });
    field("status_chance", [&](const Json &v, const std::string &at) { model.status_chance = static_cast<s16>(Whole(v, at, 0, 100)); });
    field("item_damage_rate", [&](const Json &v, const std::string &at) { model.item_damage_rate = static_cast<s16>(Whole(v, at, 0, 1000)); });
    field("family", [&](const Json &v, const std::string &at) {
        const auto found = v.is_string() ? std::ranges::find(kFamilies, v.get<std::string>()) : kFamilies.end();
        if (found == kFamilies.end()) {
            throw std::runtime_error(std::format("{} must be one of the families: dino, undead, sea, stone, plant, beast, sky, metal, mimic, mage", at));
        }
        const auto family = static_cast<s16>(found - kFamilies.begin());
        if ((family == kMimic) != (compiled.attachment_kind == kMimic)) {
            throw std::runtime_error(std::format("{}: only the mimics are of the mimic family, which hides them in chests, and they keep it", at));
        }
        model.attachment_kind = family;
    });
    // An element's percentage may be below 0 (the Ice Queen's ice and Vulcan's fire, -50): the monster takes nothing from it, as at 0.
    field("element_damage", [&](const Json &v, const std::string &at) {
        Named(v, at, kElements, whole, -1000, 1000, model.attachment_weight, changes, std::format("{} element_damage", where));
    });
    field("damage_taken", [&](const Json &v, const std::string &at) {
        Named(v, at, kCharacters, whole, 0, 1000, model.effect_parameter, changes, std::format("{} damage_taken", where));
    });
    field("knockback", [&](const Json &v, const std::string &at) {
        const float scale = v.is_number() ? v.get<float>() : -1.0f;
        if (!(scale >= 0.0f && scale <= 100.0f) || !std::isfinite(scale)) {
            throw std::runtime_error(std::format("{} must be a number from 0 to 100", at));
        }
        model.knockback_scale = scale;
    });
}

const Json &Species(const Json &document) {
    const Json &species = native_config::At(document, "species");
    if (!species.is_object()) {
        throw std::runtime_error("species must map species IDs to their stats");
    }
    return species;
}

int Entry(std::string_view id) {
    const int entry = SpeciesEntry(id);
    if (entry < 0 || entry >= kSpecies) {
        throw std::runtime_error(std::format("no species is {}", id));
    }
    return entry;
}

} // namespace

void LoadSpeciesStats() {
    const Table compiled = Compiled();
    Table       table = compiled;
    PoiseTable  poise{};
    native_config::Read(kPath, kKind, [&](const Json &document) {
        Table         parsed = compiled;
        PoiseTable    parsed_poise{};
        std::set<int> named;
        for (const auto &[id, row] : Species(document).items()) {
            const int entry = Entry(id);
            Apply(row, id, parsed[static_cast<std::size_t>(entry)], compiled[static_cast<std::size_t>(entry)], parsed_poise[static_cast<std::size_t>(entry)],
                  true, nullptr);
            named.insert(entry);
        }
        for (int entry = 0; entry < kSpecies; entry++) {
            if (!named.contains(entry)) {
                throw std::runtime_error(std::format("{} is missing: the document lists every species", SpeciesId(entry)));
            }
        }
        table = parsed;
        poise = parsed_poise;
    });
    // Every pack's patch over that, the lowest priority's first; one is applied whole or not at all.
    native_config::Changes changes;
    native_config::ReadEach(kPatchPath, kPatchKind, [&](const Json &document) {
        Table      patched = table;
        PoiseTable patched_poise = poise;
        for (const auto &[id, row] : Species(document).items()) {
            const auto entry = static_cast<std::size_t>(Entry(id));
            Apply(row, id, patched[entry], compiled[entry], patched_poise[entry], false, &changes);
        }
        table = patched;
        poise = patched_poise;
        changes.Commit();
    });
    std::copy(table.begin(), table.end(), std::begin(game::MonstorTable));
    combat::ClearSpeciesPoise();
    for (int entry = 0; entry < kSpecies; entry++) {
        combat::SetSpeciesPoise(entry, poise[static_cast<std::size_t>(entry)]);
    }
    // The custom species: each its base's row and poise as the documents and patches left them, its own stats over them (checked as it
    // was read, against the same base: what was used then is used now).
    for (int entry = kSpecies; entry < SpeciesCount(); entry++) {
        const CustomSpecies *custom = CustomSpeciesAt(entry);
        const auto           base = static_cast<std::size_t>(custom->base);
        game::MONSTOR_MODEL  row = table[base];
        auto                 own_poise = poise[base];
        if (!custom->stats.empty()) {
            try {
                const Json stats = Json::parse(custom->stats);
                // Its own poise replaces its base's whole, as CheckCustomStats checked it.
                if (stats.contains("poise")) {
                    own_poise.reset();
                }
                Apply(stats, "stats", row, compiled[base], own_poise, false, nullptr);
            } catch (const std::exception &error) {
                // Checked as it was read, against the same base, so not expected: its base's stats, said.
                native_config::Report(custom->file, std::format("{}: {}; it plays with its base's stats", custom->id, error.what()));
                row = table[base];
                own_poise = poise[base];
            }
        }
        SetCustomRow(entry, row);
        combat::SetSpeciesPoise(entry, own_poise);
    }
}

void CheckCustomStats(std::string_view stats, int base) {
    const Table compiled = Compiled();
    if (base < 0 || base >= kSpecies) {
        throw std::runtime_error("no retail species is its base");
    }
    game::MONSTOR_MODEL                  row = compiled[static_cast<std::size_t>(base)];
    std::optional<combat::PoiseSettings> poise;
    Apply(Json::parse(stats), "stats", row, compiled[static_cast<std::size_t>(base)], poise, false, nullptr);
}

bool ExportSpeciesStats(const std::filesystem::path &directory) {
    const std::filesystem::path file = directory / "gameplay" / kPath;
    std::error_code             error;
    std::filesystem::create_directories(file.parent_path(), error);
    std::ofstream stream(file, std::ios::binary | std::ios::trunc);
    stream << Document(Compiled()).dump(2) << '\n';
    if (error || !stream) {
        std::println(stderr, "cannot write {}", PathsDisplay(file));
        return false;
    }
    return true;
}

} // namespace dc::enemies
