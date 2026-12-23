#include "packs.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <format>
#include <fstream>
#include <map>
#include <string_view>
#include <system_error>

#include "noktus/pack_list.hpp"
#include "unzip.hpp"
#include "update.hpp"

namespace noktus::launcher {

namespace fs = std::filesystem;

namespace {

constexpr int kSchemaVersion = 1; // datapacks.json's, as the game reads it

nlohmann::json ReadJson(const fs::path &path) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream) {
        return nlohmann::json();
    }
    return nlohmann::json::parse(stream, nullptr, false);
}

// A ZIP pack's modpack.json, at its root or in the one folder holding everything (as the game's platform/pack_zip.cpp finds it);
// null if it holds none, discarded if it isn't a ZIP or the manifest can't be read.
// Whether a stored name is one the game's archive reader takes (platform/data_archive.cpp): '/' between parts, none empty or "." or "..",
// no '\\', ':' or control characters. The game refuses the whole archive for one that isn't.
bool GameReadsName(std::string_view stored) {
    if (stored.empty() || stored.starts_with('/')) {
        return false;
    }
    for (const char c : stored) {
        if (c == '\\' || c == ':' || static_cast<unsigned char>(c) < 0x20 || c == 0x7F) {
            return false;
        }
    }
    std::string_view rest = stored.ends_with('/') ? stored.substr(0, stored.size() - 1) : stored;
    while (!rest.empty()) {
        const std::size_t      slash = rest.find('/');
        const std::string_view part = rest.substr(0, slash);
        if (part.empty() || part == "." || part == "..") {
            return false;
        }
        rest = slash == std::string_view::npos ? std::string_view() : rest.substr(slash + 1);
    }
    return true;
}

