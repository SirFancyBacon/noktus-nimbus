#include "sound/soundtrack.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <condition_variable>
#include <cstdlib>
#include <deque>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <set>
#include <system_error>
#include <thread>
#include <vector>

#include "kazarov/log.hpp"
#include "platform/datapacks.hpp"
#include "platform/native_config.hpp"
#include "platform/paths.hpp"
#include "platform/settings.hpp"
#include "sound/trace.hpp"


namespace dc::sound {

namespace na = noktus::audio;

namespace {

constexpr std::size_t kKept = 8; // files, compressed as they are
constexpr std::size_t kMostBytes = 64 * 1024 * 1024;
constexpr std::size_t kMostWaiting = 16;
constexpr std::size_t kMostFailed = 256;

std::filesystem::path Folder() {
    return PathsSaveRoot().parent_path() / "soundtrack";
}

struct Entry {
    std::filesystem::path file; /**< The player's recording, in soundtrack/; or a pack's as music.json gives it, */
    vfs::Ref              pack;  /**< found in the packs. */
    float                 gain = 1.0f;
    bool                  loop = true;
    double                loop_start = 0.0;
    double                loop_end = 0.0;
};

bool Finite(const nlohmann::json &value, const char *key) {
    return !value.contains(key) || (value[key].is_number() && std::isfinite(value[key].get<double>()));
}

// An entry's playback settings, checked by the caller (Finite, loop a Boolean).
void Settings(const nlohmann::json &value, Entry &entry) {
    entry.gain = value.value("gain", 1.0f);
    entry.loop = value.value("loop", true);
    entry.loop_start = value.value("loop_start", 0.0);
    entry.loop_end = value.value("loop_end", 0.0);
}

bool SettingsValid(const nlohmann::json &value) {
    return Finite(value, "gain") && Finite(value, "loop_start") && Finite(value, "loop_end") && (!value.contains("loop") || value["loop"].is_boolean());
}

// The packs' recordings (music.json), by sequence, read as the game starts; whether there are any.
std::mutex                   g_pack_lock;
std::map<std::string, Entry> g_pack_music;
std::atomic<bool>            g_any_pack_music{false};

// soundtrack.json's entries; anything unreadable told and left out.
std::map<std::string, Entry> ReadMapping(const std::filesystem::path &folder) {
    std::map<std::string, Entry> entries;
    const std::filesystem::path  path = folder / "soundtrack.json";
    std::ifstream                file(path);
    Trace("soundtrack: reading %s (%s)", path.string().c_str(), file ? "found" : "missing");
    if (!file) {
        return entries;
    }
    const nlohmann::json root = nlohmann::json::parse(file, nullptr, false, true);
    if (root.is_discarded() || !root.is_object() || !root.contains("version") || !root["version"].is_number_integer() || root["version"] != 1 ||
        !root.contains("overrides") || !root["overrides"].is_object()) {
        kz::Logf(kz::LogLevel::Warning, "soundtrack", "{} needs version 1 and an overrides object", path.string());
        return entries;
    }
    for (const auto &[name, value] : root["overrides"].items()) {
        if (!value.is_object() || !value.contains("file") || !value["file"].is_string()) {
            kz::Logf(kz::LogLevel::Warning, "soundtrack", "{} needs a \"file\"", name);
            continue;
        }
        if (!SettingsValid(value)) {
            kz::Logf(kz::LogLevel::Warning, "soundtrack", "{} has invalid playback settings", name);
            continue;
        }
        Entry entry{.file = folder / PathsFromUtf8(value["file"].get<std::string>())};
        Settings(value, entry);
        entries[name] = std::move(entry);
    }
    return entries;
}

// A recording's file read whole (compressed as it is: a few megabytes); null, and why in error, where it can't be.
std::shared_ptr<const std::vector<std::uint8_t>> ReadFile(const Entry &entry, std::string &error) {
    auto bytes = std::make_shared<std::vector<std::uint8_t>>();
    bool read = false;
    if (entry.pack) {
        read = vfs::Read(entry.pack, *bytes);
    } else if (std::ifstream file(entry.file, std::ios::binary); file) {
        bytes->assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
        read = true;
    }
    if (!read || bytes->empty()) {
        error = "cannot open the file";
        return nullptr;
    }
    return bytes;
}

std::string NameOf(const Entry &entry) {
    return entry.pack ? entry.pack.Display() : entry.file.string();
}

// The recordings: what soundtrack.json names (read on a worker), and the files' bytes, read ahead on the worker when the game loads a sequence
// (Prefetch) or by the stream itself as it starts, the most recently asked kept. A recording is played as it's decoded (AudioEngine::
// StartStream), so it plays from its first time; a file that can't be read or decoded is said and its sequence plays from then on.
class Loader {
public:
    ~Loader() {
        {
            std::scoped_lock lock(mutex_);
            stopping_ = true;
        }
        wake_.notify_all();
        if (worker_.joinable()) {
            worker_.join();
        }
    }

