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

constexpr std::size_t kKept = 2;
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

// A recording's file read and decoded, its entry's settings on it; null, and told why, where it can't be.
std::shared_ptr<const Recording> Load(const Entry &entry) {
    std::vector<std::uint8_t> bytes;
    std::string               error = "cannot open the file";
    bool                      read = false;
    if (entry.pack) {
        read = vfs::Read(entry.pack, bytes);
    } else if (std::ifstream file(entry.file, std::ios::binary); file) {
        bytes.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
        read = true;
    }
    const std::string name = entry.pack ? entry.pack.Display() : entry.file.string();
    if (read) {
        if (auto samples = DecodeRecording(bytes, entry.file.extension().string(), error)) {
            const auto frames = [&](double seconds) { return static_cast<std::size_t>(std::max(0.0, seconds * samples->rate)); };
            auto       recording = std::make_shared<Recording>();
            recording->loop_start = frames(entry.loop_start);
            recording->loop_end = frames(entry.loop_end);
            recording->loop = entry.loop;
            recording->gain = entry.gain;
            recording->samples = std::move(samples);
            return recording;
        }
    }
    kz::Logf(kz::LogLevel::Warning, "soundtrack", "{}: {}", name, error);
    return nullptr;
}

std::size_t BytesOf(const Recording &recording) {
    return recording.samples != nullptr ? recording.samples->data.size() * sizeof(float) : 0;
}

// The recordings asked for, loaded one at a time on a worker: the waiting, those ready (the most recently asked kept) and those that failed.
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
        // Asked under Custom for a sequence the player names none for: the pack's, kept under its own key.
        const auto        alias = aliases_.find(asked);
        const std::string sequence = alias != aliases_.end() ? alias->second : asked;
        if (const auto ready = ready_.find(sequence); ready != ready_.end()) {
            ready->second.asked = ++asks_;
            return ready->second.recording;
        }
        if (failed_.contains(sequence) || loading_ == sequence || std::ranges::find(waiting_, sequence) != waiting_.end() ||
            waiting_.size() >= kMostWaiting) {
            return nullptr;
        }
        waiting_.push_back(sequence);
        if (!worker_.joinable()) {
            worker_ = std::thread([this] { Work(); });
        }
        wake_.notify_one();
        return nullptr;
    }

private:
    struct Ready {
        std::shared_ptr<const Recording> recording;
        std::uint64_t                    asked = 0;
    };

    void Work() {
        std::map<std::string, Entry> mapping;
        std::filesystem::path        read_from;
        bool                         read = false;
        std::unique_lock             lock(mutex_);
        while (true) {
            wake_.wait(lock, [&] { return stopping_ || !waiting_.empty(); });
            if (stopping_) {
                return;
            }
            loading_ = waiting_.front();
            waiting_.pop_front();
            const std::string sequence = loading_;
            lock.unlock();
            // Read once, and again should the saves move (a test's own folder).
            if (const std::filesystem::path folder = Folder(); !read || folder != read_from) {
                mapping = ReadMapping(folder);
                read_from = folder;
                if (read) {
                    // What Custom found in the folder before no longer holds.
                    lock.lock();
                    aliases_.clear();
                    std::erase_if(ready_, [](const auto &pair) { return pair.first.starts_with("c|"); });
                    std::erase_if(failed_, [](const std::string &key) { return key.starts_with("c|"); });
                    lock.unlock();
                }
                read = true;
            }
            // The key: "c|" or "p|" (the option Custom or PS2), then the sequence. The player's own recording wins where Custom names one;
            // else a pack's.
            const std::string name = sequence.substr(2);
            std::optional<Entry> entry;
            std::string          key = sequence;
            if (const auto found = mapping.find(name); sequence.starts_with("c|") && found != mapping.end()) {
                entry = found->second;
            } else {
                key = "p|" + name;
                const std::scoped_lock pack_lock(g_pack_lock);
                if (const auto from_pack = g_pack_music.find(name); from_pack != g_pack_music.end()) {
                    entry = from_pack->second;
                }
            }
            // The pack's under both keys, loaded once: one ready, failed or loading already isn't loaded again. What's loading is
            // known by the key it's kept under, so an ask under the other option waits for it.
            lock.lock();
            if (key != sequence) {
                aliases_[sequence] = key;
            }
            if (ready_.contains(key) || failed_.contains(key)) {
                loading_.clear();
                continue;
            }
            loading_ = key;
            std::erase(waiting_, key);
            lock.unlock();
            std::shared_ptr<const Recording> recording = entry ? Load(*entry) : nullptr;
            const std::string                stored = key;
            lock.lock();
            loading_.clear();
            if (recording == nullptr) {
                if (failed_.size() >= kMostFailed) {
                    failed_.clear();
                }
                failed_.insert(stored);
                continue;
            }
            ready_[stored] = {.recording = std::move(recording), .asked = ++asks_};
            Trim();
        }
    }

    // The least recently asked go first, past two or 64 MiB; one playing keeps its samples until it's done.
    void Trim() {
        const auto total = [&] {
            std::size_t bytes = 0;
            for (const auto &[name, ready] : ready_) {
                bytes += BytesOf(*ready.recording);
            }
            return bytes;
        };
        while (ready_.size() > 1 && (ready_.size() > kKept || total() > kMostBytes)) {
            const auto oldest = std::ranges::min_element(ready_, {}, [](const auto &pair) { return pair.second.asked; });
            ready_.erase(oldest);
        }
    }

    std::mutex                   mutex_;
    std::condition_variable      wake_;
    std::thread                  worker_;
    bool                         stopping_ = false;
    std::deque<std::string>      waiting_;
    std::string                  loading_;
    std::map<std::string, Ready>       ready_;
    std::set<std::string>              failed_;
    std::map<std::string, std::string> aliases_; // "c|x" to "p|x" where the player names no recording for x
    std::uint64_t                asks_ = 0;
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
    const std::scoped_lock lock(g_pack_lock);
    g_pack_music = std::move(music);
}

} // namespace dc::sound
