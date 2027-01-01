#include "platform/datapacks.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <format>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <print>
#include <ranges>
#include <stdexcept>
#include <set>
#include <string>
#include <system_error>
#include <unordered_map>
#include <utility>
#include <vector>

#include "app/version.hpp"
#include "noktus/pack_list.hpp"
#include "noktus/pack_manifest.hpp"
#include "platform/config.hpp"
#include "platform/mod_report.hpp"
#include "platform/pack_settings.hpp"
#include "platform/pack_zip.hpp"
#include "platform/paths.hpp"

namespace dc::platform::datapacks {

namespace {

constexpr int kSchemaVersion = 1;

/**
 * An enabled pack and the files it held when it loaded.
 */
struct Pack {
    std::string                                  id;   /**< Its manifest's ID, or its folder's name where it states none (Loaded). */
    std::string                                  root; /**< Its folder, as the log names it. */
    std::shared_ptr<const vfs::Mount>            mount;
    std::unordered_map<std::string, std::size_t> files; /**< Each file's entry, by its case-folded path. */
    std::unordered_map<std::string, std::string> copies; /**< Each copy (copies.json) as the pack spells it, by its case-folded path. */
};

/**
 * Enabled packs, highest priority first. A lookup reads only what each pack held when it loaded: the mount would look on disk for a
 * file it doesn't know, a check per pack on every miss, and on Windows the antivirus scans each one (docs/PC.md, on `pack`). Loaded
 * once, before anything reads the packs from another thread.
 */
std::vector<Pack> packs;
// The loaded packs' IDs (Loaded), and each one's compat where it states one (CompatOf).
std::set<std::string>              loaded_ids;
std::map<std::string, std::string> compats;
// The loaded packs that offer settings, in load order, and each one's folder as the log names its files.
std::vector<PackSettings> settings;
std::vector<std::string>  settings_roots;
// The settings the loaded packs hold, in load order.
std::vector<Hold> holds;
// The player's choices as the packs loaded: what the documents read from here take, so a choice made in Options meanwhile waits for the
// next start, and the readers never see the config change under them.
std::map<std::string, std::map<std::string, std::string>> settings_chosen;
std::map<std::string, std::map<std::string, std::string>> settings_at_start; // What the packs were loaded with, before any character's.
std::atomic<std::uint64_t> generation = 0;

void Diagnostic(const std::filesystem::path &path, std::string_view message, mod_report::Kind kind = mod_report::Kind::Problem) {
    std::println(stderr, "datapacks: {}: {}", PathsDisplay(path), message);
    mod_report::Add(kind, PathsDisplay(path), message);
}

// Whether two packs holding a file is no conflict: one the game reads from every pack that has it, each adding to the last
// (patches, strings, tags, music, the combat rules, monsters' spheres and legs: their own reports say what one pack changes of
// another's), rather than from the highest-priority one alone; one each pack's own code reads from that pack alone (its
// scripts); or one it never reads, a pack's own files at its root (its manifest, a README, a licence, a preview) and notes anywhere.
bool NoConflict(std::string_view folded) {
    return folded.ends_with(".patch.json") || folded.starts_with("lang/") || folded.starts_with("gameplay/tags/") ||
           folded == "gameplay/audio/music.json" || folded == "gameplay/combat/rules.json" || folded == "gameplay/combat/monsters.json" ||
           folded == "gameplay/visuals/legs.json" || folded.starts_with("scripts/") || !folded.contains('/') || folded.ends_with(".md") ||
           folded.ends_with(".txt");
}

// A pack the player switched on, where it was found.
struct Listed {
    std::string                       folder;
    std::filesystem::path             path;
    std::shared_ptr<const vfs::Mount> mount;
};

nlohmann::json ReadJson(const std::filesystem::path &path) {
    std::ifstream stream(path, std::ios::binary);
    return nlohmann::json::parse(stream, nullptr, false);
}

// The packs a list turns on. A player's list (not the game's own) names renamed packs by their new names, and also turns on the
// game's defaults it hasn't been offered (noktus/pack_list.hpp), before its own, so the player's packs win over them as on a
// fresh setup.
std::vector<Listed> ReadConfig(const std::filesystem::path &directory, const std::filesystem::path &shipped,
                               const std::filesystem::path &config, bool players) {
    const auto shipped_list = shipped.empty() ? nlohmann::json() : ReadJson(shipped / "datapacks.json");
    const auto own = [&](const std::string &folder) {
        std::error_code error;
        return vfs::SafeRelative(folder) && (std::filesystem::is_directory(directory / PathsFromUtf8(folder), error) ||
                                             std::filesystem::is_regular_file(directory / PathsFromUtf8(folder + ".zip"), error));
    };
    const auto root = players ? noktus::packs::WithRenames(ReadJson(config), shipped_list, own) : ReadJson(config);
    const auto version = root.is_object() ? root.find("schema_version") : root.end();
    if (!root.is_object() || version == root.end() || !version->is_number_integer() || *version != kSchemaVersion ||
        !root.contains("load_order") || !root["load_order"].is_array()) {
        throw std::runtime_error("expected schema_version 1 and a load_order array");
    }
    nlohmann::json order = nlohmann::json::array();
    if (players && !shipped.empty()) {
        for (const std::string &pack : noktus::packs::NewDefaults(root, shipped_list)) {
            std::println(stderr, "datapacks: {}: on by default since this list was saved; turned on", pack);
            order.push_back(pack);
        }
    }
    order.insert(order.end(), root["load_order"].begin(), root["load_order"].end());
    std::vector<Listed> configured;
    for (const auto &entry : order) {
        if (!entry.is_string()) {
            throw std::runtime_error("load_order entries must be pack names");
        }
        const auto                 &folder = entry.get_ref<const std::string &>();
        const std::filesystem::path name = PathsFromUtf8(folder);
        if (!vfs::SafeRelative(folder) || std::distance(name.begin(), name.end()) != 1) {
            throw std::runtime_error("load_order contains an unsafe pack name");
        }
        // The player's own copy of a pack the game ships wins over the game's.
        std::error_code error;
        const std::filesystem::path archive = directory / PathsFromUtf8(folder + ".zip");
        if (std::filesystem::is_directory(directory / name, error)) {
            configured.push_back({.folder = folder, .path = directory / name, .mount = vfs::OpenDirectory(directory / name, true)});
        } else if (std::filesystem::is_regular_file(archive, error)) {
            // A pack kept as its ZIP, read in place (platform/pack_zip.hpp); a folder of the same name wins.
            std::string why;
            if (std::shared_ptr<const vfs::Mount> mount = OpenPackZip(archive, why)) {
                configured.push_back({.folder = folder, .path = archive, .mount = std::move(mount)});
            } else {
                Diagnostic(archive, std::format("can't be read as a ZIP ({}); skipped", why));
            }
        } else if (!shipped.empty() && std::filesystem::is_directory(shipped / name, error)) {
            configured.push_back({.folder = folder, .path = shipped / name, .mount = vfs::OpenDirectory(shipped / name, true)});
        } else {
            Diagnostic(directory / name, "pack is missing, or neither a folder nor a .zip; skipped");
        }
    }
    return configured;
}

// A pack's copies.json ({"schema_version": 1, "kind": "copies", "copies": {"file": ["other path", ...]}}): each of its files that also
// stands at other paths, the same picture's copies in other areas' folders, say, so a pack holds it once. Each other path is found as the
// file itself, unless the pack holds a file there of its own. What it can't use is said and skipped. A picture's other form goes with it:
// where the pack holds a listed PNG's KTX2 (its pictures compressed for the GPU) or a listed KTX2's PNG, each copy has that too, as the
// game looks for a picture in either form.
void AddCopies(Pack &pack, const std::filesystem::path &folder) {
    const auto found = pack.files.find("copies.json");
    if (found == pack.files.end()) {
        return;
    }
    const std::filesystem::path path = folder / "copies.json";
    std::vector<std::uint8_t> bytes;
    if (!vfs::Read(vfs::Ref(pack.mount, found->second), bytes)) {
        Diagnostic(path, "cannot be read; its copies skipped");
        return;
    }
    // Checked by kind before it's read, so a mistyped file is said and skipped, never thrown at loading.
    const nlohmann::json root = nlohmann::json::parse(bytes.begin(), bytes.end(), nullptr, false);
    const auto version = root.is_object() ? root.find("schema_version") : root.end();
    const auto kind = root.is_object() ? root.find("kind") : root.end();
    const auto copies = root.is_object() ? root.find("copies") : root.end();
    if (!root.is_object() || version == root.end() || !version->is_number_integer() || *version != 1 || kind == root.end() || !kind->is_string() ||
        *kind != "copies" || copies == root.end() || !copies->is_object()) {
        Diagnostic(path, "expected schema_version 1, kind \"copies\" and a copies object; its copies skipped");
        return;
    }
    // A picture's other form: the same path as .ktx2 for a .png, or the other way round; empty for any other file.
    const auto twin = [](std::string_view path) {
        std::string folded = vfs::FoldKey(path);
        const std::size_t cut = folded.ends_with(".png") ? 4 : folded.ends_with(".ktx2") ? 5 : 0;
        if (cut == 0) {
            return std::string{};
        }
        const bool png = cut == 4;
        return std::string(path.substr(0, path.size() - cut)) + (png ? ".ktx2" : ".png");
    };
    std::vector<std::pair<std::string, std::size_t>> twins; // after the listed copies, so one listed itself wins
    for (const auto &[file, others] : copies->items()) {
        const auto source = pack.files.find(vfs::FoldKey(file));
        if (!vfs::SafeRelative(file) || source == pack.files.end() || pack.copies.contains(vfs::FoldKey(file)) || !others.is_array()) {
            Diagnostic(path, std::format("{}: not a file of the pack with a list of other paths; skipped", file));
            continue;
        }
        const std::size_t index = source->second;
        const std::string twin_file = twin(file);
        const auto        twin_source = twin_file.empty() ? pack.files.end() : pack.files.find(vfs::FoldKey(twin_file));
        for (const nlohmann::json &other : others) {
            if (!other.is_string() || !vfs::SafeRelative(other.get_ref<const std::string &>())) {
                Diagnostic(path, std::format("{}: a copy that isn't a safe relative path; skipped", file));
                continue;
            }
            const std::string &spelled = other.get_ref<const std::string &>();
            std::string        folded = vfs::FoldKey(spelled);
            if (pack.copies.contains(folded)) {
                Diagnostic(path, std::format("{}: another file's copy already; skipped", spelled));
                continue;
            }
            if (pack.files.try_emplace(folded, index).second) {
                pack.copies.emplace(std::move(folded), spelled);
                // Not where the pack's own file stands: its picture, in neither form, is the copy's.
                if (twin_source != pack.files.end()) {
                    twins.emplace_back(twin(spelled), twin_source->second);
                }
            }
        }
    }
    for (auto &[spelled, index] : twins) {
        std::string folded = vfs::FoldKey(spelled);
        if (!pack.copies.contains(folded) && pack.files.try_emplace(folded, index).second) {
            pack.copies.emplace(std::move(folded), std::move(spelled));
        }
    }
}

} // namespace

std::filesystem::path ShippedDirectory() {
    return PathsExecutable().parent_path() / "assets" / "datapacks";
}

void Load(const std::filesystem::path &data_root, const std::filesystem::path &shipped) {
    Clear();
    std::error_code error;
    const auto      data = std::filesystem::weakly_canonical(data_root, error);
    if (error) {
        Diagnostic(data_root, "cannot establish the data location; packs disabled");
        return;
    }
    const auto directory = data.parent_path() / "datapacks";
    auto       config = directory / "datapacks.json";
    const bool players = std::filesystem::exists(config, error);
    if (!players) {
        // No choice of the player's yet: the packs the game turns on by itself, listed beside them.
        if (shipped.empty() || !std::filesystem::exists(shipped / "datapacks.json", error)) {
            return;
        }
        config = shipped / "datapacks.json";
    }
    std::vector<Listed> listed;
    try {
        listed = ReadConfig(directory, shipped, config, players);
    } catch (const std::exception &exception) {
        Diagnostic(config, std::string(exception.what()) + "; packs disabled");
        return;
    }
    // The packs checked together as the launcher checks them before starting: one whose dependencies fail (one needed and
    // missing or too old, one it can't run with) isn't loaded; anything else wrong is said and the pack loads as ordered.
    std::vector<noktus::packs::Manifest> manifests;
    for (const Listed &pack : listed) {
        // Through its mount, as a pack kept as a ZIP holds it inside.
        std::vector<std::uint8_t> bytes;
        const std::optional<std::size_t> manifest = pack.mount->Find("modpack.json");
        const bool                       read = manifest && vfs::Read(vfs::Ref(pack.mount, *manifest), bytes);
        manifests.push_back(noktus::packs::ReadManifest(read ? nlohmann::json::parse(bytes.begin(), bytes.end(), nullptr, false) : nlohmann::json(),
                                                        pack.folder));
    }
    const noktus::packs::Check check = noktus::packs::CheckPacks(manifests, app::ReleaseVersion());
    for (const noktus::packs::Finding &finding : check.findings) {
        const auto found = std::ranges::find(listed, finding.folder, &Listed::folder);
        Diagnostic(found != listed.end() ? found->path : PathsFromUtf8(finding.folder), finding.message,
                   finding.refused ? mod_report::Kind::Refused : mod_report::Kind::Problem);
    }
    // Every pack listed and found, refused or not: what the player had on, which the launcher compares with its own list.
    std::vector<std::string> order;
    for (const Listed &entry : listed) {
        order.push_back(entry.folder);
    }
    mod_report::SetOrder(std::move(order));
    std::erase_if(listed, [&check](const Listed &pack) { return check.refused.contains(pack.folder); });
    std::map<std::string, std::string> ids; // each loaded pack's ID, by its folder
    for (const noktus::packs::Manifest &manifest : manifests) {
        const auto found = std::ranges::find(listed, manifest.folder, &Listed::folder);
        if (found == listed.end()) {
            continue;
        }
        loaded_ids.insert(manifest.id);
        ids[manifest.folder] = manifest.id;
        if (!manifest.compat.empty()) {
            compats[manifest.id] = manifest.compat;
        }
        if (!manifest.settings.empty() && settings.empty()) {
            settings_chosen = ConfigGet().pack_settings;
            settings_at_start = settings_chosen;
        }
        if (!manifest.settings.empty()) {
            std::vector<noktus::packs::Setting> offered = manifest.settings;
            for (noktus::packs::Setting &setting : offered) {
                // A character's setting sets only documents the game reads again as a character is loaded.
                const auto rereadable = [](const noktus::packs::Setting::Target &target) { return CharacterDocument(target.document); };
                if (setting.character && !std::ranges::all_of(setting.sets, rereadable)) {
                    Diagnostic(found->path, std::format("setting {} sets a document the game reads only at start-up, so it can't be a character's "
                                                        "(gameplay/qol/features.json and the item tables' patches can); it's the player's",
                                                        setting.id));
                    setting.character = false;
                }
            }
            settings.push_back({.id = manifest.id, .name = manifest.name, .settings = std::move(offered)});
            settings_roots.push_back(PathsDisplay(found->path));
        }
        for (const auto &[key, value] : manifest.holds.items()) {
            holds.push_back({.pack = manifest.id, .name = manifest.name, .where = PathsDisplay(found->path), .key = key, .value = value});
        }
    }
    // Each file a pack holds that a higher-priority pack holds too, which the game reads from that one alone: a conflict,
    // the later pack winning. Listed by path, the winner's first.
    std::unordered_map<std::string, std::vector<std::filesystem::path>> holders;
    for (Listed &entry : std::views::reverse(listed)) {
        Pack pack{.id = ids[entry.folder], .root = PathsDisplay(entry.path), .mount = std::move(entry.mount), .files = {}};
        for (std::size_t file = 0; file < pack.mount->Count(); file++) {
            pack.files.emplace(vfs::FoldKey(pack.mount->Name(file)), file);
        }
        AddCopies(pack, entry.path);
        // Each path it answers to, its files (two spelled alike but for case both) and its copies: a copy another pack also holds is that
        // pack's conflict as much as a file.
        for (std::size_t file = 0; file < pack.mount->Count(); file++) {
            std::string folded = vfs::FoldKey(pack.mount->Name(file));
            if (!NoConflict(folded)) {
                holders[folded].push_back(entry.path / PathsFromUtf8(std::string(pack.mount->Name(file))));
            }
        }
        for (const auto &[folded, spelled] : pack.copies) {
            if (!NoConflict(folded)) {
                holders[folded].push_back(entry.path / PathsFromUtf8(spelled));
            }
        }
        packs.push_back(std::move(pack));
    }
    std::vector<std::pair<std::string, std::vector<std::filesystem::path>>> shared;
    for (auto &[folded, paths] : holders) {
        if (paths.size() > 1) {
            shared.emplace_back(folded, std::move(paths));
        }
    }
    std::ranges::sort(shared);
    for (const auto &[folded, paths] : shared) {
        for (std::size_t loser = 1; loser < paths.size(); loser++) {
            const std::string message = std::format("{}: used instead of {}", folded, PathsDisplay(paths[loser]));
            std::println(stderr, "datapacks: {}: {}", PathsDisplay(paths.front()), message);
            mod_report::AddConflict(folded, {.source = PathsDisplay(paths[loser]), .value = {}}, {.source = PathsDisplay(paths.front()), .value = {}},
                                    message);
        }
    }
}

namespace {

// The pack a file came from, highest priority first; packs.end() for a file of the data's own.
std::vector<Pack>::const_iterator PackHolding(std::string_view file) {
    // Compared with forward slashes: a pack file as the log names it (vfs::Ref::Display) has them on every system, a path
    // the system displays has backslashes on Windows.
    std::string normal(file);
    std::ranges::replace(normal, '\\', '/');
    return std::ranges::find_if(packs, [&](const Pack &pack) {
        std::string root = pack.root;
        std::ranges::replace(root, '\\', '/');
        return normal.size() > root.size() && normal.starts_with(root) && normal[root.size()] == '/';
    });
}

} // namespace

std::string PackOf(std::string_view file) {
    const auto pack = PackHolding(file);
    return pack != packs.end() ? pack->root : std::string{};
}

std::string PackIdOf(std::string_view file) {
    const auto pack = PackHolding(file);
    return pack != packs.end() ? pack->id : std::string{};
}

std::size_t PriorityOf(std::string_view file) {
    const auto pack = PackHolding(file);
    return pack != packs.end() ? static_cast<std::size_t>(packs.end() - pack) : 0;
}

void Clear() {
    packs.clear();
    loaded_ids.clear();
    compats.clear();
    holds.clear();
    settings.clear();
    settings_roots.clear();
    settings_chosen.clear();
    settings_at_start.clear();
    generation++;
}

const std::vector<Hold> &Holds() {
    return holds;
}

const std::vector<PackSettings> &Settings() {
    return settings;
}

bool CharacterDocument(std::string_view document) {
    static constexpr std::array<std::string_view, 7> kRereadable = {
        "gameplay/qol/features.json",           "gameplay/items/items.patch.json",   "gameplay/items/item_common.patch.json",
        "gameplay/items/attachments.patch.json", "gameplay/items/weapons.patch.json", "gameplay/items/bait.patch.json",
        "gameplay/items/prices.patch.json"};
    return std::ranges::any_of(kRereadable, [folded = vfs::FoldKey(document)](std::string_view each) { return vfs::FoldKey(each) == folded; });
}

std::vector<std::string> CharacterSettingKeys() {
    std::vector<std::string> keys;
    for (const PackSettings &pack : settings) {
        for (const noktus::packs::Setting &setting : pack.settings) {
            if (setting.character) {
                keys.push_back(std::format("packs.{}.{}", pack.id, setting.id));
            }
        }
    }
    return keys;
}

void RefreshChosen() {
    // As the packs were loaded, the player's next-start choices still waiting; only the character settings as they stand now.
    settings_chosen = settings_at_start;
    const auto &now = ConfigGet().pack_settings;
    for (const PackSettings &pack : settings) {
        for (const noktus::packs::Setting &setting : pack.settings) {
            if (!setting.character) {
                continue;
            }
            const auto mine = now.find(pack.id);
            if (mine != now.end() && mine->second.contains(setting.id)) {
                settings_chosen[pack.id][setting.id] = mine->second.at(setting.id);
            } else if (const auto held = settings_chosen.find(pack.id); held != settings_chosen.end()) {
                held->second.erase(setting.id);
            }
        }
    }
}

nlohmann::json SettingNow(std::string_view pack, std::string_view setting) {
    const auto offered = std::ranges::find(settings, pack, &PackSettings::id);
    if (offered == settings.end()) {
        return nullptr;
    }
    const auto found = std::ranges::find(offered->settings, setting, &noktus::packs::Setting::id);
    if (found == offered->settings.end()) {
        return nullptr;
    }
    nlohmann::json choice;
    const Config  &config = ConfigGet();
    if (const auto mine = config.pack_settings.find(std::string(pack)); mine != config.pack_settings.end()) {
        if (const auto chosen = mine->second.find(std::string(setting)); chosen != mine->second.end()) {
            choice = nlohmann::json::parse(chosen->second, nullptr, false);
        }
    }
    return noktus::packs::SettingValue(*found, choice);
}

std::vector<SettingField> SettingsFor(std::string_view file) {
    std::string normal(file);
    std::ranges::replace(normal, '\\', '/');
    std::vector<SettingField> out;
    for (std::size_t pack = 0; pack < settings.size(); pack++) {
        std::string root = settings_roots[pack];
        std::ranges::replace(root, '\\', '/');
        if (normal.size() <= root.size() || !normal.starts_with(root) || normal[root.size()] != '/') {
            continue;
        }
        const std::string relative = vfs::FoldKey(std::string_view(normal).substr(root.size() + 1));
        const auto       &chosen = settings_chosen;
        const auto        mine = chosen.find(settings[pack].id);
        for (const noktus::packs::Setting &setting : settings[pack].settings) {
            nlohmann::json choice;
            if (mine != chosen.end()) {
                if (const auto found = mine->second.find(setting.id); found != mine->second.end()) {
                    choice = nlohmann::json::parse(found->second, nullptr, false);
                }
            }
            for (const noktus::packs::Setting::Target &target : setting.sets) {
                if (vfs::FoldKey(target.document) == relative) {
                    out.push_back({.setting = setting.id, .field = target.field, .value = noktus::packs::SettingValue(setting, choice)});
                }
            }
        }
    }
    return out;
}

bool Loaded(std::string_view id) {
    return loaded_ids.contains(std::string(id));
}

std::string CompatOf(std::string_view id) {
    const auto found = compats.find(std::string(id));
    return found != compats.end() ? found->second : std::string();
}

bool HoldsAny(std::string_view extension) {
    const std::string folded = vfs::FoldKey(extension);
    for (const Pack &pack : packs) {
        for (const auto &[path, entry] : pack.files) {
            if (path.ends_with(folded)) {
                return true;
            }
        }
    }
    return false;
}

std::uint64_t Generation() {
    return generation.load();
}

std::vector<vfs::Ref> Find(std::string_view relative) {
    std::vector<vfs::Ref> found;
    if (!vfs::SafeRelative(relative)) {
        return found;
    }
    const std::string key = vfs::FoldKey(relative);
    for (const Pack &pack : packs) {
        if (const auto file = pack.files.find(key); file != pack.files.end()) {
            found.emplace_back(pack.mount, file->second);
        }
    }
    return found;
}

vfs::Ref FindFirst(std::span<const std::string> alternatives) {
    for (const Pack &pack : packs) {
        for (const std::string &relative : alternatives) {
            if (!vfs::SafeRelative(relative)) {
                continue;
            }
            if (const auto file = pack.files.find(vfs::FoldKey(relative)); file != pack.files.end()) {
                return {pack.mount, file->second};
            }
        }
    }
    return {};
}

std::vector<PackFile> FindInEach(std::string_view relative) {
    std::vector<PackFile> found;
    if (!vfs::SafeRelative(relative)) {
        return found;
    }
    const std::string key = vfs::FoldKey(relative);
    for (const Pack &pack : std::views::reverse(packs)) {
        // A copy (copies.json) is another of the pack's files found at this path, not a file of its own here.
        if (const auto file = pack.files.find(key); file != pack.files.end() && !pack.copies.contains(key)) {
            found.push_back({.pack = pack.id, .file = vfs::Ref(pack.mount, file->second)});
        }
    }
    return found;
}

std::vector<std::string> Members(std::string_view directory) {
    std::map<std::string, std::string> names;
    if (!vfs::SafeRelative(directory)) {
        return {};
    }
    const std::string prefix = vfs::FoldKey(directory) + "/";
    // The lowest pack's spelling of a name, as each pack listed its own folder.
    for (const Pack &pack : std::views::reverse(packs)) {
        for (const auto &[key, entry] : pack.files) {
            if (key.starts_with(prefix) && key.find('/', prefix.size()) == std::string::npos) {
                // A copy as copies.json spells it; a file as the pack's folder does.
                const auto        copy = pack.copies.find(key);
                const std::string name = copy != pack.copies.end() ? copy->second : std::string(pack.mount->Name(entry));
                names.try_emplace(key.substr(prefix.size()), name.substr(name.size() - (key.size() - prefix.size())));
            }
        }
    }
    auto values = std::views::values(names);
    return {values.begin(), values.end()};
}

} // namespace dc::platform::datapacks