    std::shared_ptr<const Recording> Get(const std::string &asked) {
        std::scoped_lock lock(mutex_);
        const std::optional<Found> found = Find(asked);
        if (!found) {
            return nullptr;
        }
        auto &made = recordings_[found->key];
        if (made == nullptr) {
            made = Make(found->key, found->entry);
        }
        return made;
    }

    void Prefetch(const std::string &asked) {
        std::scoped_lock lock(mutex_);
        const std::optional<Found> found = Find(asked);
        if (!found || kept_.contains(found->key) || reading_ == found->key || std::ranges::find(waiting_, found->key, &Found::key) != waiting_.end() ||
            waiting_.size() >= kMostWaiting) {
            return;
        }
        waiting_.push_back(*found);
        Wake();
    }

    // The packs' music changed: what was made from it is forgotten. And soundtrack.json read, should it not be yet.
    void ForgetPacks() {
        std::scoped_lock lock(mutex_);
        std::erase_if(recordings_, [](const auto &pair) { return pair.first.starts_with("p|"); });
        std::erase_if(kept_, [](const auto &pair) { return pair.first.starts_with("p|"); });
        std::erase_if(failed_, [](const std::string &key) { return key.starts_with("p|"); });
        Follow();
    }

private:
    struct Found {
        std::string key; // "c|" the player's own, or "p|" a pack's, then the sequence
        Entry       entry;
    };

    struct Kept {
        std::shared_ptr<const std::vector<std::uint8_t>> bytes;
        std::uint64_t                                    asked = 0;
    };

    // With mutex_ held. The player's own recording while asked under Custom ("c|") and soundtrack.json names one; else a pack's; none where
    // the file failed before. Under Custom, nothing until soundtrack.json is read (asked for here, so a moment after the game starts).
    std::optional<Found> Find(const std::string &asked) {
        Follow();
        const std::string name = asked.substr(2);
        std::optional<Found> found;
        if (asked.starts_with("c|")) {
            if (!mapping_read_) {
                ReadMappingSoon();
                return std::nullopt;
            }
            if (const auto own = mapping_.find(name); own != mapping_.end()) {
                found = Found{.key = asked, .entry = own->second};
            }
        }
        if (!found) {
            const std::scoped_lock pack_lock(g_pack_lock);
            if (const auto pack = g_pack_music.find(name); pack != g_pack_music.end()) {
                found = Found{.key = "p|" + name, .entry = pack->second};
            }
        }
        if (!found || failed_.contains(found->key)) {
            return std::nullopt;
        }
        return found;
    }

    // With mutex_ held: a recording of the entry, its file read by the stream that plays it (kept for the next time) unless read ahead.
    std::shared_ptr<const Recording> Make(const std::string &key, const Entry &entry) {
        auto recording = std::make_shared<Recording>();
        recording->name = NameOf(entry);
        recording->loop = entry.loop;
        recording->loop_start = std::max(0.0, entry.loop_start);
        recording->loop_end = std::max(0.0, entry.loop_end);
        recording->gain = entry.gain;
        recording->source.read = [this, key, entry](std::string &error) { return Bytes(key, entry, error); };
        recording->source.failed = [this, key, name = recording->name](const std::string &why) { Failed(key, name, why); };
        return recording;
    }

    // The file's bytes, kept or read now (on a stream's thread or the worker, never a tick's).
    std::shared_ptr<const std::vector<std::uint8_t>> Bytes(const std::string &key, const Entry &entry, std::string &error) {
        {
            std::scoped_lock lock(mutex_);
            if (const auto kept = kept_.find(key); kept != kept_.end()) {
                kept->second.asked = ++asks_;
                return kept->second.bytes;
            }
        }
        std::shared_ptr<const std::vector<std::uint8_t>> bytes = ReadFile(entry, error);
        if (bytes == nullptr) {
            return nullptr; // said once, by who asked: the stream (its source's failed) or the worker
        }
        std::scoped_lock lock(mutex_);
        kept_[key] = {.bytes = bytes, .asked = ++asks_};
        Trim();
        return bytes;
    }

