#include "enemies/custom.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <format>
#include <map>
#include <ranges>
#include <stdexcept>
#include <string>
#include <tuple>
#include <vector>

#include "clsmes.hpp"
#include "data/data_read.hpp"
#include "enemies/floors.hpp"
#include "enemies/species.hpp"
#include "enemies/stats.hpp"
#include "item/framework.hpp"
#include "localize/localize.hpp"
#include "monstorunit.hpp"
#include "platform/datapacks.hpp"
#include "platform/native_config.hpp"
#include "text/gametext.hpp"

namespace dc::enemies {

using Json = nlohmann::json;
namespace native_config = platform::native_config;

namespace {

constexpr native_config::Kind kKind{.name = "enemy"};
constexpr std::string_view    kFolder = "gameplay/enemies/custom/";
// The lock-on window's message for a name_no (MonsterNameMake).
constexpr int kNameMessage = 3000;

std::vector<CustomSpecies>       g_species; // by entry, from kVanillaSpecies
std::vector<game::MONSTOR_MODEL> g_rows;    // each one's row, as the stats made it

// Its file's names, the packs' and the data's, each once whatever its case.
std::vector<std::string> DocumentFiles() {
    std::map<std::string, std::string> files;
    for (const std::string &name : platform::datapacks::Members(kFolder.substr(0, kFolder.size() - 1))) {
        files.try_emplace(vfs::FoldKey(name), name);
    }
    if (data::DataReadIndexed()) {
        for (const std::string &path : data::DataReadListFiles()) {
            if (path.size() > kFolder.size() && vfs::FoldKey(path.substr(0, kFolder.size())) == vfs::FoldKey(kFolder) &&
                path.find('/', kFolder.size()) == std::string::npos) {
                files.try_emplace(vfs::FoldKey(path.substr(kFolder.size())), path.substr(kFolder.size()));
            }
        }
    }
    std::vector<std::string> names;
    for (const std::string &name : std::views::values(files)) {
        names.push_back(name);
    }
    return names;
}

CustomSpecies Parse(std::string_view file, const Json &document) {
    native_config::NoteUnknown(document, {"schema_version", "kind", "id", "base", "stats", "model", "text", "elite_of", "chance"});
    CustomSpecies species;
    const Json   &id = native_config::At(document, "id");
    if (!id.is_string() || !item::ValidId(id.get_ref<const std::string &>()) || id.get_ref<const std::string &>().starts_with("vanilla:")) {
        throw std::runtime_error("id must be namespace:name in lower-case letters, digits and underscores, not in the vanilla namespace");
    }
    species.id = id.get<std::string>();
    // The bestiary saves a custom species' record under its ID, its length a byte.
    if (species.id.size() > 255) {
        throw std::runtime_error("id must be at most 255 bytes");
    }
    std::string expected = species.id;
    std::ranges::replace(expected, ':', '.');
    if (vfs::FoldKey(file) != vfs::FoldKey(expected + ".json")) {
        throw std::runtime_error(std::format("a species with id {} belongs in {}.json", species.id, expected));
    }
    const Json &base = native_config::At(document, "base");
    species.base = base.is_string() ? SpeciesEntry(base.get_ref<const std::string &>()) : -1;
    if (species.base < 0 || species.base >= kVanillaSpecies) {
        throw std::runtime_error(std::format("base {} is not a retail species", base.dump()));
    }
    // A boss, or a boss's part or effect, needs its own floor's script and map: no species stands in for one.
    if (game::MonstorTable[species.base].kind == game::MONSTER_KIND_NO_LOCK_ON) {
        throw std::runtime_error(std::format("base {} is a boss or a boss's part, which needs its own floor", base.get<std::string>()));
    }
    const Json stats = document.value("stats", Json::object());
    if (!stats.is_object()) {
        throw std::runtime_error("stats must be an object of the species' stats");
    }
    if (!stats.empty()) {
        species.stats = stats.dump();
        CheckCustomStats(species.stats, species.base);
    }
    if (const auto model = document.find("model"); model != document.end() && !model->is_null()) {
        const std::string path = model->is_string() ? model->get<std::string>() : std::string();
        const std::string folded = vfs::FoldKey(path);
        if (!folded.ends_with(".glb") && !folded.ends_with(".gltf")) {
            throw std::runtime_error("model must be a pack's .glb or .gltf");
        }
        if (platform::datapacks::Find(path).empty()) {
            throw std::runtime_error(std::format("model {} is in no pack", path));
        }
        species.model = path;
    }
    // An elite of a species (any, its own base or another): which, once every custom species is known, and how often.
    if (const auto elite = document.find("elite_of"); elite != document.end() && !elite->is_null()) {
        if (!elite->is_string() || elite->get_ref<const std::string &>() == species.id) {
            throw std::runtime_error("elite_of must name another species");
        }
        species.elite_of_id = elite->get<std::string>();
        const Json &chance = native_config::At(document, "chance");
        if (!chance.is_number_integer() || chance.get<long long>() < 1 || chance.get<long long>() > 100) {
            throw std::runtime_error("chance must be a whole percentage from 1 to 100");
        }
        species.chance = static_cast<int>(chance.get<long long>());
    } else if (document.contains("chance")) {
        throw std::runtime_error("chance needs elite_of: the species whose spawns it takes the place of");
    }
    const Json &text = native_config::At(document, "text");
    if (!text.is_object() || text.empty()) {
        throw std::runtime_error("text must give the species' name in at least one language");
    }
    for (const auto &[language, entry] : text.items()) {
        const Json &name = native_config::At(entry, "name");
        if (!name.is_string() || name.get_ref<const std::string &>().empty()) {
            throw std::runtime_error(std::format("text {}: name must be a string", language));
        }
        // Characters, not bytes: each of UTF-8's lead bytes begins one.
        const std::string &text = name.get_ref<const std::string &>();
        const auto characters = std::ranges::count_if(text, [](char c) { return (static_cast<unsigned char>(c) & 0xC0) != 0x80; });
        if (characters > kMostNameCharacters) {
            throw std::runtime_error(std::format("text {}: name is {} characters; the lock-on window shows {} at most", language, characters, kMostNameCharacters));
        }
        // The game's font draws a fixed set (no ';', '_', '~'): what it lacks shows as '?', said.
        std::vector<s16> codes;
        if (const int missing = text::GameTextEncode(text, codes); missing > 0) {
            native_config::Report(native_config::Current(),
                                  std::format("{}: text {}: name has {} character(s) the game's font can't draw, shown as '?'", species.id, language, missing));
        }
        native_config::NoteUnknown(entry, {"name"}, std::format("text.{}.", language));
        species.names[language] = name.get<std::string>();
    }
    return species;
}

// The codes a name is drawn from, by language and entry.
std::map<std::tuple<std::string, int>, std::vector<s16>> g_messages;

} // namespace

void LoadCustomSpecies() {
    ClearCustomSpecies();
    std::map<std::string, CustomSpecies> by_id;
    for (const std::string &name : DocumentFiles()) {
        native_config::Read(std::format("enemies/custom/{}", name), kKind, [&](const Json &document) {
            CustomSpecies     species = Parse(name, document);
            const std::string id = species.id;
            species.file = native_config::Current();
            by_id.insert_or_assign(id, std::move(species));
        });
    }
    for (auto &[id, species] : by_id) {
        if (static_cast<int>(g_species.size()) >= kMostCustomSpecies) {
            native_config::Report("gameplay/enemies/custom", std::format("more custom species than there are names for; {} and after left out", id));
            break;
        }
        // Its base's row until the stats are read (LoadSpeciesStats), named as itself from the start.
        g_rows.push_back(game::MonstorTable[species.base]);
        g_rows.back().name_no = static_cast<s16>(kCustomNameFirst + static_cast<int>(g_species.size()));
        g_species.push_back(std::move(species));
    }
    // The species each elite stands in for, now every custom species has its entry: one no loaded pack has leaves it an ordinary
    // species, said. An elite isn't asked for in place of another elite (only a spawn's own species rolls), so chains go no further.
    int total = 0;
    std::map<int, int> chances; // each species' elites' chances together
    for (CustomSpecies &species : g_species) {
        if (species.elite_of_id.empty()) {
            continue;
        }
        species.elite_of = SpeciesEntry(species.elite_of_id);
        if (species.elite_of < 0) {
            native_config::Report(species.file, std::format("{}: elite_of names {}, which no loaded species is; it's an ordinary species", species.id, species.elite_of_id));
            continue;
        }
        // A boss and its parts are placed by their floor's script, never drawn: an elite of one would never come.
        if (species.elite_of < kVanillaSpecies && game::MonstorTable[species.elite_of].kind == game::MONSTER_KIND_NO_LOCK_ON) {
            native_config::Report(species.file, std::format("{}: elite_of names {}, a boss or a boss's part, whose floor's script places it; it's an ordinary species",
                                                            species.id, species.elite_of_id));
            species.elite_of = -1;
            continue;
        }
        total = chances[species.elite_of] += species.chance;
        if (total > 100) {
            native_config::Report(species.file, std::format("{}: the elites of {} take more than every spawn together; those after 100% never come", species.id, species.elite_of_id));
        }
    }
}

std::vector<Elite> ElitesOf(int entry) {
    std::vector<Elite> elites;
    for (std::size_t index = 0; index < g_species.size(); index++) {
        if (g_species[index].elite_of == entry && entry >= 0) {
            elites.push_back({.entry = kVanillaSpecies + static_cast<int>(index), .chance = g_species[index].chance});
        }
    }
    return elites;
}

std::vector<int> FloorKinds(int dungeon, int floor, bool back) {
    const std::span<const int> listed = FloorSpecies(dungeon, floor, back);
    std::vector<int>           kinds(listed.begin(), listed.end());
    for (const int species : listed) {
        for (const Elite &elite : ElitesOf(species)) {
            if (static_cast<int>(kinds.size()) < kMostFloorSpecies && !std::ranges::contains(kinds, elite.entry)) {
                kinds.push_back(elite.entry);
            }
        }
    }
    return kinds;
}

void ClearCustomSpecies() {
    g_species.clear();
    g_rows.clear();
    g_messages.clear();
}

int SpeciesCount() {
    return kVanillaSpecies + static_cast<int>(g_species.size());
}

const CustomSpecies *CustomSpeciesAt(int entry) {
    const int index = entry - kVanillaSpecies;
    return index >= 0 && index < static_cast<int>(g_species.size()) ? &g_species[static_cast<std::size_t>(index)] : nullptr;
}

int CustomSpeciesEntry(std::string_view id) {
    const auto found = std::ranges::find(g_species, id, &CustomSpecies::id);
    return found != g_species.end() ? kVanillaSpecies + static_cast<int>(found - g_species.begin()) : -1;
}

int SpeciesBase(int entry) {
    if (entry >= 0 && entry < kVanillaSpecies) {
        return entry;
    }
    const CustomSpecies *custom = CustomSpeciesAt(entry);
    return custom != nullptr ? custom->base : -1;
}

const game::MONSTOR_MODEL *SpeciesRow(int entry) {
    if (entry >= 0 && entry < kVanillaSpecies) {
        return &game::MonstorTable[entry];
    }
    const int index = entry - kVanillaSpecies;
    return index >= 0 && index < static_cast<int>(g_rows.size()) ? &g_rows[static_cast<std::size_t>(index)] : nullptr;
}

void SetCustomRow(int entry, const game::MONSTOR_MODEL &row) {
    const int index = entry - kVanillaSpecies;
    if (index >= 0 && index < static_cast<int>(g_rows.size())) {
        g_rows[static_cast<std::size_t>(index)] = row;
        g_rows[static_cast<std::size_t>(index)].name_no = static_cast<s16>(kCustomNameFirst + index);
    }
}

bool IsCustomName(int name_no) {
    return name_no >= kCustomNameFirst;
}

std::string CustomSpeciesName(int entry, std::string_view language) {
    const CustomSpecies *custom = CustomSpeciesAt(entry);
    if (custom == nullptr) {
        return {};
    }
    for (const std::string_view wanted : {language, std::string_view("en_gb"), std::string_view("en_us")}) {
        if (const auto found = custom->names.find(std::string(wanted)); found != custom->names.end()) {
            return found->second;
        }
    }
    return custom->names.begin()->second;
}

short *CustomSpeciesMessage(int message) {
    const int entry = message - kNameMessage - kCustomNameFirst + kVanillaSpecies;
    if (message < kNameMessage + kCustomNameFirst || CustomSpeciesAt(entry) == nullptr) {
        return nullptr;
    }
    const std::string language = localize::LocalizeLanguageFile();
    auto [codes, made] = g_messages.try_emplace(std::tuple(language, entry));
    if (made) {
        text::GameTextEncode(CustomSpeciesName(entry, language), codes->second);
        // The game reads whole quadwords off a message's end, as it does off a file's.
        codes->second.resize((codes->second.size() + 7) & ~std::size_t{7}, game::MES_CODE_END);
    }
    return codes->second.data();
}

bool CouldBeCustomSpecies(std::string_view id) {
    return item::ValidId(id) && !id.starts_with("vanilla:");
}

} // namespace dc::enemies
