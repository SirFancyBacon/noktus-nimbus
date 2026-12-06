#include "data/standard_motions.hpp"

#include <array>
#include <bit>
#include <cmath>
#include <cstring>
#include <format>
#include <limits>
#include <list>
#include <map>
#include <mutex>
#include <optional>
#include <print>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include <simdjson.h>

#include "data/data_read.hpp"
#include "data/model_index.hpp"

namespace dc::data::standard_motions {

namespace {

using Records = motion_records::Records;
using Bytes = std::span<const std::uint8_t>;

constexpr std::uint32_t kRotation = 0;
constexpr std::uint32_t kScale = 1;
constexpr std::uint32_t kTranslation = 2;

constexpr std::uint32_t kGlbMagic = 0x46546C67u;  // "glTF"
constexpr std::uint32_t kJsonChunk = 0x4E4F534Au; // "JSON"
constexpr std::uint32_t kBinChunk = 0x004E4942u;  // "BIN\0"

std::uint32_t WordAt(Bytes bytes, std::size_t at) {
    std::uint32_t value = 0;
    std::memcpy(&value, bytes.data() + at, 4);
    return value;
}

// A key's frame from its glTF time, as the converter checked it comes back (convert/standard_motion.cpp, TimeHolds).
std::uint32_t FrameOf(float seconds) {
    return static_cast<std::uint32_t>(std::llround(static_cast<double>(seconds) * 30.0));
}

using Element = simdjson::dom::element;

// An object's member: none where it has no such member, or isn't an object.
std::optional<Element> Member(std::optional<Element> object, std::string_view key) {
    simdjson::dom::object fields;
    Element               value;
    if (!object || object->get(fields) != simdjson::SUCCESS || fields.at_key(key).get(value) != simdjson::SUCCESS) {
        return std::nullopt;
    }
    return value;
}

// A whole number not below zero: none where it's anything else.
std::optional<std::size_t> Unsigned(std::optional<Element> value) {
    std::uint64_t number = 0;
    if (!value || value->get_uint64().get(number) != simdjson::SUCCESS || number > std::numeric_limits<std::size_t>::max()) {
        return std::nullopt;
    }
    return static_cast<std::size_t>(number);
}

bool IsText(std::optional<Element> value, std::string_view text) {
    std::string_view held;
    return value && value->get_string().get(held) == simdjson::SUCCESS && held == text;
}

// An array's items, collected once so they're reached by index at no cost: none where it isn't an array.
std::optional<std::vector<Element>> Items(std::optional<Element> value) {
    simdjson::dom::array array;
    if (!value || value->get(array) != simdjson::SUCCESS) {
        return std::nullopt;
    }
    std::vector<Element> items;
    items.reserve(array.size());
    for (Element item : array) {
        items.push_back(item);
    }
    return items;
}

// What's wrong with a file, for the caller to say.
struct Refused {
    std::string what;
};

// A file's JSON, read with simdjson (a motion's JSON is most of the time it takes to read: several times nlohmann's speed), and its
// binary chunk. The JSON's elements live as long as this.
struct Glb {
    simdjson::dom::parser parser;
    Element               doc;
    Bytes                 bin;
    std::vector<Element>  views;
    std::vector<Element>  accessors;
};

void ReadGlb(Bytes glb, Glb &out) {
    if (glb.size() < 20 || WordAt(glb, 0) != kGlbMagic || WordAt(glb, 4) != 2 || WordAt(glb, 8) > glb.size() || WordAt(glb, 8) < 20) {
        throw Refused{"not a glTF binary"};
    }
    const std::size_t total = WordAt(glb, 8);
    const std::size_t json_size = WordAt(glb, 12);
    if (WordAt(glb, 16) != kJsonChunk || json_size > total - 20) {
        throw Refused{"no JSON chunk"};
    }
    simdjson::dom::object root;
    if (out.parser.parse(reinterpret_cast<const char *>(glb.data() + 20), json_size).get(out.doc) != simdjson::SUCCESS ||
        out.doc.get(root) != simdjson::SUCCESS) {
        throw Refused{"its JSON can't be read"};
    }
    const std::size_t at = 20 + json_size;
    if (total - at >= 8) {
        const std::size_t bin_size = WordAt(glb, at);
        if (WordAt(glb, at + 4) != kBinChunk || bin_size > total - at - 8) {
            throw Refused{"its binary chunk runs past the file"};
        }
        out.bin = glb.subspan(at + 8, bin_size);
    }
    out.views = Items(Member(out.doc, "bufferViews")).value_or(std::vector<Element>{});
    out.accessors = Items(Member(out.doc, "accessors")).value_or(std::vector<Element>{});
}

// A buffer view's bytes, a whole number of `stride`-byte items: `count` of them, or as many as it holds where count is none. Every index
// and range is checked, so a crafted file is refused, never read past.
Bytes View(const Glb &glb, std::optional<Element> index, std::size_t stride, std::optional<std::size_t> count = std::nullopt) {
    const std::optional<std::size_t> at = Unsigned(index);
    if (!at || *at >= glb.views.size()) {
        throw Refused{"a buffer view it names isn't there"};
    }
    const Element     view = glb.views[*at];
    const std::size_t offset = Unsigned(Member(view, "byteOffset")).value_or(0);
    const std::size_t length = Unsigned(Member(view, "byteLength")).value_or(~std::size_t{0});
    if (Unsigned(Member(view, "buffer")).value_or(1) != 0 || offset > glb.bin.size() || length > glb.bin.size() - offset || offset % 4 != 0 ||
        length % stride != 0 || (count && length / stride != *count)) {
        throw Refused{"a buffer view runs past its buffer or doesn't hold what it should"};
    }
    return glb.bin.subspan(offset, length);
}

// A float accessor's bytes, tightly packed as the converter writes them.
Bytes Accessor(const Glb &glb, std::optional<Element> index, std::string_view type, std::size_t lanes, std::size_t count) {
    const std::optional<std::size_t> at = Unsigned(index);
    if (!at || *at >= glb.accessors.size()) {
        throw Refused{"an accessor it names isn't there"};
    }
    const Element accessor = glb.accessors[*at];
    bool          normalized = false;
    if (const auto flag = Member(accessor, "normalized"); flag && flag->get_bool().get(normalized) != simdjson::SUCCESS) {
        normalized = false;
    }
    if (Unsigned(Member(accessor, "componentType")) != 5126 || !IsText(Member(accessor, "type"), type) ||
        Unsigned(Member(accessor, "count")).value_or(0) != count || Unsigned(Member(accessor, "byteOffset")).value_or(0) != 0 ||
        Member(accessor, "sparse") || normalized) {
        throw Refused{"an accessor isn't the floats it should be"};
    }
    return View(glb, Member(accessor, "bufferView"), lanes * 4, count);
}

std::shared_ptr<Records> Read(Bytes file) {
    Glb glb;
    ReadGlb(file, glb);
    const std::optional<Element> motion = Member(Member(glb.doc, "extras"), "dark_cloud_motion");
    if (!motion || !motion->is_object()) {
        throw Refused{"no dark_cloud_motion in its extras"};
    }
    const std::optional<std::vector<Element>> others = Items(Member(motion, "other"));
    if (Unsigned(Member(motion, "version")) != 1 || !others) {
        throw Refused{"a dark_cloud_motion this game doesn't read"};
    }
    const Bytes rows = View(glb, Member(motion, "rows"), 16);
    if (rows.empty()) {
        throw Refused{"no channels"};
    }
    auto records = std::make_shared<Records>();
    records->channels.resize(rows.size() / 16);
    std::size_t total = 0;
    for (std::size_t c = 0; c < records->channels.size(); c++) {
        for (std::size_t i = 0; i < 4; i++) {
            records->channels[c][i] = WordAt(rows, c * 16 + i * 4);
        }
        // Within what the file could hold: a count no buffer could carry is refused before anything is made for it.
        total += records->channels[c][3];
        if (total > glb.bin.size() / 4) {
            throw Refused{"more keys than the file could hold"};
        }
    }
    std::optional<Bytes> key_words;
    if (const auto words = Member(motion, "key_words")) {
        key_words = View(glb, words, 12, total);
    }
    // The other channels' frames and values, by their row.
    std::map<std::size_t, std::pair<Bytes, Bytes>> other;
    for (const Element entry : *others) {
        const std::optional<std::vector<Element>> parts = Items(entry);
        const std::optional<std::size_t>          row = parts && parts->size() == 3 ? Unsigned((*parts)[0]) : std::nullopt;
        if (!row || *row >= records->channels.size()) {
            throw Refused{"an other channel isn't a row, frames and values"};
        }
        const std::size_t count = records->channels[*row][3];
        const Bytes       frames = View(glb, (*parts)[1], 4, count);
        const Bytes       values = View(glb, (*parts)[2], 16, count);
        if (count == 0 || !other.emplace(*row, std::pair(frames, values)).second) {
            throw Refused{"an other channel twice, or without keys"};
        }
    }
    // A standard scale's or translation's fourth word, key by key, where any isn't zero.
    std::optional<Bytes> fourths;
    if (const auto fourth_words = Member(motion, "fourths")) {
        std::size_t fourth_count = 0;
        for (std::size_t c = 0; c < records->channels.size(); c++) {
            const std::uint32_t type = records->channels[c][2];
            if (!other.contains(c) && (type == kScale || type == kTranslation)) {
                fourth_count += records->channels[c][3];
            }
        }
        fourths = View(glb, fourth_words, 4, fourth_count);
    }
    // The first animation's channels and samplers: none of either without one, refused where they aren't lists.
    std::optional<Element> animation;
    if (const auto animations = Items(Member(glb.doc, "animations")); animations && !animations->empty()) {
        animation = (*animations)[0];
    }
    const auto listed = [&](std::string_view key) -> std::optional<std::vector<Element>> {
        const std::optional<Element> member = Member(animation, key);
        return member ? Items(member) : std::vector<Element>{};
    };
    const std::optional<std::vector<Element>> channels = listed("channels");
    const std::optional<std::vector<Element>> samplers = listed("samplers");
    if (!channels || !samplers) {
        throw Refused{"its animation isn't channels and samplers"};
    }

    records->keys.reserve(total);
    std::size_t standard = 0;
    std::size_t key = 0;
    std::size_t fourth = 0;
    for (std::size_t c = 0; c < records->channels.size(); c++) {
        const auto         &row = records->channels[c];
        const std::uint32_t type = row[2];
        const std::size_t   count = row[3];
        if (count == 0) {
            continue;
        }
        // A key's three words after its frame, where the motion has any.
        const auto words = [&](std::size_t k, std::array<std::uint32_t, 8> &out) {
            for (std::size_t i = 0; i < 3; i++) {
                out[1 + i] = key_words ? WordAt(*key_words, (key + k) * 12 + i * 4) : 0;
            }
        };
        if (const auto found = other.find(c); found != other.end()) {
            for (std::size_t k = 0; k < count; k++) {
                std::array<std::uint32_t, 8> out{};
                out[0] = WordAt(found->second.first, k * 4);
                words(k, out);
                for (std::size_t i = 0; i < 4; i++) {
                    out[4 + i] = WordAt(found->second.second, k * 16 + i * 4);
                }
                records->keys.push_back(out);
            }
            key += count;
            continue;
        }
        // glTF's own channel, the next in the animation: on this row's frame, with this row's kind of key, played as the game plays it.
        if (type != kRotation && type != kScale && type != kTranslation) {
            throw Refused{std::format("channel {} has keys but is neither glTF's nor an other channel", c)};
        }
        if (standard >= channels->size()) {
            throw Refused{"fewer glTF channels than its rows say"};
        }
        const Element                    channel = (*channels)[standard++];
        const std::optional<Element>     target = Member(channel, "target");
        const std::string_view           path = type == kRotation ? "rotation" : (type == kScale ? "scale" : "translation");
        const std::optional<std::size_t> sampler = Unsigned(Member(channel, "sampler"));
        const std::optional<Element>     interpolation = sampler && *sampler < samplers->size() ? Member((*samplers)[*sampler], "interpolation") : std::nullopt;
        if (Unsigned(Member(target, "node")) != row[0] || !IsText(Member(target, "path"), path) || !sampler || *sampler >= samplers->size() ||
            (interpolation && !IsText(interpolation, "LINEAR"))) {
            throw Refused{std::format("glTF channel {} isn't row {}'s frame and kind, played as the game plays it", standard - 1, c)};
        }
        const bool    rotation = type == kRotation;
        const Element used = (*samplers)[*sampler];
        const Bytes   times = Accessor(glb, Member(used, "input"), "SCALAR", 1, count);
        const Bytes   values = Accessor(glb, Member(used, "output"), rotation ? "VEC4" : "VEC3", rotation ? 4 : 3, count);
        float         last = -1.0f;
        long long     last_frame = -1;
        for (std::size_t k = 0; k < count; k++) {
            std::array<std::uint32_t, 8> out{};
            // As the converter writes them (TimeHolds, keys rising): finite, not before the start, each after the last, on a
            // frame after the last key's, and a frame number a key's word holds. Anything else isn't a file of the
            // converter's.
            const float time = std::bit_cast<float>(WordAt(times, k * 4));
            if (!std::isfinite(time) || time < 0.0f || time <= last || static_cast<double>(time) * 30.0 > 4294967295.0 ||
                static_cast<long long>(FrameOf(time)) <= last_frame) {
                throw Refused{std::format("channel {}'s key {} has a time no frame of the game's has", c, k)};
            }
            last = time;
            out[0] = FrameOf(time);
            last_frame = out[0];
            words(k, out);
            if (rotation) {
                // glTF's (x, y, z, w) back to the game's (w, -x, -y, -z): sign flips, exact.
                out[4] = WordAt(values, k * 16 + 12);
                out[5] = WordAt(values, k * 16) ^ 0x80000000u;
                out[6] = WordAt(values, k * 16 + 4) ^ 0x80000000u;
                out[7] = WordAt(values, k * 16 + 8) ^ 0x80000000u;
            } else {
                for (std::size_t i = 0; i < 3; i++) {
                    out[4 + i] = WordAt(values, k * 12 + i * 4);
                }
                out[7] = fourths ? WordAt(*fourths, (fourth + k) * 4) : 0;
            }
            records->keys.push_back(out);
        }
        if (!rotation) {
            fourth += count;
        }
        key += count;
    }
    if (standard != channels->size()) {
        throw Refused{"more glTF channels than its rows say"};
    }
    return records;
}

std::shared_ptr<Records> ReadOrSay(Bytes glb, std::string *why) {
    try {
        return Read(glb);
    } catch (const Refused &refused) {
        if (why != nullptr) {
            *why = refused.what;
        }
    }
    return nullptr;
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
        return records == nullptr ? 0 : records->channels.size() * sizeof(records->channels[0]) + records->keys.size() * sizeof(records->keys[0]);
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
    if (!entry || entry->motion.empty()) {
        return nullptr;
    }
    model_index::ByName(bytes, *entry);
    Kept &kept = Motions();
    {
        std::lock_guard guard(kept.lock);
        if (auto held = kept.Take(entry->motion)) {
            return std::move(*held);
        }
    }
    std::vector<std::uint8_t>      glb;
    std::string                    why = "the data has no such file";
    std::shared_ptr<const Records> records = DataReadReadFile(entry->motion, glb) ? ReadOrSay(glb, &why) : nullptr;
    if (!records) {
        std::println(stderr, "standard motions: {} ({}): {}; the motion isn't played", entry->motion, entry->alias, why);
    }
    std::lock_guard guard(kept.lock);
    kept.Keep(entry->motion, records);
    return records;
}

} // namespace dc::data::standard_motions