    void Failed(const std::string &key, const std::string &name, const std::string &why) {
        kz::Logf(kz::LogLevel::Warning, "soundtrack", "{}: {}", name, why);
        std::scoped_lock lock(mutex_);
        if (failed_.size() >= kMostFailed) {
            failed_.clear();
        }
        failed_.insert(key);
        recordings_.erase(key);
        kept_.erase(key);
    }

    // With mutex_ held: where soundtrack/ is now. Should the saves move (a test's own folder), what Custom found before no longer holds.
    void Follow() {
        const std::filesystem::path folder = Folder();
        if (folder == read_from_) {
            return;
        }
        read_from_ = folder;
        mapping_read_ = false;
        std::erase_if(recordings_, [](const auto &pair) { return pair.first.starts_with("c|"); });
        std::erase_if(kept_, [](const auto &pair) { return pair.first.starts_with("c|"); });
        std::erase_if(failed_, [](const std::string &key) { return key.starts_with("c|"); });
        ReadMappingSoon();
    }

    // With mutex_ held: soundtrack.json read on the worker before anything else it does.
    void ReadMappingSoon() {
        mapping_wanted_ = true;
        Wake();
    }

    // With mutex_ held.
    void Wake() {
        if (!worker_.joinable()) {
            worker_ = std::thread([this] { Work(); });
        }
        wake_.notify_one();
    }

    void Work() {
        std::unique_lock lock(mutex_);
        while (true) {
            wake_.wait(lock, [&] { return stopping_ || mapping_wanted_ || !waiting_.empty(); });
            if (stopping_) {
                return;
            }
            if (mapping_wanted_) {
                mapping_wanted_ = false;
                const std::filesystem::path folder = read_from_;
                lock.unlock();
                std::map<std::string, Entry> mapping = ReadMapping(folder);
                lock.lock();
                if (folder == read_from_) {
                    mapping_ = std::move(mapping);
                    mapping_read_ = true;
                }
                continue;
            }
            const Found found = waiting_.front();
            waiting_.pop_front();
            reading_ = found.key;
            lock.unlock();
            std::string error;
            if (Bytes(found.key, found.entry, error) == nullptr) {
                Failed(found.key, NameOf(found.entry), error);
            }
            lock.lock();
            reading_.clear();
        }
    }

    // The least recently asked go first, past kKept files or kMostBytes; a stream playing one keeps its own.
    void Trim() {
        const auto total = [&] {
            std::size_t bytes = 0;
            for (const auto &[name, kept] : kept_) {
                bytes += kept.bytes->size();
            }
            return bytes;
        };
        while (kept_.size() > 1 && (kept_.size() > kKept || total() > kMostBytes)) {
            kept_.erase(std::ranges::min_element(kept_, {}, [](const auto &pair) { return pair.second.asked; }));
        }
    }

