#include "data/standard_motions.hpp"

#include <list>
#include <mutex>
#include <optional>
#include <print>
#include <unordered_map>
#include <utility>
#include <vector>

#include "data/data_read.hpp"
#include "data/model_index.hpp"
#include "data/pack_motions.hpp"
#include "standard_motion.hpp"

namespace dc::data::standard_motions {

namespace {

using Records = motion_records::Records;

// The records a motion's words are, read by the converter's own reader (convert/standard_motion.hpp).
std::shared_ptr<Records> ReadOrSay(std::span<const std::uint8_t> glb, std::string *why) {
    std::optional<noktus::convert::MotionWords> words = noktus::convert::ReadMotionGlb(glb, why);
    if (!words) {
        return nullptr;
    }
    auto records = std::make_shared<Records>();
    records->channels = std::move(words->channels);
    records->keys = std::move(words->keys);
    return records;
}

// The last motions read, by file, as many as kKeptBytes of keys hold, the least recently asked for leaving first; a file that can't be read is
// kept as none, so it's said and read once. Forgotten when the data is set up anew.
constexpr std::size_t kKeptBytes = 32u << 20;

struct Kept {
    std::mutex                                         lock;
    std::uint64_t                                      generation = ~0ull;
    std::list<std::string>                             order; // most recently asked for first
    struct Held {
        std::shared_ptr<const Records>   records;
        std::list<std::string>::iterator at;
    };
    std::unordered_map<std::string, Held>              held;
    std::size_t                                        bytes = 0;

    static std::size_t Size(const Records *records) {
        return records == nullptr ? 0
                                  : records->channels.size() * sizeof(records->channels[0]) + records->keys.size() * sizeof(records->keys[0]) +
                                        records->matrices.size() * sizeof(records->matrices[0]);
    }

    // Under the lock: what's kept for `file`, if anything (none for a file that couldn't be read), as now most recently asked for.
    std::optional<std::shared_ptr<const Records>> Take(const std::string &file) {
        if (const std::uint64_t now = DataReadGeneration(); generation != now) {
            generation = now;
            order.clear();
            held.clear();
            bytes = 0;
        }
        const auto found = held.find(file);
        if (found == held.end()) {
            return std::nullopt;
        }
        order.splice(order.begin(), order, found->second.at);
        return found->second.records;
    }

    // Under the lock.
    void Keep(const std::string &file, std::shared_ptr<const Records> records) {
        if (held.contains(file)) {
            return;
        }
        order.push_front(file);
        bytes += Size(records.get());
        held.emplace(file, Held{std::move(records), order.begin()});
        while (bytes > kKeptBytes && order.size() > 1) {
            const auto last = held.find(order.back());
            bytes -= Size(last->second.records.get());
            held.erase(last);
            order.pop_back();
        }
    }
};

Kept &Motions() {
    static Kept kept;
    return kept;
}

// A motion's or weights' records from its file, or a bind pose's matrices from its, or as kept.
std::shared_ptr<const Records> Read(const model_index::Entry &entry) {
    const bool         pose = entry.motion.empty();
    const std::string &path = pose ? entry.pose : entry.motion;
    Kept              &kept = Motions();
    {
        std::lock_guard guard(kept.lock);
        if (auto held = kept.Take(path)) {
            return std::move(*held);
        }
    }
    std::vector<std::uint8_t>      glb;
    std::string                    why = "the data has no such file";
    std::shared_ptr<const Records> records;
    if (DataReadReadFile(path, glb)) {
        if (!pose) {
            records = ReadOrSay(glb, &why);
        } else if (std::optional<std::vector<std::uint32_t>> matrices = noktus::convert::ReadBindPoseGlb(glb, &why)) {
            auto read = std::make_shared<Records>();
            read->bind = true;
            read->matrices = std::move(*matrices);
            records = std::move(read);
        }
    }
    if (!records) {
        std::println(stderr, "standard motions: {} ({}): {}; it isn't played", path, entry.alias, why);
    }
    std::lock_guard guard(kept.lock);
    kept.Keep(path, records);
    return records;
}

} // namespace

std::shared_ptr<const Records> Decode(std::span<const std::uint8_t> glb, std::string *why) {
    return ReadOrSay(glb, why);
}

std::shared_ptr<const Records> Find(const void *bytes) {
    const std::optional<std::string> alias = model_index::AliasOf(bytes);
    if (!alias) {
        return nullptr;
    }
    const std::optional<model_index::Entry> entry = model_index::Find(*alias);
    if (entry && entry->empty) {
        // Nothing in it, as the disc's file has nothing: empty lists, or a bind pose of no matrices.
        auto none = std::make_shared<Records>();
        none->bind = entry->kind == "bind_poses";
        return none;
    }
    if (!entry || (entry->motion.empty() && entry->pose.empty())) {
        return nullptr;
    }
    model_index::ByName(bytes, *entry);
    std::shared_ptr<const Records> records = Read(*entry);
    // As the packs' model files change it (data/pack_motions.hpp), where one does.
    if (records && !records->bind) {
        if (auto changed = pack_motions::Apply(entry->alias, *records)) {
            return changed;
        }
    }
    return records;
}

} // namespace dc::data::standard_motions