std::string Folded(std::string_view text) {
    std::string out(text);
    std::ranges::transform(out, out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

// A ZIP pack as the game reads it (platform/pack_zip.cpp): what's wrong with it for the game, else its modpack.json (null where it holds
// none). Its root is the archive's, or the one folder holding everything when its manifest isn't at the archive's root; macOS's __MACOSX/
// isn't part of it.
struct ZipPack {
    nlohmann::json manifest;
    std::string    problem;
};

ZipPack ReadZipPack(const fs::path &archive) {
    std::ifstream zip(archive, std::ios::binary);
    try {
        const std::vector<ZipEntry> entries = ReadZipIndex(zip);
        std::string                 candidate;
        bool                        one_folder = true;
        const ZipEntry             *root_manifest = nullptr;
        for (const ZipEntry &entry : entries) {
            if (!GameReadsName(entry.stored)) {
                return {.problem = std::format("{} names a file {}, which the game can't read (use / between folders, and no \\ or :)",
                                               ToUtf8(archive.filename()), entry.stored)};
            }
            if (entry.method != 0 && entry.method != 8) {
                return {.problem = std::format("{} packs {} in a way the game can't read: make the ZIP with Store or Deflate", ToUtf8(archive.filename()),
                                               entry.stored)};
            }
            if (Folded(entry.stored).starts_with("__macosx/")) {
                continue;
            }
            if (Folded(entry.stored) == "modpack.json") {
                root_manifest = &entry;
            }
            const std::size_t slash = entry.stored.find('/');
            if (slash == std::string::npos) {
                one_folder = false;
            } else if (candidate.empty()) {
                candidate = entry.stored.substr(0, slash + 1);
            } else if (!entry.stored.starts_with(candidate)) {
                one_folder = false;
            }
        }
        const ZipEntry *manifest = root_manifest;
        if (manifest == nullptr && one_folder) {
            for (const ZipEntry &entry : entries) {
                if (Folded(entry.stored) == Folded(candidate + "modpack.json")) {
                    manifest = &entry;
                }
            }
        }
        if (manifest == nullptr) {
            return {.manifest = nlohmann::json()};
        }
        const convert::Bytes bytes = ReadZipEntry(zip, *manifest);
        return {.manifest = nlohmann::json::parse(bytes.begin(), bytes.end(), nullptr, false)};
    } catch (const std::exception &) {
        return {.problem = ToUtf8(archive.filename()) + " isn't a ZIP the game reads."};
    }
}

nlohmann::json ZipManifest(const fs::path &archive) {
    const ZipPack pack = ReadZipPack(archive);
    return pack.problem.empty() ? pack.manifest : nlohmann::json(nlohmann::json::value_t::discarded);
}

void Describe(Pack &pack, const fs::path &folder) {
    pack.manifest = noktus::packs::ReadManifest(pack.zip ? ZipManifest(folder) : ReadJson(folder / "modpack.json"), pack.folder);
    pack.name = pack.manifest.name;
    pack.version = pack.manifest.version;
    pack.author = pack.manifest.author;
    pack.description = pack.manifest.description;
}

// Each pack folder under one place, by folder name.
void Gather(const fs::path &place, bool shipped, std::map<std::string, Pack> &found) {
    std::error_code error;
    for (fs::directory_iterator it(place, error), end; !error && it != end; it.increment(error)) {
        // A pack is a folder, or in the player's folder a .zip the game reads in place; a folder of the same name wins, as in the game.
        const bool zip = !shipped && !it->is_directory(error) && it->path().extension() == ".zip";
        if (!it->is_directory(error) && !zip) {
            continue;
        }
        const std::string folder = ToUtf8(zip ? it->path().stem() : it->path().filename());
        Pack             &pack = found[folder];
        if (zip && pack.player && !pack.zip) {
            continue;
        }
        pack.folder = folder;
        if (!shipped) {
            pack.zip = zip;
        }
        // The player's copy is the one the game loads, so it's the one described.
        if (shipped) {
            pack.shipped = true;
            if (!pack.player) {
                Describe(pack, it->path());
            }
        } else {
            pack.player = true;
            Describe(pack, it->path());
        }
    }
}

// One folder's name, as the game takes a pack's: nothing that leaves the datapacks folder or names a drive.
bool SafePackName(std::string_view name) {
    return !name.empty() && name != "." && name != ".." && name.find_first_of("/\\:") == std::string_view::npos;
}

fs::path Config(const Places &places) {
    return places.packs / "datapacks.json";
}

// A player's list with the game's renamed packs named as they are now, but for an old name the player has a folder of their own by.
nlohmann::json Renamed(const Places &places, nlohmann::json list) {
    return noktus::packs::WithRenames(std::move(list), ReadJson(places.shipped_packs / "datapacks.json"), [&](const std::string &folder) {
        std::error_code error;
        return SafePackName(folder) &&
               (fs::is_directory(places.packs / FromUtf8(folder), error) || fs::is_regular_file(places.packs / FromUtf8(folder + ".zip"), error));
    });
}

} // namespace

PackList ReadPacks(const Places &places) {
    PackList list;
    // The game's report from its last start, if it has one: a file of its own, read as it is, anything else in it ignored.
    const auto text = [](const nlohmann::json &object, const char *key) {
        const auto found = object.find(key);
        return found != object.end() && found->is_string() ? found->get<std::string>() : std::string();
    };
    if (const nlohmann::json report = ReadJson(places.save / "mod_report.json");
        report.is_object() && text(report, "kind") == "mod_report" && report.contains("schema_version") && report["schema_version"] == 1) {
        list.report.found = true;
        if (const auto order = report.find("order"); order != report.end() && order->is_array()) {
            for (const nlohmann::json &folder : *order) {
                if (folder.is_string()) {
                    list.report.order.push_back(folder.get<std::string>());
                }
            }
        }
        if (const auto entries = report.find("entries"); entries != report.end() && entries->is_array()) {
            for (const nlohmann::json &entry : *entries) {
                if (entry.is_object()) {
                    list.report.entries.push_back({.kind = text(entry, "kind"), .source = text(entry, "source"), .message = text(entry, "message")});
                }
            }
        }
    }
    std::map<std::string, Pack> found;
    Gather(places.packs, false, found);
    Gather(places.shipped_packs, true, found);
    // A game folder unpacked over an older copy keeps the older copy's packs since renamed, which the game never loads: not listed,
    // but for the player's own folder by that name, which stays theirs and isn't a copy of one the game has.
    const nlohmann::json shipped_list = ReadJson(places.shipped_packs / "datapacks.json");
    std::erase_if(found, [&](auto &entry) {
        Pack &pack = entry.second;
        if (!pack.shipped || !noktus::packs::RenamedAway(shipped_list, entry.first)) {
            return false;
        }
        pack.shipped = false;
        return !pack.player;
    });

    std::vector<std::string> order;
    std::error_code          error;
    // No list of the player's: the game turns on the packs its own list names (assets/datapacks/datapacks.json), and so does this.
    fs::path config = Config(places);
    if (!fs::exists(config, error) && fs::exists(places.shipped_packs / "datapacks.json", error)) {
        config = places.shipped_packs / "datapacks.json";
        list.defaults = true;
    }
    if (fs::exists(config, error)) {
        const nlohmann::json root = list.defaults ? ReadJson(config) : Renamed(places, ReadJson(config));
        const auto           version = root.is_object() ? root.find("schema_version") : root.end();
        if (!root.is_object() || version == root.end() || !version->is_number_integer() || *version != kSchemaVersion || !root.contains("load_order") ||
            !root["load_order"].is_array()) {
            list.problem = "datapacks.json isn't one the game reads (schema_version 1 and a load_order list), so the game loads no packs. "
                           "Saving here writes a new one.";
        } else {
            // The game turns every pack off if any name isn't one folder's: so does this, saying why.
            for (const auto &entry : root["load_order"]) {
                if (!entry.is_string() || !SafePackName(entry.get<std::string>())) {
                    list.problem = "datapacks.json names a pack by something other than a folder's name, so the game loads no packs. Saving here "
                                   "writes a new one.";
                    order.clear();
                    break;
                }
                if (std::ranges::find(order, entry.get<std::string>()) == order.end()) {
                    order.push_back(entry.get<std::string>());
                }
            }
            // The game's defaults the player's list hasn't been offered are on before its own, as the game turns them on.
            if (list.problem.empty() && !list.defaults) {
                std::vector<std::string> added;
                for (std::string &pack : noktus::packs::NewDefaults(root, ReadJson(places.shipped_packs / "datapacks.json"))) {
                    if (SafePackName(pack) && std::ranges::find(order, pack) == order.end()) {
                        added.push_back(std::move(pack));
                    }
                }
                order.insert(order.begin(), added.begin(), added.end());
            }
        }
    }
    for (const std::string &folder : order) {
        const auto it = found.find(folder);
        Pack       pack;
        if (it != found.end()) {
            pack = it->second;
            found.erase(it);
        } else {
            pack.folder = pack.name = folder;
            pack.missing = true;
        }
        pack.on = true;
        list.packs.push_back(std::move(pack));
    }
    std::vector<Pack> rest;
    for (auto &[folder, pack] : found) {
        rest.push_back(std::move(pack));
    }
    std::ranges::sort(rest, [](const Pack &a, const Pack &b) { return a.name < b.name; });
    list.packs.insert(list.packs.end(), rest.begin(), rest.end());
    return list;
}

noktus::packs::Check CheckPacks(const std::vector<Pack> &packs) {
    std::vector<noktus::packs::Manifest> on;
    for (const Pack &pack : packs) {
        if (pack.on && !pack.missing) {
            on.push_back(pack.manifest);
        }
    }
    return noktus::packs::CheckPacks(on, LauncherVersion());
}

bool WritePacks(const Places &places, const std::vector<Pack> &packs, std::string &error) {
    nlohmann::json root = nlohmann::json::object();
    {
        std::error_code exists_error;
        if (fs::exists(Config(places), exists_error)) {
            nlohmann::json old = ReadJson(Config(places));
            if (old.is_object()) {
                root = Renamed(places, std::move(old));
            }
        }
    }
    // The game's defaults, offered now, so one the player has turned off stays off (noktus/pack_list.hpp).
    root["defaults_seen"] = noktus::packs::DefaultsSeen(root, ReadJson(places.shipped_packs / "datapacks.json"));
    root["schema_version"] = kSchemaVersion;
    nlohmann::json order = nlohmann::json::array();
    for (const Pack &pack : packs) {
        if (pack.on) {
            order.push_back(pack.folder);
        }
    }
    root["load_order"] = std::move(order);

    std::error_code made;
    fs::create_directories(places.packs, made);
    if (made) {
        error = "Can't make the datapacks folder: " + made.message();
        return false;
    }
    // Written beside and then moved over, so the game never reads half of one.
    fs::path written = Config(places);
    written += ".new";
    {
        std::ofstream stream(written, std::ios::binary | std::ios::trunc);
        stream << root.dump(2) << '\n';
        if (!stream) {
            error = "Can't write " + ToUtf8(written);
            return false;
        }
    }
    std::error_code moved;
    fs::rename(written, Config(places), moved);
    if (moved) {
        error = "Can't replace datapacks.json: " + moved.message();
        return false;
    }
    return true;
}

bool AddZipPack(const Places &places, const fs::path &archive, std::string &error, Pack *added) {
    const ZipPack pack = ReadZipPack(archive);
    if (!pack.problem.empty()) {
        error = pack.problem;
        return false;
    }
    const std::string name = ToUtf8(archive.stem());
    if (!SafePackName(name)) {
        error = "A pack's name is its file's, and " + name + " isn't one the game takes: rename the ZIP without / \\ or :.";
        return false;
    }
    std::error_code exists;
    if (fs::exists(places.packs / FromUtf8(name), exists) || fs::exists(places.packs / FromUtf8(name + ".zip"), exists)) {
        error = "The Mods folder already holds a pack called " + name + ": remove it first to add this one.";
        return false;
    }
    // Copied beside its place and moved there whole, so a copy cut short (a full disk) leaves no half a pack.
    std::error_code copied;
    const fs::path  target = places.packs / FromUtf8(name + ".zip");
    const fs::path  partial = places.packs / FromUtf8(name + ".zip.part");
    fs::create_directories(places.packs, copied);
    fs::copy_file(archive, partial, fs::copy_options::overwrite_existing, copied);
    if (!copied) {
        fs::rename(partial, target, copied);
    }
    if (copied) {
        std::error_code ignored;
        fs::remove(partial, ignored);
        error = "It can't be copied into the Mods folder: " + copied.message();
        return false;
    }
    if (added != nullptr) {
        *added = Pack{.folder = name, .player = true, .zip = true};
        Describe(*added, target);
        added->shipped = fs::exists(places.shipped_packs / FromUtf8(name), exists);
    }
    return true;
}

} // namespace noktus::launcher
