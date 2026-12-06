#include "pack_motion.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <format>
#include <limits>
#include <map>
#include <set>
#include <tuple>
#include <utility>

#include "export_model.hpp"
#include "model_clips.hpp"

namespace noktus::convert {

using Json = nlohmann::json;

namespace {

// What in a pack's file can't be read, for the caller to say.
struct Refused {
    std::string what;
};

// The most keys a sampler may hold, and the longest action rewritten key by key: past them a crafted file would take the game's memory.
constexpr std::size_t   kMostKeys = 1u << 20;
constexpr std::uint64_t kLongestAction = 16384;
// The most values read from a file's samplers for one motion, every clip together.
constexpr std::size_t kMostValues = 1u << 24;

// How far a pack's value may be from export-model's and still be the game's own (a tool reading and writing the file rounds).
constexpr float kSame = 1e-4f;

enum class Path { Translation, Rotation, Scale };

const char *PathName(Path path) {
    return path == Path::Translation ? "translation" : (path == Path::Rotation ? "rotation" : "scale");
}

std::size_t Width(Path path) {
    return path == Path::Rotation ? 4 : 3;
}

// An object's list (or object) of that name, read in place: an empty one where it has none. (`value` would copy it.)
const Json &Listed(const Json &object, const char *key) {
    // Never destroyed: the game's thread working out pack motions may read it as the game exits (data/pack_motions.cpp).
    static const Json *const kEmpty = new Json(Json::array());
    if (!object.is_object()) {
        return *kEmpty;
    }
    const auto found = object.find(key);
    return found == object.end() ? *kEmpty : *found;
}

// A whole number not below zero, however the JSON holds it.
std::optional<std::size_t> Whole(const Json &value) {
    if (!value.is_number_integer() || (!value.is_number_unsigned() && value.get<std::int64_t>() < 0)) {
        return std::nullopt;
    }
    return value.get<std::size_t>();
}

std::optional<std::size_t> Index(const Json &object, const char *key) {
    if (!object.is_object()) {
        return std::nullopt;
    }
    const auto found = object.find(key);
    return found == object.end() ? std::nullopt : Whole(*found);
}

// An accessor's values, `width` a value: floats, or normalised integers as glTF reads them, through its view's stride.
std::vector<float> Floats(const GltfDocument &gltf, const Json &index, std::size_t width) {
    const Json &accessors = Listed(gltf.doc, "accessors");
    const std::optional<std::size_t> at = Whole(index);
    if (!at || *at >= accessors.size()) {
        throw Refused{"a sampler names an accessor the file hasn't"};
    }
    const Json       &accessor = accessors[*at];
    const std::size_t count = Index(accessor, "count").value_or(0);
    const char       *type = width == 1 ? "SCALAR" : (width == 3 ? "VEC3" : "VEC4");
    const int         component = accessor.value("componentType", 0);
    const bool        normalized = accessor.value("normalized", false);
    std::size_t       size = 0;
    switch (component) {
    case 5126: size = 4; break;
    case 5120: case 5121: size = normalized ? 1 : 0; break;
    case 5122: case 5123: size = normalized ? 2 : 0; break;
    default: break;
    }
    if (size == 0 || accessor.value("type", "") != type || count == 0 || count > kMostKeys || accessor.contains("sparse")) {
        throw Refused{std::format("an accessor isn't the {} a sampler needs", type)};
    }
    const auto view_index = Index(accessor, "bufferView");
    const Json &views = Listed(gltf.doc, "bufferViews");
    if (!view_index || *view_index >= views.size()) {
        throw Refused{"an accessor names a buffer view the file hasn't"};
    }
    const Json       &view = views[*view_index];
    const std::size_t buffer = Index(view, "buffer").value_or(gltf.buffers.size());
    const std::size_t view_offset = Index(view, "byteOffset").value_or(0);
    const std::size_t view_length = Index(view, "byteLength").value_or(0);
    const std::size_t element = size * width;
    const std::size_t stride = Index(view, "byteStride").value_or(element);
    const std::size_t offset = Index(accessor, "byteOffset").value_or(0);
    if (buffer >= gltf.buffers.size() || view_offset > gltf.buffers[buffer].size() || view_length > gltf.buffers[buffer].size() - view_offset ||
        stride < element || offset > view_length || (count - 1) > (view_length - offset - std::min(element, view_length - offset)) / stride ||
        offset + (count - 1) * stride + element > view_length) {
        throw Refused{"an accessor runs past its buffer"};
    }
    const unsigned char *bytes = gltf.buffers[buffer].data() + view_offset + offset;
    std::vector<float>   values(count * width);
    for (std::size_t i = 0; i < count; i++) {
        for (std::size_t lane = 0; lane < width; lane++) {
            const unsigned char *at = bytes + i * stride + lane * size;
            float                value = 0;
            switch (component) {
            case 5126: std::memcpy(&value, at, 4); break;
            case 5120: value = std::max(static_cast<float>(static_cast<std::int8_t>(at[0])) / 127.0f, -1.0f); break;
            case 5121: value = static_cast<float>(at[0]) / 255.0f; break;
            case 5122: {
                std::int16_t v = 0;
                std::memcpy(&v, at, 2);
                value = std::max(static_cast<float>(v) / 32767.0f, -1.0f);
                break;
            }
            default: {
                std::uint16_t v = 0;
                std::memcpy(&v, at, 2);
                value = static_cast<float>(v) / 65535.0f;
                break;
            }
            }
            if (!std::isfinite(value)) {
                throw Refused{"an accessor holds a value that isn't a number"};
            }
            values[i * width + lane] = value;
        }
    }
    return values;
}

struct Sampler {
    std::vector<float> times;
    std::vector<float> values; // CUBICSPLINE: in-tangent, value, out-tangent for each key
    enum class Kind { Step, Linear, Cubic } kind = Kind::Linear;
    std::size_t width = 3;
};

Sampler ReadSampler(const GltfDocument &gltf, const Json &sampler, Path path) {
    Sampler out;
    out.width = Width(path);
    const std::string interpolation = sampler.value("interpolation", "LINEAR");
    out.kind = interpolation == "STEP" ? Sampler::Kind::Step : (interpolation == "CUBICSPLINE" ? Sampler::Kind::Cubic : Sampler::Kind::Linear);
    if (interpolation != "STEP" && interpolation != "CUBICSPLINE" && interpolation != "LINEAR") {
        throw Refused{std::format("a sampler interpolates as {}, which glTF hasn't", interpolation)};
    }
    out.times = Floats(gltf, sampler.value("input", Json()), 1);
    out.values = Floats(gltf, sampler.value("output", Json()), out.width);
    if (out.values.size() != out.times.size() * out.width * (out.kind == Sampler::Kind::Cubic ? 3 : 1)) {
        throw Refused{"a sampler's values aren't as many as its times"};
    }
    for (std::size_t i = 1; i < out.times.size(); i++) {
        if (!(out.times[i] > out.times[i - 1])) {
            throw Refused{"a sampler's times don't rise"};
        }
    }
    return out;
}

using Value = std::array<float, 4>;

Value At(const Sampler &s, std::size_t key) {
    Value             out{};
    const std::size_t at = (s.kind == Sampler::Kind::Cubic ? key * 3 + 1 : key) * s.width;
    for (std::size_t lane = 0; lane < s.width; lane++) {
        out[lane] = s.values[at + lane];
    }
    return out;
}

Value Normalised(Value q) {
    const double length = std::sqrt(double(q[0]) * q[0] + double(q[1]) * q[1] + double(q[2]) * q[2] + double(q[3]) * q[3]);
    if (length < 1e-12) {
        return {0, 0, 0, 1};
    }
    for (float &lane : q) {
        lane = static_cast<float>(lane / length);
    }
    return q;
}

// The sampler's value at `time` seconds, as glTF interpolates it: held before the first key and after the last.
Value Sample(const Sampler &s, float time, bool rotation) {
    const std::size_t n = s.times.size();
    if (time <= s.times.front()) {
        return At(s, 0);
    }
    if (time >= s.times.back()) {
        return At(s, n - 1);
    }
    const std::size_t next = static_cast<std::size_t>(std::ranges::upper_bound(s.times, time) - s.times.begin());
    const std::size_t key = next - 1;
    const double      span = double(s.times[next]) - s.times[key];
    const double      u = (double(time) - s.times[key]) / span;
    const Value       a = At(s, key);
    const Value       b = At(s, next);
    Value             out{};
    if (s.kind == Sampler::Kind::Step) {
        return a;
    }
    if (s.kind == Sampler::Kind::Cubic) {
        const double u2 = u * u, u3 = u2 * u;
        for (std::size_t lane = 0; lane < s.width; lane++) {
            const double m0 = span * s.values[(key * 3 + 2) * s.width + lane];
            const double m1 = span * s.values[(next * 3) * s.width + lane];
            out[lane] = static_cast<float>((2 * u3 - 3 * u2 + 1) * a[lane] + (u3 - 2 * u2 + u) * m0 + (-2 * u3 + 3 * u2) * b[lane] + (u3 - u2) * m1);
        }
        return rotation ? Normalised(out) : out;
    }
    if (!rotation) {
        for (std::size_t lane = 0; lane < s.width; lane++) {
            out[lane] = static_cast<float>(a[lane] + (double(b[lane]) - a[lane]) * u);
        }
        return out;
    }
    // Spherical, the shorter way round.
    double dot = 0;
    for (std::size_t lane = 0; lane < 4; lane++) {
        dot += double(a[lane]) * b[lane];
    }
    const double sign = dot < 0 ? -1.0 : 1.0;
    dot = std::min(std::fabs(dot), 1.0);
    double wa = 1 - u, wb = u;
    if (dot < 1 - 1e-6) {
        const double angle = std::acos(dot);
        wa = std::sin((1 - u) * angle) / std::sin(angle);
        wb = std::sin(u * angle) / std::sin(angle);
    }
    for (std::size_t lane = 0; lane < 4; lane++) {
        out[lane] = static_cast<float>(wa * a[lane] + wb * sign * b[lane]);
    }
    return Normalised(out);
}

bool Same(const Value &a, const Value &b, Path path) {
    if (path == Path::Rotation) {
        // q and -q are one turn.
        for (const float sign : {1.0f, -1.0f}) {
            bool same = true;
            for (std::size_t lane = 0; lane < 4 && same; lane++) {
                same = std::fabs(a[lane] - sign * b[lane]) <= kSame;
            }
            if (same) {
                return true;
            }
        }
        return false;
    }
    for (std::size_t lane = 0; lane < 3; lane++) {
        if (std::fabs(a[lane] - b[lane]) > kSame * std::max(1.0f, std::fabs(b[lane]))) {
            return false;
        }
    }
    return true;
}

// A node's resting value of a path, as its JSON says it (a matrix split, or its own translation, rotation and scale).
Value Resting(const Json &node, Path path) {
    if (node.contains("matrix") && node["matrix"].is_array() && node["matrix"].size() == 16) {
        Matrix m{};
        for (std::size_t i = 0; i < 16; i++) {
            m[i] = node["matrix"][i].is_number() ? node["matrix"][i].get<float>() : 0.0f;
        }
        const Decomposed parts = Decompose(m);
        if (path == Path::Translation) {
            return {parts.translation[0], parts.translation[1], parts.translation[2], 0};
        }
        if (path == Path::Rotation) {
            return {parts.rotation[0], parts.rotation[1], parts.rotation[2], parts.rotation[3]};
        }
        return {parts.scale[0], parts.scale[1], parts.scale[2], 0};
    }
    const char *key = PathName(path);
    Value       out = path == Path::Rotation ? Value{0, 0, 0, 1} : (path == Path::Scale ? Value{1, 1, 1, 0} : Value{});
    if (node.contains(key) && node[key].is_array() && node[key].size() == Width(path)) {
        for (std::size_t lane = 0; lane < Width(path); lane++) {
            out[lane] = node[key][lane].is_number() ? node[key][lane].get<float>() : out[lane];
        }
    }
    return out;
}

// A node's name before its frame codes ("__"), ASCII case folded: how a tool's file names a model's frame.
std::string Stem(std::string_view name) {
    std::string stem(name.substr(0, name.find("__")));
    for (char &c : stem) {
        c = static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
    }
    return stem;
}

// A node's name to find it by when a tool has renamed it: its frame's name before its codes, case folded, and ".rotation" still on a
// shear helper's ("body__xyz.rotation" and "body__xyz" are two parts, "body.rotation" and "body").
std::string StemOf(std::string_view name) {
    constexpr std::string_view kHelper = ".rotation";
    if (name.size() > kHelper.size() && Stem(name.substr(name.size() - kHelper.size())) == kHelper) {
        return Stem(name.substr(0, name.size() - kHelper.size())) + std::string(kHelper);
    }
    return Stem(name);
}

// A frame's part a node is: the frame itself, or its shear helper ("<frame>.rotation").
struct Part {
    std::size_t frame = 0;
    bool        helper = false;
};

// The game's rotation and scale of a basis it poses as scale after rotation: the transpose split as glTF's rotation then scale, the
// rotation turned back. A key's value is the game's (w, -x, -y, -z).
std::pair<Value, Vector3> GameRotationAndScale(const Basis &basis) {
    Basis transposed{};
    for (int r = 0; r < 3; r++) {
        for (int c = 0; c < 3; c++) {
            transposed[r][c] = basis[c][r];
        }
    }
    const auto [q, s] = RotationAndScale(transposed);
    return {Value{q[3], q[0], q[1], q[2]}, s};
}

std::array<std::uint32_t, 8> KeyWords(std::uint64_t frame, const Value &value) {
    return {static_cast<std::uint32_t>(frame), 0, 0, 0, std::bit_cast<std::uint32_t>(value[0]), std::bit_cast<std::uint32_t>(value[1]),
            std::bit_cast<std::uint32_t>(value[2]), std::bit_cast<std::uint32_t>(value[3])};
}

struct Row {
    std::array<std::uint32_t, 4>              head; // frame, target, type, (count, made again)
    std::vector<std::array<std::uint32_t, 8>> keys;
};

std::vector<Row> Rows(const MotionWords &words) {
    std::vector<Row> rows;
    std::size_t      key = 0;
    for (const auto &head : words.channels) {
        Row row{head, {}};
        for (std::uint32_t k = 0; k < head[3]; k++) {
            row.keys.push_back(words.keys.at(key++));
        }
        rows.push_back(std::move(row));
    }
    return rows;
}

MotionWords Words(const std::vector<Row> &rows) {
    MotionWords out;
    for (const Row &row : rows) {
        std::array<std::uint32_t, 4> head = row.head;
        head[3] = static_cast<std::uint32_t>(row.keys.size());
        out.channels.push_back(head);
        out.keys.insert(out.keys.end(), row.keys.begin(), row.keys.end());
    }
    return out;
}

// The last of a frame's rows of a kind, which is what the game plays (a later list of a frame and kind over an earlier).
std::optional<std::size_t> LastRow(const std::vector<Row> &rows, std::size_t frame, std::uint32_t type) {
    std::optional<std::size_t> found;
    for (std::size_t r = 0; r < rows.size(); r++) {
        if (rows[r].head[0] == frame && rows[r].head[2] == type) {
            found = r;
        }
    }
    return found;
}

} // namespace

namespace {

std::uint32_t Word32(std::span<const std::uint8_t> bytes, std::size_t at) {
    std::uint32_t value = 0;
    std::memcpy(&value, bytes.data() + at, 4);
    return value;
}

// A data URI's bytes, base64 after its comma; none where it isn't one.
std::optional<std::vector<std::uint8_t>> DataUri(std::string_view uri) {
    const std::size_t comma = uri.find(',');
    if (!uri.starts_with("data:") || comma == std::string_view::npos || !uri.substr(0, comma).ends_with(";base64")) {
        return std::nullopt;
    }
    std::vector<std::uint8_t> out;
    std::uint32_t             bits = 0;
    int                       count = 0;
    for (const char c : uri.substr(comma + 1)) {
        int v = -1;
        if (c >= 'A' && c <= 'Z') v = c - 'A';
        else if (c >= 'a' && c <= 'z') v = c - 'a' + 26;
        else if (c >= '0' && c <= '9') v = c - '0' + 52;
        else if (c == '+' || c == '-') v = 62;
        else if (c == '/' || c == '_') v = 63;
        else if (c == '=') break;
        else return std::nullopt;
        bits = (bits << 6) | static_cast<std::uint32_t>(v);
        if (++count == 4) {
            out.push_back(static_cast<std::uint8_t>(bits >> 16));
            out.push_back(static_cast<std::uint8_t>(bits >> 8));
            out.push_back(static_cast<std::uint8_t>(bits));
            bits = 0;
            count = 0;
        }
    }
    if (count == 2) {
        out.push_back(static_cast<std::uint8_t>(bits >> 4));
    } else if (count == 3) {
        out.push_back(static_cast<std::uint8_t>(bits >> 10));
        out.push_back(static_cast<std::uint8_t>(bits >> 2));
    } else if (count == 1) {
        return std::nullopt;
    }
    return out;
}

// A relative URI's path, its %XX escapes decoded, from `folder`, normalised; none where it leaves the data's root or names no file.
std::optional<std::string> Beside(std::string_view folder, std::string_view uri) {
    std::string decoded;
    for (std::size_t i = 0; i < uri.size(); i++) {
        const auto digit = [](char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; };
        if (uri[i] == '%' && i + 2 < uri.size() && digit(uri[i + 1]) >= 0 && digit(uri[i + 2]) >= 0) {
            decoded.push_back(static_cast<char>(digit(uri[i + 1]) * 16 + digit(uri[i + 2])));
            i += 2;
        } else {
            decoded.push_back(uri[i]);
        }
    }
    if (decoded.empty() || decoded.contains(':') || decoded.starts_with('/') || decoded.contains('\\')) {
        return std::nullopt;
    }
    const std::filesystem::path normal = std::filesystem::path(std::string(folder) + decoded).lexically_normal();
    const std::string           path = normal.generic_string();
    if (path.empty() || normal.empty() || *normal.begin() == ".." || path.starts_with('/') || path.ends_with('/')) {
        return std::nullopt;
    }
    return path;
}

} // namespace

std::optional<GltfDocument> ReadPackGltf(std::span<const std::uint8_t> bytes, std::string_view name, const PackNeighbour &neighbour, std::string &why) {
    try {
        // The file and every buffer it reads, together: a .gltf may name one large buffer many times.
        std::uint64_t held = bytes.size();
        const auto    room = [&](std::size_t more) {
            held += more;
            return held <= kMostPackBytes;
        };
        GltfDocument                      document;
        std::optional<std::span<const std::uint8_t>> bin;
        if (bytes.size() >= 4 && Word32(bytes, 0) == 0x46546C67u) {
            const std::size_t total = bytes.size() >= 12 ? Word32(bytes, 8) : 0;
            if (bytes.size() < 20 || total < 20 || total > bytes.size()) {
                why = "it isn't a whole glTF binary";
                return std::nullopt;
            }
            const std::size_t json = Word32(bytes, 12);
            if (Word32(bytes, 16) != 0x4E4F534Au || json > total - 20) {
                why = "its JSON chunk runs past the file";
                return std::nullopt;
            }
            document.doc = Json::parse(bytes.begin() + 20, bytes.begin() + 20 + static_cast<std::ptrdiff_t>(json), nullptr, false);
            const std::size_t at = 20 + json;
            if (total - at >= 8) {
                const std::size_t length = Word32(bytes, at);
                if (Word32(bytes, at + 4) != 0x004E4942u || length > total - at - 8) {
                    why = "its binary chunk runs past the file";
                    return std::nullopt;
                }
                bin = bytes.subspan(at + 8, length);
            }
        } else {
            document.doc = Json::parse(bytes.begin(), bytes.end(), nullptr, false);
        }
        if (document.doc.is_discarded() || !document.doc.is_object()) {
            why = "its JSON can't be read";
            return std::nullopt;
        }
        const std::string_view folder = name.substr(0, name.rfind('/') + 1);
        const Json            &buffers = Listed(document.doc, "buffers");
        if (!buffers.is_array()) {
            why = "its buffers aren't a list";
            return std::nullopt;
        }
        for (std::size_t b = 0; b < buffers.size(); b++) {
            const Json &buffer = buffers[b];
            if (!buffer.is_object()) {
                why = std::format("its buffer {} isn't one", b);
                return std::nullopt;
            }
            const auto uri = buffer.find("uri");
            if (uri == buffer.end()) {
                if (b == 0 && bin) {
                    document.buffers.emplace_back(bin->begin(), bin->end());
                    continue;
                }
                why = std::format("its buffer {} has nothing in it", b);
                return std::nullopt;
            }
            if (!uri->is_string()) {
                why = std::format("its buffer {}'s URI isn't text", b);
                return std::nullopt;
            }
            const std::string text = uri->get<std::string>();
            if (text.starts_with("data:")) {
                std::optional<std::vector<std::uint8_t>> inline_bytes = DataUri(text);
                if (inline_bytes && !room(inline_bytes->size())) {
                    why = "it and its buffers hold more than a model's file may";
                    return std::nullopt;
                }
                if (!inline_bytes) {
                    why = std::format("its buffer {} is written into it in a way it can't read (base64 is read)", b);
                    return std::nullopt;
                }
                document.buffers.push_back(std::move(*inline_bytes));
                continue;
            }
            const std::optional<std::string> path = Beside(folder, text);
            std::optional<std::vector<std::uint8_t>> beside = path ? neighbour(*path) : std::nullopt;
            if (!beside) {
                why = std::format("its buffer {} isn't beside it in its pack", text);
                return std::nullopt;
            }
            if (!room(beside->size())) {
                why = "it and its buffers hold more than a model's file may";
                return std::nullopt;
            }
            document.buffers.push_back(std::move(*beside));
        }
        return document;
    } catch (const std::bad_alloc &) {
        why = "it's too large to read";
    } catch (const std::exception &error) {
        why = error.what();
    }
    return std::nullopt;
}

std::vector<PackClipSet> BundleClips(std::string_view bundle, const Json &gltf, const Json &sidecar, const Json &clips) {
    std::vector<std::string> scenes;
    for (const Json &scene : Listed(gltf, "scenes")) {
        scenes.push_back(scene.value("name", std::format("scene_{}", scenes.size())));
    }
    const std::vector<std::string> paths = ExportPaths(bundle, scenes);
    // A character's models, each with its frames; a loose model's document is its one model.
    std::vector<const Json *> models;
    if (sidecar.contains("models") && sidecar["models"].is_array()) {
        for (const Json &model : sidecar["models"]) {
            models.push_back(&model);
        }
    } else if (sidecar.contains("frames")) {
        models.push_back(&sidecar);
    }
    std::vector<PackClipSet> out;
    for (const Json *model : models) {
        const std::size_t scene = Index(*model, "scene").value_or(0);
        const std::size_t offset = Index(*model, "node_offset").value_or(0);
        if (scene >= paths.size()) {
            continue;
        }
        PackClipSet set;
        set.scene = scene;
        set.path = paths[scene];
        set.model.nodes = Listed(gltf, "nodes");
        set.model.state = clips.value("state", Json::object());
        set.model.node_offset = offset;
        for (const Json &frame : Listed(*model, "frames")) {
            Matrix matrix = Identity();
            if (frame.contains("local_matrix") && frame["local_matrix"].is_array() && frame["local_matrix"].size() == 16) {
                for (std::size_t i = 0; i < 16; i++) {
                    matrix[i] = frame["local_matrix"][i].get<float>();
                }
            }
            set.model.rest.push_back(matrix);
        }
        // export-model names a clip placed for this model's scene as its motion's (its "@<scene>" taken off).
        const std::string suffix = "@" + scenes[scene];
        for (const Json &clip : Listed(clips, "clips")) {
            if (Index(clip, "node_offset") != offset) {
                continue;
            }
            std::string name = clip.value("name", "");
            std::string exported = name;
            if (exported.ends_with(suffix) && exported.size() > suffix.size()) {
                exported.resize(exported.size() - suffix.size());
            }
            set.clips[clip.value("motion", "")].push_back(
                {exported, name, Index(clip, "start").value_or(0), Index(clip, "end").value_or(0), clip.value("morphs", true)});
        }
        if (!set.clips.empty()) {
            out.push_back(std::move(set));
        }
    }
    return out;
}

std::vector<MotionChannel> ChannelsOfWords(const MotionWords &words, const std::string &alias) {
    std::vector<MotionChannel> channels;
    channels.reserve(words.channels.size());
    std::size_t key = 0;
    for (const std::array<std::uint32_t, 4> &row : words.channels) {
        MotionChannel channel;
        channel.alias = alias;
        channel.frame = static_cast<std::int32_t>(row[0]);
        channel.target = static_cast<std::int32_t>(row[1]);
        channel.type = static_cast<std::int32_t>(row[2]);
        channel.keys.resize(row[3]);
        for (MotionKey &out : channel.keys) {
            const std::array<std::uint32_t, 8> &in = words.keys.at(key++);
            out.frame = in[0];
            out.reserved = {in[1], in[2], in[3]};
            bool numbers = true;
            for (std::size_t lane = 0; lane < 4; lane++) {
                const float value = std::bit_cast<float>(in[4 + lane]);
                numbers = numbers && std::isfinite(value);
                out.value[lane] = std::isfinite(value) ? value : 0.0f;
            }
            if (!numbers) {
                out.words = std::array<std::uint32_t, 4>{in[4], in[5], in[6], in[7]};
            }
        }
        channels.push_back(std::move(channel));
    }
    return channels;
}

PackMotionEdit ApplyPackClips(const std::string &alias, const MotionWords &motion, const PackClipModel &model, std::span<const PackClip> clips,
                              const GltfDocument &pack) {
    PackMotionEdit out;
    try {
        const std::vector<MotionChannel> channels = ChannelsOfWords(motion, alias);
        const Json                      &nodes = model.nodes;
        const std::size_t                frames = model.rest.size();
        if (!nodes.is_array() || model.node_offset > nodes.size() || frames > nodes.size() - model.node_offset) {
            throw Refused{"its model's frames aren't the bundle's"};
        }
        // The bundle's nodes as the model's parts, and the same by name, as a tool's file names them.
        std::map<std::size_t, Part> bundle_parts;
        std::map<std::size_t, std::size_t> helper_of; // frame -> its helper's node
        for (std::size_t f = 0; f < frames; f++) {
            bundle_parts[model.node_offset + f] = {f, false};
        }
        for (const Json &pair : Listed(model.state, "helpers")) {
            const std::size_t node = pair.at(0).get<std::size_t>();
            const std::size_t helper = pair.at(1).get<std::size_t>();
            if (node >= model.node_offset && node - model.node_offset < frames && helper < nodes.size()) {
                bundle_parts[helper] = {node - model.node_offset, true};
                helper_of[node - model.node_offset] = helper;
            }
        }
        // By name: the whole name first, as export-model wrote it; else the name before its codes, ASCII case folded, as a tool may have
        // renamed it. None where two parts share one.
        std::map<std::string, std::optional<Part>> by_whole, by_stem;
        for (const auto &[node, part] : bundle_parts) {
            const std::string name = nodes[node].value("name", "");
            if (name.empty()) {
                continue;
            }
            for (auto [names, key] : {std::pair(&by_whole, name), std::pair(&by_stem, StemOf(name))}) {
                const auto [at, added] = names->try_emplace(key, part);
                if (!added) {
                    at->second.reset();
                }
            }
        }
        const Json &pack_nodes = Listed(pack.doc, "nodes");
        std::map<std::size_t, Part> pack_parts;
        for (std::size_t n = 0; n < pack_nodes.size(); n++) {
            const std::string name = pack_nodes[n].value("name", "");
            if (const auto whole = by_whole.find(name); whole != by_whole.end()) {
                if (whole->second) {
                    pack_parts[n] = *whole->second;
                }
            } else if (const auto stem = by_stem.find(StemOf(name)); stem != by_stem.end() && stem->second) {
                pack_parts[n] = *stem->second;
            }
        }
        std::map<std::string, const Json *> animations;
        for (const Json &animation : Listed(pack.doc, "animations")) {
            if (animation.contains("name") && animation["name"].is_string()) {
                animations.try_emplace(animation["name"].get<std::string>(), &animation);
            }
        }

        std::vector<Row>      rows = Rows(motion);
        bool                  changed = false;
        std::set<std::size_t> unknown; // pack nodes said not to be frames
        std::size_t           budget = 0; // values read from the file
        // The highest frame the motion moves (its rotation, scale, translation and vertex lists, which name a model's frame): every model
        // it plays on has it, as the game indexes a model's frames by a motion's lists unchecked, so a list the pack adds for a frame the
        // motion doesn't move must be no higher.
        std::optional<std::uint32_t> highest;
        for (const Row &row : rows) {
            if ((row.head[2] <= 2 || row.head[2] == 12) && static_cast<std::int32_t>(row.head[0]) >= 0) {
                highest = std::max(highest.value_or(0), row.head[0]);
            }
        }
        // The frames two of the file's actions share (one's last, the next one's first): each says the frame as its action left it, so
        // one action's edit there isn't another's.
        std::set<std::uint64_t> shared;
        for (const PackClip &a : clips) {
            for (const PackClip &b : clips) {
                if (&a != &b && animations.contains(a.exported) && animations.contains(b.exported) && a.end == b.start) {
                    shared.insert(a.end);
                }
            }
        }
        // The clips the file has, as export-model makes them from the game's motion: a builder for those made with the model's state, one
        // for those made with its helpers alone (motions placed from other packs), each clip's animation by its number.
        std::map<const PackClip *, std::size_t> made_clips;
        std::map<bool, GltfDocument>            made_documents;
        for (const bool morphs : {true, false}) {
            std::optional<GltfBuilder> builder;
            for (const PackClip &clip : clips) {
                if (clip.morphs != morphs || !animations.contains(clip.exported) || clip.end < clip.start || clip.end - clip.start > kLongestAction) {
                    continue;
                }
                if (!builder) {
                    builder.emplace();
                    builder->doc["nodes"] = nodes;
                    builder->SetClipState(model.state, {{alias, channels.data()}});
                    if (!morphs) {
                        builder->baked.clear();
                        builder->authored.clear();
                        builder->reset_rotation_scale.clear();
                        builder->morph_targets.clear();
                        builder->morph_poses.clear();
                    }
                }
                if (const auto at = AnimationClip(*builder, clip.name, channels, clip.start, clip.end, model.node_offset, morphs)) {
                    made_clips[&clip] = *at;
                }
            }
            if (builder) {
                made_documents[morphs] = builder->Finish();
            }
        }
        for (const PackClip &clip : clips) {
            const auto found = animations.find(clip.exported);
            if (found == animations.end()) {
                continue;
            }
            if (clip.end < clip.start || clip.end - clip.start > kLongestAction) {
                throw Refused{std::format("{} is longer than an action may be rewritten", clip.exported)};
            }
            std::map<std::pair<Part, Path>, Sampler, decltype([](const auto &a, const auto &b) {
                         return std::tuple(a.first.frame, a.first.helper, a.second) < std::tuple(b.first.frame, b.first.helper, b.second);
                     })>
                theirs, ours;
            // The clip as export-model makes it from the game's motion.
            if (const auto made = made_clips.find(&clip); made != made_clips.end()) {
                const GltfDocument &document = made_documents.at(clip.morphs);
                const Json         &animation = document.doc.at("animations").at(made->second);
                for (const Json &channel : animation.at("channels")) {
                    const std::string path = channel.at("target").value("path", "");
                    const auto        node = Index(channel.at("target"), "node");
                    const auto        part = node ? bundle_parts.find(*node) : bundle_parts.end();
                    if (part == bundle_parts.end() || (path != "translation" && path != "rotation" && path != "scale")) {
                        continue;
                    }
                    const Path p = path == "translation" ? Path::Translation : (path == "rotation" ? Path::Rotation : Path::Scale);
                    theirs.emplace(std::pair(part->second, p), ReadSampler(document, animation.at("samplers").at(channel.at("sampler").get<std::size_t>()), p));
                }
            }
            const Json &samplers = Listed(*found->second, "samplers");
            bool        weights_said = false;
            for (const Json &channel : Listed(*found->second, "channels")) {
                const Json       &target = channel.value("target", Json::object());
                const std::string path = target.value("path", "");
                const auto        node = Index(target, "node");
                if (path == "weights") {
                    if (!weights_said) {
                        out.said.push_back(std::format("{}: its shape keys stay the game's", clip.exported));
                        weights_said = true;
                    }
                    continue;
                }
                const auto part = node ? pack_parts.find(*node) : pack_parts.end();
                if (part == pack_parts.end()) {
                    if (node && *node < pack_nodes.size() && unknown.insert(*node).second) {
                        out.said.push_back(std::format("{} isn't one of the model's frames: new bones come later",
                                                       pack_nodes[*node].value("name", std::format("node {}", *node))));
                    }
                    continue;
                }
                const auto sampler = Index(channel, "sampler");
                if (!sampler || *sampler >= samplers.size() || (path != "translation" && path != "rotation" && path != "scale")) {
                    throw Refused{std::format("{}: a channel isn't a sampler's translation, rotation or scale", clip.exported)};
                }
                const Path p = path == "translation" ? Path::Translation : (path == "rotation" ? Path::Rotation : Path::Scale);
                if (ours.contains({part->second, p})) {
                    continue; // glTF allows one channel a node and path: the first is read
                }
                Sampler read = ReadSampler(pack, samplers[*sampler], p);
                budget += read.values.size();
                if (budget > kMostValues) {
                    throw Refused{"its clips hold more keys than the game reads of a file"};
                }
                ours.emplace(std::pair(part->second, p), std::move(read));
            }

            // Each frame the pack's clip moves: kept where every channel of it is export-model's, rewritten otherwise.
            std::set<std::size_t> moved;
            for (const auto &[key, sampler] : ours) {
                moved.insert(key.first.frame);
            }
            for (const std::size_t f : moved) {
                const auto value = [&](bool helper, Path path, float time, bool from_pack) -> Value {
                    const Part part{f, helper};
                    if (from_pack) {
                        if (const auto it = ours.find({part, path}); it != ours.end()) {
                            return Sample(it->second, time, path == Path::Rotation);
                        }
                    }
                    if (const auto it = theirs.find({part, path}); it != theirs.end()) {
                        return Sample(it->second, time, path == Path::Rotation);
                    }
                    const std::size_t node = helper ? helper_of.at(f) : model.node_offset + f;
                    return Resting(nodes[node], path);
                };
                bool moves = false, turns = false; // translation differs; the basis does
                for (std::uint64_t t = clip.start; t <= clip.end && !(moves && turns); t++) {
                    if (shared.contains(t) && clip.end > clip.start) {
                        continue;
                    }
                    const float time = static_cast<float>(t - clip.start) / 30.0f;
                    for (const bool helper : {false, true}) {
                        if (helper && !helper_of.contains(f)) {
                            continue;
                        }
                        for (const Path path : {Path::Translation, Path::Rotation, Path::Scale}) {
                            if (helper && path == Path::Translation) {
                                continue;
                            }
                            if (!ours.contains({Part{f, helper}, path})) {
                                continue;
                            }
                            if (!Same(value(helper, path, time, true), value(helper, path, time, false), path)) {
                                (path == Path::Translation ? moves : turns) = true;
                            }
                        }
                    }
                }
                if (!moves && !turns) {
                    continue;
                }
                // A frame scaled at rest, with scale keys but no rotation keys, poses as its keys' scale on its resting basis: a rotation
                // list added for it would drop the resting scale from its other actions.
                const auto has_keys = [&](std::uint32_t type) {
                    const auto r = LastRow(rows, f, type);
                    return r && !rows[*r].keys.empty();
                };
                const Vector3 resting_scale = GameRotationAndScale(BasisOf(model.rest[f])).second;
                const bool    rest_scaled = std::ranges::any_of(resting_scale, [](float v) { return std::fabs(v - 1.0f) > 1e-5f; });
                if (turns && rest_scaled && has_keys(1) && !has_keys(0)) {
                    out.said.push_back(std::format("{}: {} is scaled at rest and its scale keys lean on it: its turn is left as the game's",
                                                   clip.exported, nodes[model.node_offset + f].value("name", std::format("frame {}", f))));
                    turns = false;
                    if (!moves) {
                        continue;
                    }
                }
                const bool lists = (!moves || LastRow(rows, f, 2)) && (!turns || LastRow(rows, f, 0));
                if (!lists && (!highest || f > *highest)) {
                    out.said.push_back(std::format("{}: {} isn't a frame the motion moves on every model it plays on: left as the game's", clip.exported,
                                                   nodes[model.node_offset + f].value("name", std::format("frame {}", f))));
                    continue;
                }
                // The pack's pose at every frame of the action, as the game's keys.
                std::vector<std::array<std::uint32_t, 8>> translations, rotations, scales;
                bool                                      scaled = false;
                bool                                      approximate = false;
                Value                                     previous{};
                for (std::uint64_t t = clip.start; t <= clip.end; t++) {
                    const float time = static_cast<float>(t - clip.start) / 30.0f;
                    if (moves) {
                        translations.push_back(KeyWords(t, value(false, Path::Translation, time, true)));
                    }
                    if (turns) {
                        const auto  basis_of = [&](bool helper) {
                            const Value q = value(helper, Path::Rotation, time, true);
                            const Value s = value(helper, Path::Scale, time, true);
                            return Product(RotationBasis({q[0], q[1], q[2], q[3]}), Diagonal({s[0], s[1], s[2]}));
                        };
                        const Basis basis = helper_of.contains(f) ? Product(basis_of(false), basis_of(true)) : basis_of(false);
                        auto [rotation, scale] = GameRotationAndScale(basis);
                        // A pose the game can't hold (shear, as turning a helped frame's own node makes) is the nearest it can.
                        const Value       g = rotation;
                        const Quaternion  q = StandardRotation({g[0], g[1], g[2], g[3]});
                        if (!approximate && Difference(basis, Product(Diagonal(scale), RotationBasis(q))) > 1e-3f) {
                            approximate = true;
                            out.said.push_back(std::format("{}: {} is posed as near as the game can (it scales after it turns, so it can't shear)",
                                                           clip.exported, nodes[model.node_offset + f].value("name", std::format("frame {}", f))));
                        }
                        // The same way round as the key before, as glTF's slerp and the game's both take the shorter way.
                        if (!rotations.empty() && rotation[0] * previous[0] + rotation[1] * previous[1] + rotation[2] * previous[2] + rotation[3] * previous[3] < 0) {
                            for (float &lane : rotation) {
                                lane = -lane;
                            }
                        }
                        previous = rotation;
                        rotations.push_back(KeyWords(t, rotation));
                        scales.push_back(KeyWords(t, {scale[0], scale[1], scale[2], 0}));
                        scaled = scaled || std::ranges::any_of(scale, [](float v) { return std::fabs(v - 1.0f) > 1e-5f; });
                    }
                }
                // The frame's resting rotation and scale, as the game poses a frame without keys.
                const auto [rest_rotation, rest_scale] = GameRotationAndScale(BasisOf(model.rest[f]));
                const bool had_rotation = has_keys(0);
                const auto splice = [&](std::uint32_t type, std::vector<std::array<std::uint32_t, 8>> keys, const Value &resting) {
                    if (const auto r = LastRow(rows, f, type); r && !rows[*r].keys.empty()) {
                        std::vector<std::array<std::uint32_t, 8>> &held = rows[*r].keys;
                        // The game's own value a frame either side of the action, where it has no key there, so the actions beside it
                        // (sharing its first or last frame) play as they did from the next frame on.
                        std::vector<MotionKey> game;
                        for (const auto &words : held) {
                            MotionKey key;
                            key.frame = words[0];
                            for (std::size_t lane = 0; lane < 4; lane++) {
                                const float v = std::bit_cast<float>(words[4 + lane]);
                                key.value[lane] = std::isfinite(v) ? v : 0.0f;
                            }
                            game.push_back(key);
                        }
                        std::vector<std::array<std::uint32_t, 8>> anchors;
                        for (const std::uint64_t frame : {clip.start > 0 ? clip.start - 1 : clip.end + 1, clip.end + 1}) {
                            const bool held_there = std::ranges::any_of(held, [&](const auto &key) { return key[0] == frame; });
                            if (held_there || game.empty() || std::ranges::any_of(anchors, [&](const auto &key) { return key[0] == frame; })) {
                                continue;
                            }
                            const std::vector<float> v = SampleTransform(game, type == 0, static_cast<float>(frame));
                            anchors.push_back(KeyWords(frame, type == 0 ? Value{v[3], -v[0], -v[1], -v[2]} : Value{v[0], v[1], v[2], 0}));
                        }
                        std::erase_if(held, [&](const auto &key) { return key[0] >= clip.start && key[0] <= clip.end; });
                        held.insert(held.end(), keys.begin(), keys.end());
                        held.insert(held.end(), anchors.begin(), anchors.end());
                        std::ranges::stable_sort(held, {}, [](const auto &key) { return key[0]; });
                        return;
                    }
                    // A frame and kind the motion hadn't (or a list without keys, which the game reads as none): resting either side of
                    // the action, so the others are as they were. A new list before every other, as a frame's vertex lists are read from
                    // the first of them on.
                    Row row{{static_cast<std::uint32_t>(f), 0, type, 0}, {}};
                    if (clip.start > 0) {
                        row.keys.push_back(KeyWords(clip.start - 1, resting));
                    }
                    row.keys.insert(row.keys.end(), keys.begin(), keys.end());
                    row.keys.push_back(KeyWords(clip.end + 1, resting));
                    if (const auto r = LastRow(rows, f, type)) {
                        rows[*r].keys = std::move(row.keys);
                    } else {
                        rows.insert(rows.begin(), std::move(row));
                    }
                };
                std::string what;
                if (moves) {
                    const std::array<float, 16> &m = model.rest[f];
                    splice(2, std::move(translations), {m[12], m[13], m[14], 0});
                    what += " translation";
                }
                if (turns) {
                    splice(0, std::move(rotations), rest_rotation);
                    what += " rotation";
                    // A rotation list replaces the resting basis, scale and all: a frame scaled at rest keeps its scale in a list of its own.
                    if (scaled || has_keys(1) || (!had_rotation && rest_scaled)) {
                        const Vector3 resting = had_rotation ? Vector3{1, 1, 1} : rest_scale;
                        splice(1, std::move(scales), {resting[0], resting[1], resting[2], 0});
                        what += " scale";
                    }
                }
                out.edited.push_back(std::format("{}: {}{}", clip.exported, nodes[model.node_offset + f].value("name", std::format("frame {}", f)), what));
                changed = true;
            }
        }
        if (changed) {
            out.words = Words(rows);
        }
    } catch (const Refused &refused) {
        out.words.reset();
        out.edited.clear();
        out.said.push_back(refused.what);
    } catch (const Json::exception &error) {
        out.words.reset();
        out.edited.clear();
        out.said.push_back(error.what());
    } catch (const Failure &failure) {
        out.words.reset();
        out.edited.clear();
        out.said.push_back(failure.what());
    }
    return out;
}

} // namespace noktus::convert
