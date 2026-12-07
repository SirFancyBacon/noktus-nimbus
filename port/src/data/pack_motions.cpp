#include "data/pack_motions.hpp"

#include <chrono>
#include <cstdlib>
#include <exception>
#include <cstring>
#include <algorithm>
#include <map>
#include <mutex>
#include <optional>
#include <print>
#include <set>
#include <stop_token>
#include <string>
#include <thread>
#include <vector>

#include <nlohmann/json.hpp>

#include "data/data_read.hpp"
#include "data/model_index.hpp"
#include "data/pack_models.hpp"
#include "dcdata.hpp"
#include "pack_motion.hpp"
#include "platform/datapacks.hpp"

namespace dc::data::pack_motions {

namespace {

using Json = nlohmann::json;
using Records = motion_records::Records;

// A model a pack's file changes the clips of, and that file.
struct Use {
    std::shared_ptr<const noktus::convert::PackClipSet> set;
    vfs::Ref                                            file;
    std::string                                         key; // the model's bytes' key: its edits are for that model and its copies
};

// The model whose motions this thread is building (ForModel), by its source; none outside a scope.
thread_local std::string loading;

struct State {
    std::uint64_t                                                data = ~0ull; // the generations read at
    std::uint64_t                                                packs = ~0ull;
    bool                                                         indexed = false;
    std::map<std::string, std::vector<Use>>                      uses;  // by motion, folded
    std::map<std::string, std::shared_ptr<const Records>>        made;  // each motion worked out, by its source folded; null for unchanged
    std::set<std::string>                                        said;
};

std::mutex lock;
State      state;

// The most a pack's model file, or a buffer of it, may hold to be read for its clips (vfs::Read's own most).
constexpr std::uint64_t kMostFileBytes = noktus::convert::kMostPackBytes;

// Each pack file read, by its name, null if it can't be: kept apart from the state, so a file is read without holding the state's lock
// (a load working out its motion doesn't wait on the preparing thread reading a file). Let go when the preparing thread is done.
struct Files {
    std::mutex                                                                  lock;
    bool                                                                        open = false; // kept only while the thread works
    std::uint64_t                                                               data = ~0ull;
    std::uint64_t                                                               packs = ~0ull;
    std::map<std::string, std::shared_ptr<const noktus::convert::GltfDocument>> read;
};
Files files;

std::string OnDisk(std::string_view path) {
    return dcdata::PublishedPath(path, [](std::string_view prefix) { return DataFileExists(prefix); });
}

std::optional<Json> ReadJson(const std::string &path) {
    std::vector<std::uint8_t> bytes;
    if (!DataReadReadFile(path, bytes)) {
        return std::nullopt;
    }
    Json json = Json::parse(bytes.begin(), bytes.end(), nullptr, false);
    return json.is_discarded() ? std::nullopt : std::optional(std::move(json));
}

void Say(const std::string &line) {
    if (state.said.insert(line).second) {
        std::println(stderr, "{}", line);
    }
}

// Every model a pack holds a file for, by the motions its clips are of: each bundle's clips read once. The lock held.
void Index() {
    state.indexed = true;
    try {
    std::map<std::string, std::map<std::size_t, pack_models::Packed>> packed; // by bundle: its scenes a pack holds a file for
    for (pack_models::Packed &model : pack_models::PackedModels()) {
        packed[model.bundle].emplace(model.scene, std::move(model));
    }
    for (const auto &[bundle, scenes] : packed) {
        const std::string             stem = bundle.substr(0, bundle.size() - std::string_view(".gltf").size());
        const std::optional<Json>     gltf = ReadJson(OnDisk(bundle));
        const std::optional<Json>     sidecar = ReadJson(OnDisk(stem + ".game.json"));
        const std::optional<Json>     clips = ReadJson(OnDisk(stem + ".clips.json"));
        if (!gltf || !sidecar || !clips) {
            continue; // a bundle without clips: its motions make none, so a pack's file has none of them
        }
        for (noktus::convert::PackClipSet &set : noktus::convert::BundleClips(bundle, *gltf, *sidecar, *clips)) {
            const auto file = scenes.find(set.scene);
            if (file == scenes.end()) {
                continue;
            }
            const auto shared = std::make_shared<const noktus::convert::PackClipSet>(std::move(set));
            for (const auto &[motion, list] : shared->clips) {
                state.uses[dcdata::FoldPath(motion)].push_back({shared, file->second.file, file->second.key});
            }
        }
    }
    } catch (const std::exception &error) {
        // A document of the data that can't be read as it should: the packs' files change no motion.
        state.uses.clear();
        Say(std::format("datapacks: the models' clips can't be read, so the packs' model files change no motion: {}", error.what()));
    }
}

// A pack's model file, a .glb or a .gltf with its buffers from its own pack (convert/pack_motion.hpp, ReadPackGltf). Not under the state's
// lock: under the files' own, and outside it while reading.
std::shared_ptr<const noktus::convert::GltfDocument> File(const vfs::Ref &ref, std::uint64_t data, std::uint64_t packs) {
    const std::string name = ref.Name();
    {
        const std::scoped_lock guard(files.lock);
        if (files.data != data || files.packs != packs) {
            files.read.clear();
            files.data = data;
            files.packs = packs;
        }
        if (const auto known = files.read.find(name); known != files.read.end()) {
            return known->second;
        }
    }
    std::vector<std::uint8_t>                            bytes;
    std::string                                          why = "it can't be read, or is larger than a model's file may be";
    std::shared_ptr<const noktus::convert::GltfDocument> document;
    if (vfs::Read(ref, bytes, kMostFileBytes)) {
        // A .gltf's buffers from its own pack, never another's at the same path.
        const noktus::convert::PackNeighbour neighbour = [&ref](const std::string &path) -> std::optional<std::vector<std::uint8_t>> {
            for (const vfs::Ref &file : platform::datapacks::Find(path)) {
                std::vector<std::uint8_t> held;
                if (file.mount() == ref.mount() && vfs::Read(file, held, kMostFileBytes)) {
                    return held;
                }
            }
            return std::nullopt;
        };
        if (std::optional<noktus::convert::GltfDocument> read = noktus::convert::ReadPackGltf(bytes, name, neighbour, why)) {
            document = std::make_shared<const noktus::convert::GltfDocument>(std::move(*read));
        }
    }
    if (!document) {
        const std::scoped_lock said(lock);
        Say(std::format("datapacks: {}: its clips can't be read, so the game's motions stay: {}", ref.Display(), why));
    }
    const std::scoped_lock guard(files.lock);
    if (files.open && files.data == data && files.packs == packs) {
        return files.read.try_emplace(name, document).first->second;
    }
    return document;
}

// The generations the state is of, made fresh where the data or the packs changed. The lock held.
void Fresh() {
    if (const std::uint64_t data = DataReadGeneration(), packs = platform::datapacks::Generation(); state.data != data || state.packs != packs) {
        state = State{};
        state.data = data;
        state.packs = packs;
    }
    if (!state.indexed) {
        Index();
    }
}

// The motion `folded` worked out from its records `game`: what it's to be (null for unchanged), its uses taken under the lock and its files
// read and clips worked out outside it, so the game's load and the preparing thread don't wait on each other's work.
std::shared_ptr<const Records> Work(const std::string &folded, std::string_view alias, const std::string &key, const Records &game,
                                    std::unique_lock<std::mutex> &held) {
    struct Job {
        std::shared_ptr<const noktus::convert::PackClipSet>  set;
        std::shared_ptr<const noktus::convert::GltfDocument> file;
        std::string                                          display;
    };
    std::vector<Job>    jobs;
    const std::uint64_t data = state.data, packs = state.packs;
    std::vector<Use> uses;
    for (const Use &use : state.uses.at(folded)) {
        if (use.key == key) {
            uses.push_back(use);
        }
    }
    held.unlock();
    for (const Use &use : uses) {
        if (auto file = File(use.file, data, packs)) {
            jobs.push_back({use.set, std::move(file), use.file.Display()});
        }
    }
    noktus::convert::MotionWords words{game.channels, game.keys};
    bool                         changed = false;
    std::vector<std::string>     lines;
    for (const Job &job : jobs) {
        auto clips = job.set->clips.find(std::string(alias));
        if (clips == job.set->clips.end()) {
            clips = std::ranges::find_if(job.set->clips, [&](const auto &entry) { return dcdata::FoldPath(entry.first) == folded; });
        }
        if (clips == job.set->clips.end()) {
            continue;
        }
        noktus::convert::PackMotionEdit edit;
        try {
            edit = noktus::convert::ApplyPackClips(clips->first, words, job.set->model, clips->second, *job.file);
        } catch (const std::exception &error) {
            lines.push_back(std::format("datapacks: {}: {}: its clips can't be worked out, so the motion stays: {}", job.display, clips->first,
                                        error.what()));
            continue;
        }
        for (const std::string &line : edit.said) {
            lines.push_back(std::format("datapacks: {}: {}: {}", job.display, clips->first, line));
        }
        if (edit.words) {
            words = *edit.words;
            changed = true;
            lines.push_back(std::format("datapacks: {} changes {}: {} {}", job.display, clips->first, edit.edited.size(),
                                        edit.edited.size() == 1 ? "frame of an action" : "frames of its actions"));
        }
    }
    std::shared_ptr<const Records> made;
    if (changed) {
        auto records = std::make_shared<Records>();
        records->channels = std::move(words.channels);
        records->keys = std::move(words.keys);
        made = std::move(records);
    }
    held.lock();
    // Kept only while the data and the packs are those it was worked out for; the first worked out stands.
    if (state.data == data && state.packs == packs) {
        for (const std::string &line : lines) {
            Say(line);
        }
        return state.made.try_emplace(folded + "|" + key, made).first->second;
    }
    return made;
}

void PrepareEach(std::stop_token stop);

// The preparing thread: every motion of every model a pack holds a file for, worked out as the game starts, so a load finds it ready.
void PrepareAll(std::stop_token stop) {
    try {
        PrepareEach(stop);
    } catch (const std::exception &error) {
        std::println(stderr, "datapacks: the packs' model files' motions weren't all worked out ahead: {}", error.what());
    }
    // What's left is worked out by the loads, reading the files again, keeping none.
    const std::scoped_lock guard(files.lock);
    files.read.clear();
    files.open = false;
}

void PrepareEach(std::stop_token stop) {
    const auto       started = std::chrono::steady_clock::now();
    std::unique_lock held(lock);
    Fresh();
    std::vector<std::pair<std::string, std::set<std::string>>> motions; // each motion, and the models it's edited for
    for (const auto &[folded, uses] : state.uses) {
        std::set<std::string> keys;
        for (const Use &use : uses) {
            keys.insert(use.key);
        }
        motions.emplace_back(folded, std::move(keys));
    }
    held.unlock();
    for (const auto &[folded, keys] : motions) {
        if (stop.stop_requested()) {
            return;
        }
        // Its records as the data holds them, as standard_motions reads them.
        const std::optional<model_index::Entry> entry = model_index::Find(folded);
        if (!entry || entry->motion.empty()) {
            continue;
        }
        std::vector<std::uint8_t> glb;
        if (!DataReadReadFile(entry->motion, glb)) {
            continue;
        }
        std::optional<noktus::convert::MotionWords> words = noktus::convert::ReadMotionGlb(glb);
        if (!words) {
            continue;
        }
        Records game;
        game.channels = std::move(words->channels);
        game.keys = std::move(words->keys);
        for (const std::string &key : keys) {
            held.lock();
            Fresh();
            if (state.uses.contains(folded) && !state.made.contains(folded + "|" + key)) {
                Work(folded, entry->alias, key, game, held);
            }
            held.unlock();
        }
    }
    std::println(stderr, "datapacks: the packs' model files' motions ({}) worked out in {:.0f} ms", motions.size(),
                 std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count());
}

std::jthread preparing;

// Stops and joins the preparing thread as the game exits, before the other files' state it reads (the data, the index, the packs) goes:
// registered after that state is made, it runs before it's destroyed. (What the thread first makes after this is registered would go
// before it: the thread's path holds no such static but flags and a never-destroyed empty list, convert/pack_motion.cpp.)
void StopPreparing() {
    preparing.request_stop();
    if (preparing.joinable()) {
        preparing.join();
    }
}

} // namespace

void Prepare() {
    // Nothing to read unless a pack holds a model; the bundles' clips are read on the thread, not as the game starts.
    if (!platform::datapacks::HoldsAny(".glb") && !platform::datapacks::HoldsAny(".gltf")) {
        return;
    }
    static const bool stops = std::atexit(StopPreparing) == 0;
    (void)stops;
    {
        const std::scoped_lock guard(files.lock);
        files.open = true;
    }
    preparing = std::jthread(PrepareAll);
}

std::shared_ptr<const Records> Apply(std::string_view alias, const Records &game) {
    // Only for a model a pack's file stands for: another model playing the same motion keeps the game's.
    if (loading.empty()) {
        return nullptr;
    }
    const std::optional<std::string> key = pack_models::KeyOf(loading);
    if (!key) {
        return nullptr;
    }
    std::unique_lock held(lock);
    Fresh();
    const std::string folded = dcdata::FoldPath(alias);
    const auto        uses = state.uses.find(folded);
    if (uses == state.uses.end() || std::ranges::none_of(uses->second, [&](const Use &use) { return use.key == *key; })) {
        return nullptr;
    }
    if (const auto known = state.made.find(folded + "|" + *key); known != state.made.end()) {
        return known->second;
    }
    return Work(folded, alias, *key, game, held);
}

ForModel::ForModel(const void *mds)
    : previous_(std::move(loading)) {
    loading = mds != nullptr ? model_index::AliasOf(mds).value_or("") : "";
}

ForModel::~ForModel() {
    loading = std::move(previous_);
}

} // namespace dc::data::pack_motions