    std::mutex                                             mutex_;
    std::condition_variable                                wake_;
    std::thread                                            worker_;
    bool                                                   stopping_ = false;
    std::filesystem::path                                  read_from_;
    std::map<std::string, Entry>                           mapping_; // soundtrack.json's, read from read_from_
    bool                                                   mapping_read_ = false;
    bool                                                   mapping_wanted_ = false;
    std::deque<Found>                                      waiting_;
    std::string                                            reading_; // the key the worker reads now
    std::map<std::string, std::shared_ptr<const Recording>> recordings_;
    std::map<std::string, Kept>                            kept_;
    std::set<std::string>                                  failed_;
    std::uint64_t                                          asks_ = 0;
};

Loader &Recordings() {
    static Loader loader;
    return loader;
}

} // namespace

std::shared_ptr<na::Samples> DecodeRecording(std::span<const std::uint8_t> bytes, std::string_view extension_name, std::string &error) {
    std::string extension(extension_name);
    std::ranges::transform(extension, extension.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (extension != ".wav" && extension != ".flac" && extension != ".ogg") {
        error = "unsupported type (use .wav, .flac or .ogg)";
        return nullptr;
    }
    std::string                  why;
    std::shared_ptr<na::Samples> samples = na::DecodeRecording(bytes, &why);
    if (samples == nullptr) {
        error = "cannot decode the file (" + why + ")";
        return nullptr;
    }
    // Played all around as music is: one channel on both sides.
    if (samples->channels == 1) {
        std::vector<float> both(samples->data.size() * 2);
        for (std::size_t i = 0; i < samples->data.size(); i++) {
            both[i * 2] = both[i * 2 + 1] = samples->data[i];
        }
        samples->data = std::move(both);
        samples->channels = 2;
    }
    return samples;
}

bool SoundtrackEnsure() {
    const std::filesystem::path folder = Folder();
    const std::filesystem::path path = folder / "soundtrack.json";
    std::error_code             error;
    std::filesystem::create_directories(folder, error);
    if (error) {
        kz::Logf(kz::LogLevel::Error, "soundtrack", "cannot create {}: {}", folder.string(), error.message());
        return false;
    }
    if (std::filesystem::exists(path, error)) {
        return true;
    }
    if (error) {
        kz::Logf(kz::LogLevel::Error, "soundtrack", "cannot check {}: {}", path.string(), error.message());
        return false;
    }
    std::ofstream file(path);
    file << "{\n  \"version\": 1,\n  \"overrides\": {}\n}\n";
    file.close();
    if (!file) {
        kz::Logf(kz::LogLevel::Error, "soundtrack", "cannot write {}", path.string());
        return false;
    }
    return true;
}

std::shared_ptr<const Recording> RecordingFor(std::string_view sequence) {
    const bool custom = SettingsGet().soundtrack;
    if (!custom && !g_any_pack_music.load(std::memory_order_relaxed)) {
        return nullptr;
    }
    return Recordings().Get((custom ? "c|" : "p|") + std::string(sequence));
}

void PrefetchRecording(std::string_view sequence) {
    const bool custom = SettingsGet().soundtrack;
    if (!custom && !g_any_pack_music.load(std::memory_order_relaxed)) {
        return;
    }
    Recordings().Prefetch((custom ? "c|" : "p|") + std::string(sequence));
}

void LoadPackMusic() {
    namespace native_config = platform::native_config;
    static constexpr native_config::Kind kKind{.name = "music"};
    std::map<std::string, Entry> music;
    native_config::Changes       changes;
    native_config::ReadEach("audio/music.json", kKind, [&](const nlohmann::json &document) {
        std::map<std::string, Entry> read = music;
        const nlohmann::json &overrides = native_config::At(document, "overrides");
        if (!overrides.is_object()) {
            throw std::runtime_error("overrides must be an object, sequence names to recordings");
        }
        for (const auto &[name, value] : overrides.items()) {
            if (!value.is_object() || !value.contains("file")) {
                throw std::runtime_error(name + " must be an object with a file");
            }
            const nlohmann::json &file = value["file"];
            if (!file.is_string() || file.get<std::string>().empty()) {
                throw std::runtime_error(name + ": file must be a path in the packs");
            }
            std::string extension = std::filesystem::path(file.get<std::string>()).extension().string();
            std::ranges::transform(extension, extension.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if (extension != ".wav" && extension != ".flac" && extension != ".ogg") {
                throw std::runtime_error(name + ": file must be .wav, .flac or .ogg");
            }
            if (!SettingsValid(value)) {
                throw std::runtime_error(name + ": gain, loop_start and loop_end must be numbers, loop true or false");
            }
            const std::string path = file.get<std::string>();
            const vfs::Ref    found = platform::datapacks::FindFirst(std::span<const std::string>(&path, 1));
            if (!found) {
                throw std::runtime_error(name + ": no pack holds " + path);
            }
            Entry entry{.file = PathsFromUtf8(path), .pack = found}; // its file as music.json gave it, whose type the decoder goes by
            Settings(value, entry);
            native_config::NoteUnknown(value, {"file", "gain", "loop", "loop_start", "loop_end"}, "overrides." + name + ".");
            changes.Set(name, value);
            read[name] = std::move(entry);
        }
        native_config::NoteUnknown(document, {"schema_version", "kind", "overrides"});
        music = std::move(read);
        changes.Commit();
    });
    g_any_pack_music = !music.empty();
    {
        const std::scoped_lock lock(g_pack_lock);
        g_pack_music = std::move(music);
    }
    Recordings().ForgetPacks(); // and reads soundtrack.json, so Custom's own are known before the first song
}

} // namespace dc::sound
