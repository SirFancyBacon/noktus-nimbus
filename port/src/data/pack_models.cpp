#include "data/pack_models.hpp"

#include <cctype>
#include <cstdint>
#include <cstring>
#include <format>
#include <variant>
#include <mutex>
#include <print>
#include <span>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <filesystem>
#include <map>
#include <set>

#include <fastgltf/core.hpp>
#include <fastgltf/tools.hpp>
#include <nlohmann/json.hpp>
#include <simdjson.h>

#include "data/data_read.hpp"
#include "dcdata.hpp"
#include "ktx2.hpp"
#include "model_math.hpp"
#include "model_records.hpp"
#include "platform/datapacks.hpp"
#include "platform/png_image.hpp"
#include "platform/vfs.hpp"

namespace dc::data::pack_models {

namespace {

struct Known {
    std::string bundle;
    std::size_t scene = 0;
    std::string path; // where export-model writes it
};

struct State {
    std::uint64_t                                         data = ~0ull; // the generations read at
    std::uint64_t                                         packs = ~0ull;
    bool                                                  any = false;  // whether any pack holds a model
    bool                                                  indexed = false;
    std::unordered_map<std::string, std::vector<Known>>   models;       // by ModelKey: every model of those bytes, models.json's order
    std::unordered_map<std::string, std::string>          keys;         // by source, its path folded: its ModelKey
    std::map<std::string, std::shared_ptr<const Model>>   read;         // each pack model by its path and the frames it was read against
                                                                        // (one file may sit on different models), null for none or failing
};

std::mutex lock;
State      state;

// What the game has in memory may run past the MDS's own bytes; SceneExtent reads only as far as its frames and meshes say. A model whose
// last mesh's size word claims more than its file holds (the converter clamps such a key to the file) reads on past it here, and goes
// unknown: a pack's model for it is never found.
constexpr std::size_t kMostBytes = 64u << 20;

void Fresh() {
    const std::uint64_t data = DataReadGeneration();
    const std::uint64_t packs = platform::datapacks::Generation();
    if (state.data == data && state.packs == packs) {
        return;
    }
    state = State{};
    state.data = data;
    state.packs = packs;
    state.any = platform::datapacks::HoldsAny(".glb") || platform::datapacks::HoldsAny(".gltf");
}

void ReadIndex() {
    state.indexed = true;
    std::vector<std::uint8_t> bytes;
    if (!DataReadReadFile("models.json", bytes)) {
        return;
    }
    try {
        const nlohmann::json index = nlohmann::json::parse(bytes.begin(), bytes.end());
        for (const auto &[source, entry] : index.items()) {
            if (entry.is_object() && entry.value("kind", "") == "model" && entry.contains("model_key") && entry.contains("bundle") &&
                entry.contains("export")) {
                state.keys[dcdata::FoldPath(source)] = entry["model_key"].get<std::string>();
                state.models[entry["model_key"].get<std::string>()].push_back(
                    Known{entry["bundle"].get<std::string>(), entry.value("index", std::size_t{0}), entry["export"].get<std::string>()});
            }
        }
    } catch (const nlohmann::json::exception &error) {
        std::println(stderr, "pack models: models.json can't be read: {}", error.what());
    }
}

// A pack model's limits: a model the game draws a hundred of a frame can't be a film's.
constexpr std::size_t   kMostVertices = 1'000'000;
constexpr std::uint32_t kMostSide = 4096;

// A node's frame name: before any "__" codes, ASCII case aside. The converter's shear helper, which carries a frame's turn (and its mesh,
// skin and children) under the frame's node, is "<frame>.rotation" (model_clips.cpp): it stands for its frame.
std::string Stem(std::string_view name) {
    if (name.ends_with(".rotation")) {
        name.remove_suffix(std::string_view(".rotation").size());
    }
    std::string stem(name.substr(0, std::min(name.find("__"), name.size())));
    std::ranges::transform(stem, stem.begin(), [](unsigned char c) { return static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c); });
    return stem;
}

// What export-model writes in extras that a pack keeps: a material's frame codes, a picture's game texture; and what a pack says of its own.
struct Extras {
    std::map<std::size_t, std::string> codes;     // by material
    std::map<std::size_t, std::string> textures;  // by image
    std::set<std::size_t>              foliage;   // materials marked foliage (render/foliage.hpp)
    std::set<std::size_t>              game_rest; // nodes whose skinned mesh is bound at the game's rest (Mesh::game_rest)
};

void ReadExtras(simdjson::dom::object *extras, std::size_t object, fastgltf::Category category, void *user) {
    auto            &read = *static_cast<Extras *>(user);
    std::string_view value;
    bool leaves = false;
    if (category == fastgltf::Category::Materials && (*extras)["foliage"].get_bool().get(leaves) == simdjson::SUCCESS && leaves) {
        read.foliage.insert(object);
    }
    bool at_rest = false;
    if (category == fastgltf::Category::Nodes && (*extras)["game_rest"].get_bool().get(at_rest) == simdjson::SUCCESS && at_rest) {
        read.game_rest.insert(object);
    }
    if (category == fastgltf::Category::Materials && (*extras)["game_codes"].get_string().get(value) == simdjson::SUCCESS) {
        read.codes[object] = std::string(value);
    } else if (category == fastgltf::Category::Images && (*extras)["game_texture"].get_string().get(value) == simdjson::SUCCESS) {
        read.textures[object] = std::string(value);
    }
}

Matrix Columns(const fastgltf::math::fmat4x4 &m) {
    Matrix out{};
    for (std::size_t c = 0; c < 4; c++) {
        for (std::size_t r = 0; r < 4; r++) {
            out[c * 4 + r] = m[c][r];
        }
    }
    return out;
}

// An accessor's elements, if it holds what's asked: `components` of them a vertex.
template <class Element>
bool Elements(const fastgltf::Asset &asset, std::size_t accessor, fastgltf::AccessorType type, std::vector<Element> &out) {
    if (accessor >= asset.accessors.size() || asset.accessors[accessor].type != type) {
        return false;
    }
    out.resize(asset.accessors[accessor].count);
    fastgltf::iterateAccessorWithIndex<Element>(asset, asset.accessors[accessor], [&](Element value, std::size_t i) { out[i] = value; });
    return true;
}

std::optional<std::size_t> Attribute(const fastgltf::Primitive &primitive, std::string_view name) {
    const auto found = primitive.findAttribute(name);
    return found != primitive.attributes.end() ? std::optional(found->accessorIndex) : std::nullopt;
}

// The JSON of a .glb (its first chunk) or a .gltf (all of it).
std::string_view JsonOf(std::span<const std::uint8_t> file) {
    const auto word = [&](std::size_t at) {
        return static_cast<std::uint32_t>(file[at]) | static_cast<std::uint32_t>(file[at + 1]) << 8 | static_cast<std::uint32_t>(file[at + 2]) << 16 |
               static_cast<std::uint32_t>(file[at + 3]) << 24;
    };
    if (file.size() >= 20 && word(0) == 0x46546C67u) { // "glTF"
        const std::size_t length = word(12);
        if (word(16) != 0x4E4F534Au || length > file.size() - 20) { // "JSON"
            return {};
        }
        return {reinterpret_cast<const char *>(file.data() + 20), length};
    }
    return {reinterpret_cast<const char *>(file.data()), file.size()};
}

// What a pointer of KHR_animation_pointer's moves, where it's a material's light of its own: which material and what of it.
std::optional<std::pair<std::size_t, noktus::MapMotion::Moves>> GlowPointer(std::string_view pointer) {
    constexpr std::string_view kMaterials = "/materials/";
    if (!pointer.starts_with(kMaterials)) {
        return std::nullopt;
    }
    pointer.remove_prefix(kMaterials.size());
    std::size_t material = 0;
    const auto  [end, error] = std::from_chars(pointer.data(), pointer.data() + pointer.size(), material);
    if (error != std::errc{} || end == pointer.data()) {
        return std::nullopt;
    }
    const std::string_view rest = pointer.substr(static_cast<std::size_t>(end - pointer.data()));
    using Moves = noktus::MapMotion::Moves;
    static constexpr std::pair<std::string_view, Moves> kPaths[] = {
        {"/emissiveTexture/extensions/KHR_texture_transform/offset", Moves::Offset},
        {"/emissiveTexture/extensions/KHR_texture_transform/rotation", Moves::Rotation},
        {"/emissiveTexture/extensions/KHR_texture_transform/scale", Moves::Scale},
        {"/emissiveFactor", Moves::Colour},
        {"/extensions/KHR_materials_emissive_strength/emissiveStrength", Moves::Strength},
    };
    for (const auto &[path, moves] : kPaths) {
        if (rest == path) {
            return std::pair(material, moves);
        }
    }
    return std::nullopt;
}

// A float accessor's elements one after another, if it holds `size` floats an element (a scalar, two or three).
bool Floats(const fastgltf::Asset &asset, std::size_t accessor, std::size_t size, std::vector<float> &out) {
    if (accessor >= asset.accessors.size()) {
        return false;
    }
    const fastgltf::Accessor &read = asset.accessors[accessor];
    const fastgltf::AccessorType type = size == 1 ? fastgltf::AccessorType::Scalar : size == 2 ? fastgltf::AccessorType::Vec2 : fastgltf::AccessorType::Vec3;
    if (read.type != type || !read.bufferViewIndex) {
        return false;
    }
    out.resize(read.count * size);
    if (size == 1) {
        fastgltf::iterateAccessorWithIndex<float>(asset, read, [&](float value, std::size_t i) { out[i] = value; });
    } else if (size == 2) {
        fastgltf::iterateAccessorWithIndex<fastgltf::math::fvec2>(asset, read, [&](fastgltf::math::fvec2 value, std::size_t i) {
            out[i * 2] = value[0];
            out[i * 2 + 1] = value[1];
        });
    } else {
        fastgltf::iterateAccessorWithIndex<fastgltf::math::fvec3>(asset, read, [&](fastgltf::math::fvec3 value, std::size_t i) {
            for (std::size_t c = 0; c < 3; c++) {
                out[i * 3 + c] = value[c];
            }
        });
    }
    return std::ranges::all_of(out, [](float value) { return std::isfinite(value); });
}

// The tracks of the file's animations moving a material's light of its own (KHR_animation_pointer), each animation repeating after its last
// key. fastgltf reads no pointers, so they're read from the JSON; anything else an animation moves is the game's to move.
std::map<std::size_t, std::vector<noktus::MapMotion::Track>> GlowTracks(std::span<const std::uint8_t> file, const fastgltf::Asset &asset) {
    std::map<std::size_t, std::vector<noktus::MapMotion::Track>> tracks;
    const std::string_view text = JsonOf(file);
    if (text.find("KHR_animation_pointer") == std::string_view::npos) {
        return tracks;
    }
    const nlohmann::json json = nlohmann::json::parse(text.begin(), text.end(), nullptr, false);
    if (!json.is_object() || !json.contains("animations") || !json["animations"].is_array()) {
        return tracks;
    }
    for (const nlohmann::json &animation : json["animations"]) {
        if (!animation.is_object() || !animation.contains("channels") || !animation.contains("samplers") || !animation["channels"].is_array() ||
            !animation["samplers"].is_array()) {
            continue;
        }
        const nlohmann::json &samplers = animation["samplers"];
        std::vector<std::pair<std::size_t, noktus::MapMotion::Track>> found;
        float length = 0.0f;
        for (const nlohmann::json &sampler : samplers) {
            std::vector<float> times;
            if (sampler.is_object() && sampler.contains("input") && sampler["input"].is_number_unsigned() &&
                Floats(asset, sampler["input"].get<std::size_t>(), 1, times) && !times.empty()) {
                length = std::max(length, times.back());
            }
        }
        for (const nlohmann::json &channel : animation["channels"]) {
            const nlohmann::json *pointer = nullptr;
            if (channel.is_object() && channel.contains("target") && channel["target"].is_object()) {
                const nlohmann::json &target = channel["target"];
                if (target.contains("path") && target["path"].is_string() && target["path"].get_ref<const std::string &>() == "pointer" &&
                    target.contains("extensions") && target["extensions"].is_object() &&
                    target["extensions"].contains("KHR_animation_pointer") && target["extensions"]["KHR_animation_pointer"].is_object()) {
                    const nlohmann::json &extension = target["extensions"]["KHR_animation_pointer"];
                    pointer = extension.contains("pointer") && extension["pointer"].is_string() ? &extension["pointer"] : nullptr;
                }
            }
            const auto moves = pointer != nullptr ? GlowPointer(pointer->get_ref<const std::string &>()) : std::nullopt;
            if (!moves || moves->first >= asset.materials.size() || !channel.contains("sampler") || !channel["sampler"].is_number_unsigned() ||
                channel["sampler"].get<std::size_t>() >= samplers.size()) {
                continue;
            }
            const nlohmann::json &sampler = samplers[channel["sampler"].get<std::size_t>()];
            if (!sampler.is_object() || !sampler.contains("input") || !sampler.contains("output") || !sampler["input"].is_number_unsigned() ||
                !sampler["output"].is_number_unsigned()) {
                continue;
            }
            noktus::MapMotion::Track track;
            track.moves = moves->second;
            const std::string between =
                sampler.contains("interpolation") && sampler["interpolation"].is_string() ? sampler["interpolation"].get<std::string>() : "LINEAR";
            track.between = between == "STEP"          ? noktus::MapMotion::Between::Step
                            : between == "CUBICSPLINE" ? noktus::MapMotion::Between::CubicSpline
                                                       : noktus::MapMotion::Between::Linear;
            const std::size_t size = noktus::MapMotion::SizeOf(track.moves);
            if (!Floats(asset, sampler["input"].get<std::size_t>(), 1, track.times) || track.times.empty() ||
                !std::ranges::is_sorted(track.times) || !Floats(asset, sampler["output"].get<std::size_t>(), size, track.values) ||
                track.values.size() != track.times.size() * size * (track.between == noktus::MapMotion::Between::CubicSpline ? 3 : 1)) {
                continue;
            }
            found.emplace_back(moves->first, std::move(track));
        }
        for (auto &[material, track] : found) {
            track.length = length;
            tracks[material].push_back(std::move(track));
        }
    }
    return tracks;
}

} // namespace

std::shared_ptr<const Model> Read(std::span<const std::uint8_t> file, std::string_view path, std::span<const std::string> frames,
                                  const Neighbour &neighbour, std::string &why) {
    auto input = fastgltf::GltfDataBuffer::FromBytes(reinterpret_cast<const std::byte *>(file.data()), file.size());
    if (input.error() != fastgltf::Error::None) {
        why = "it can't be read";
        return nullptr;
    }
    Extras           extras;
    fastgltf::Parser parser(fastgltf::Extensions::KHR_materials_unlit | fastgltf::Extensions::KHR_materials_emissive_strength |
                            fastgltf::Extensions::KHR_texture_transform);
    parser.setExtrasParseCallback(ReadExtras);
    parser.setUserPointer(&extras);
    auto parsed = parser.loadGltf(input.get(), {}, fastgltf::Options::None, fastgltf::Category::All & ~fastgltf::Category::Animations);
    if (parsed.error() != fastgltf::Error::None) {
        why = std::string("it isn't glTF it can read: ") + std::string(fastgltf::getErrorMessage(parsed.error()));
        return nullptr;
    }
    fastgltf::Asset &asset = parsed.get();
    const std::string folder(path.substr(0, path.rfind('/') + 1));
    const auto        beside = [&](const fastgltf::URI &uri, std::vector<std::uint8_t> &bytes) {
        if (!uri.isLocalPath()) {
            return false;
        }
        const std::string at = std::filesystem::path(folder + std::string(uri.path())).lexically_normal().generic_string();
        return !at.starts_with("..") && neighbour(at, bytes);
    };
    // A .gltf's buffers lie beside it in the pack.
    for (fastgltf::Buffer &buffer : asset.buffers) {
        if (const auto *uri = std::get_if<fastgltf::sources::URI>(&buffer.data)) {
            std::vector<std::uint8_t> bytes;
            if (!beside(uri->uri, bytes) || bytes.size() < uri->fileByteOffset + buffer.byteLength) {
                why = std::format("its buffer {} can't be read", std::string(uri->uri.path()));
                return nullptr;
            }
            fastgltf::sources::Vector loaded;
            loaded.bytes.resize(buffer.byteLength);
            std::memcpy(loaded.bytes.data(), bytes.data() + uri->fileByteOffset, buffer.byteLength);
            buffer.data = std::move(loaded);
        }
        if (!std::holds_alternative<fastgltf::sources::Array>(buffer.data) && !std::holds_alternative<fastgltf::sources::Vector>(buffer.data) &&
            !std::holds_alternative<fastgltf::sources::ByteView>(buffer.data)) {
            why = "a buffer has no data";
            return nullptr;
        }
    }
    if (const fastgltf::Error invalid = fastgltf::validate(asset); invalid != fastgltf::Error::None) {
        why = std::string("it isn't valid glTF: ") + std::string(fastgltf::getErrorMessage(invalid));
        return nullptr;
    }

    auto model = std::make_shared<Model>();
    model->file = std::string(path);
    // The frames of each name, in the model's order. A name can be two frames' (the Tall Hammer's w10 is its own parent's name), the outer
    // first, as the game lists a frame before its children.
    std::map<std::string, std::vector<std::size_t>> frames_named;
    for (std::size_t f = 0; f < frames.size(); f++) {
        // The game never places a func_ object (LoadMDSFile skips it): no mesh can stand there.
        if (!std::string_view(frames[f]).starts_with("func_")) {
            frames_named[Stem(frames[f])].push_back(f);
        }
    }
    model->nodes.resize(asset.nodes.size());
    // Each node's name as written, but for Blender's ".001": Blender keeps no two objects of one name, so the second w10 is w10.001 (and
    // a second shear helper w10.rotation.001). A name ending so is read without it where that is a frame's and the whole isn't.
    std::vector<std::string> written(asset.nodes.size());
    for (std::size_t n = 0; n < asset.nodes.size(); n++) {
        written[n] = std::string(asset.nodes[n].name);
        const std::size_t dot = written[n].rfind('.');
        if (dot != std::string::npos && written[n].size() - dot == 4 &&
            std::all_of(written[n].begin() + static_cast<std::ptrdiff_t>(dot) + 1, written[n].end(), [](char c) { return c >= '0' && c <= '9'; }) &&
            !frames_named.contains(Stem(written[n])) && frames_named.contains(Stem(std::string_view(written[n]).substr(0, dot)))) {
            written[n].resize(dot);
        }
    }
    for (std::size_t n = 0; n < asset.nodes.size(); n++) {
        Node &node = model->nodes[n];
        node.name = Stem(written[n]);
        node.local = Columns(fastgltf::getLocalTransformMatrix(asset.nodes[n]));
        for (const std::size_t child : asset.nodes[n].children) {
            if (child < model->nodes.size()) {
                model->nodes[child].parent = static_cast<int>(n);
            }
        }
    }
    // Nodes of a name take that name's frames outer to inner: by how deep each lies, then in the file's order. One more than there are
    // frames of its name takes the outermost.
    std::map<std::string, std::vector<std::size_t>> nodes_named;
    std::vector<std::size_t>                         depth(model->nodes.size(), 0);
    for (std::size_t n = 0; n < model->nodes.size(); n++) {
        for (int above = model->nodes[n].parent; above >= 0 && depth[n] < model->nodes.size(); above = model->nodes[static_cast<std::size_t>(above)].parent) {
            depth[n]++;
        }
        if (frames_named.contains(model->nodes[n].name) && !std::string_view(written[n]).ends_with(".rotation")) {
            nodes_named[model->nodes[n].name].push_back(n);
        }
    }
    for (auto &[name, nodes] : nodes_named) {
        std::ranges::stable_sort(nodes, [&](std::size_t a, std::size_t b) { return depth[a] < depth[b]; });
        const std::vector<std::size_t> &named = frames_named.at(name);
        for (std::size_t k = 0; k < nodes.size(); k++) {
            model->nodes[nodes[k]].frame = named[k < named.size() ? k : 0];
        }
    }
    // A shear helper stands for the frame of the node of its name it lies under (or the outermost of its name).
    for (std::size_t n = 0; n < model->nodes.size(); n++) {
        Node &node = model->nodes[n];
        if (!std::string_view(written[n]).ends_with(".rotation") || !frames_named.contains(node.name)) {
            continue;
        }
        node.frame = frames_named.at(node.name).front();
        for (int above = node.parent; above >= 0; above = model->nodes[static_cast<std::size_t>(above)].parent) {
            if (model->nodes[static_cast<std::size_t>(above)].name == node.name && model->nodes[static_cast<std::size_t>(above)].frame) {
                node.frame = model->nodes[static_cast<std::size_t>(above)].frame;
                break;
            }
        }
    }
    for (const fastgltf::Skin &skin : asset.skins) {
        Skin read;
        for (const std::size_t joint : skin.joints) {
            if (!model->nodes[joint].frame) {
                why = std::format("its joint {} is no frame of the model", std::string_view(asset.nodes[joint].name));
                return nullptr;
            }
            read.frames.push_back(*model->nodes[joint].frame);
        }
        std::vector<fastgltf::math::fmat4x4> binds;
        if (skin.inverseBindMatrices && !Elements(asset, *skin.inverseBindMatrices, fastgltf::AccessorType::Mat4, binds)) {
            why = "a skin's inverse binds can't be read";
            return nullptr;
        }
        binds.resize(skin.joints.size(), fastgltf::math::fmat4x4());
        for (const auto &bind : binds) {
            read.inverse_binds.push_back(Columns(bind));
        }
        model->skins.push_back(std::move(read));
    }

    std::size_t vertices = 0;
    for (std::size_t n = 0; n < asset.nodes.size(); n++) {
        if (!asset.nodes[n].meshIndex) {
            continue;
        }
        Mesh mesh{.node = n,
                  .skin = asset.nodes[n].skinIndex ? std::optional<std::size_t>(*asset.nodes[n].skinIndex) : std::nullopt,
                  .primitives = {},
                  .game_rest = asset.nodes[n].skinIndex.has_value() && extras.game_rest.contains(n)};
        for (const fastgltf::Primitive &primitive : asset.meshes[*asset.nodes[n].meshIndex].primitives) {
            if (primitive.type != fastgltf::PrimitiveType::Triangles) {
                why = "a primitive isn't triangles";
                return nullptr;
            }
            Primitive read;
            std::vector<fastgltf::math::fvec3> positions;
            std::vector<fastgltf::math::fvec3> normals;
            const auto position = Attribute(primitive, "POSITION");
            const auto normal = Attribute(primitive, "NORMAL");
            if (!position || !Elements(asset, *position, fastgltf::AccessorType::Vec3, positions)) {
                why = "a primitive has no positions";
                return nullptr;
            }
            if (!normal || !Elements(asset, *normal, fastgltf::AccessorType::Vec3, normals) || normals.size() != positions.size()) {
                why = "a primitive has no normals";
                return nullptr;
            }
            const std::size_t count = positions.size();
            vertices += count;
            if (vertices > kMostVertices) {
                why = std::format("it has more than {} vertices", kMostVertices);
                return nullptr;
            }
            for (std::size_t v = 0; v < count; v++) {
                read.positions.push_back({positions[v][0], positions[v][1], positions[v][2]});
                read.normals.push_back({normals[v][0], normals[v][1], normals[v][2]});
            }
            std::vector<fastgltf::math::fvec2> uvs;
            if (const auto uv = Attribute(primitive, "TEXCOORD_0"); uv && Elements(asset, *uv, fastgltf::AccessorType::Vec2, uvs) && uvs.size() == count) {
                for (const auto &t : uvs) {
                    read.uvs.push_back({t[0], t[1]});
                }
            } else {
                read.uvs.assign(count, {0.0f, 0.0f});
            }
            if (const auto colour = Attribute(primitive, "COLOR_0")) {
                std::vector<fastgltf::math::fvec4> rgba;
                std::vector<fastgltf::math::fvec3> rgb;
                if (Elements(asset, *colour, fastgltf::AccessorType::Vec4, rgba) && rgba.size() == count) {
                    for (const auto &c : rgba) {
                        read.colours.push_back({c[0], c[1], c[2], c[3]});
                    }
                } else if (Elements(asset, *colour, fastgltf::AccessorType::Vec3, rgb) && rgb.size() == count) {
                    for (const auto &c : rgb) {
                        read.colours.push_back({c[0], c[1], c[2], 1.0f});
                    }
                }
            }
            if (const auto occlusion = Attribute(primitive, "_OCCLUSION")) {
                std::vector<float> values;
                if (Elements(asset, *occlusion, fastgltf::AccessorType::Scalar, values) && values.size() == count) {
                    read.occlusion = std::move(values);
                }
            }
            if (mesh.skin) {
                read.joints.assign(count, {});
                read.weights.assign(count, {});
                for (std::size_t set = 0; set < 2; set++) {
                    const auto joints = Attribute(primitive, std::format("JOINTS_{}", set));
                    const auto weights = Attribute(primitive, std::format("WEIGHTS_{}", set));
                    if (!joints || !weights) {
                        continue;
                    }
                    std::vector<fastgltf::math::vec<std::uint16_t, 4>> j;
                    std::vector<fastgltf::math::fvec4>                 w;
                    if (!Elements(asset, *joints, fastgltf::AccessorType::Vec4, j) || !Elements(asset, *weights, fastgltf::AccessorType::Vec4, w) ||
                        j.size() != count || w.size() != count) {
                        why = "a primitive's joints or weights can't be read";
                        return nullptr;
                    }
                    for (std::size_t v = 0; v < count; v++) {
                        for (std::size_t k = 0; k < 4; k++) {
                            if (w[v][k] > 0.0f && j[v][k] >= model->skins[*mesh.skin].frames.size()) {
                                why = "a vertex names a joint its skin hasn't";
                                return nullptr;
                            }
                            read.joints[v][set * 4 + k] = j[v][k];
                            read.weights[v][set * 4 + k] = w[v][k];
                        }
                    }
                }
                if (Attribute(primitive, "JOINTS_2")) {
                    why = "a vertex has more than 8 joints";
                    return nullptr;
                }
            }
            if (primitive.indicesAccessor) {
                std::vector<std::uint32_t> indices;
                if (!Elements(asset, *primitive.indicesAccessor, fastgltf::AccessorType::Scalar, indices)) {
                    why = "a primitive's triangles can't be read";
                    return nullptr;
                }
                read.indices = std::move(indices);
            } else {
                read.indices.resize(count);
                for (std::size_t v = 0; v < count; v++) {
                    read.indices[v] = static_cast<std::uint32_t>(v);
                }
            }
            if (read.indices.size() % 3 != 0 || std::ranges::any_of(read.indices, [&](std::uint32_t i) { return i >= count; })) {
                why = "a primitive's triangles name vertices it hasn't";
                return nullptr;
            }
            read.material = primitive.materialIndex ? std::optional<std::size_t>(*primitive.materialIndex) : std::nullopt;
            mesh.primitives.push_back(std::move(read));
        }
        model->meshes.push_back(std::move(mesh));
    }

    for (std::size_t i = 0; i < asset.images.size(); i++) {
        Picture picture;
        if (const auto game = extras.textures.find(i); game != extras.textures.end()) {
            picture.game_texture = game->second;
            model->pictures.push_back(std::move(picture));
            continue;
        }
        std::vector<std::uint8_t> bytes;
        const bool                found = std::visit(fastgltf::visitor{
                                          [&](const fastgltf::sources::BufferView &view) {
                                              const auto data = fastgltf::DefaultBufferDataAdapter{}(asset, view.bufferViewIndex);
                                              bytes.assign(reinterpret_cast<const std::uint8_t *>(data.data()),
                                                           reinterpret_cast<const std::uint8_t *>(data.data()) + data.size());
                                              return true;
                                          },
                                          [&](const fastgltf::sources::URI &uri) {
                                              if (uri.uri.isLocalPath()) {
                                                  picture.path = std::filesystem::path(folder + std::string(uri.uri.path())).lexically_normal().generic_string();
                                              }
                                              // As the data holds the game's own pictures, one named as a PNG may be held as the KTX2 of its name,
                                              // read faster, and one named as a KTX2 as its PNG; the KTX2 first where the pack has both, as
                                              // PackPicture finds the maps drawn by this path, so the picture and its maps are one form.
                                              const auto ends = [&](std::string_view suffix) {
                                                  return picture.path.size() >= suffix.size() &&
                                                         std::ranges::equal(std::string_view(picture.path).substr(picture.path.size() - suffix.size()), suffix,
                                                                            [](char a, char b) { return std::tolower(static_cast<unsigned char>(a)) == b; });
                                              };
                                              if (!picture.path.empty() && !picture.path.starts_with("..")) {
                                                  for (const std::string_view suffix : {".png", ".ktx2"}) {
                                                      if (ends(suffix)) {
                                                          const std::string base = picture.path.substr(0, picture.path.size() - suffix.size());
                                                          return neighbour(base + ".ktx2", bytes) || neighbour(base + ".png", bytes);
                                                      }
                                                  }
                                              }
                                              return beside(uri.uri, bytes);
                                          },
                                          [&](const fastgltf::sources::Array &array) {
                                              bytes.assign(reinterpret_cast<const std::uint8_t *>(array.bytes.data()),
                                                           reinterpret_cast<const std::uint8_t *>(array.bytes.data()) + array.bytes.size());
                                              return true;
                                          },
                                          [&](const fastgltf::sources::Vector &vector) {
                                              bytes.assign(reinterpret_cast<const std::uint8_t *>(vector.bytes.data()),
                                                           reinterpret_cast<const std::uint8_t *>(vector.bytes.data()) + vector.bytes.size());
                                              return true;
                                          },
                                          [](const auto &) { return false; },
                                      },
                                                     asset.images[i].data);
        int width = 0;
        int height = 0;
        std::uint32_t                          block_format = 0;
        std::vector<std::vector<std::uint8_t>> block_levels;
        std::uint32_t                          block_width = 0;
        std::uint32_t                          block_height = 0;
        std::string                            block_why;
        if (found && dcdata::ktx2::IsKtx2(bytes) &&
            dcdata::ktx2::DecodeBlockLevels(bytes, block_width, block_height, block_format, block_levels, &block_why) &&
            (block_format == dcdata::ktx2::kBc7Unorm || block_format == dcdata::ktx2::kBc5Unorm)) {
            // Compressed for the GPU (noktus-convert compress-pack): held as it is, every level.
            auto held = std::make_shared<render::BlockPicture>();
            held->format = block_format == dcdata::ktx2::kBc7Unorm ? render::BlockPicture::Format::Bc7 : render::BlockPicture::Format::Bc5;
            held->width = block_width;
            held->height = block_height;
            held->levels = std::move(block_levels);
            picture.blocks = std::move(held);
            width = static_cast<int>(block_width);
            height = static_cast<int>(block_height);
        } else if (const std::uint32_t format = found && dcdata::ktx2::IsKtx2(bytes) && bytes.size() >= 16 ? dcdata::ktx2::detail::Get32(bytes, 12) : 0;
                   format >= 131 && format <= 146) { // VK_FORMAT_BC1_RGB_UNORM_BLOCK to VK_FORMAT_BC7_SRGB_BLOCK
            // Blocks a model's picture can't be, or BC7 or BC5 the blocks' reader refused: said so, not as the RGBA8 reader would (docs/
            // MODEL_FRAMEWORK.md, "Compressed pictures: the format").
            if (format == dcdata::ktx2::kBc7Unorm || format == dcdata::ktx2::kBc5Unorm) {
                why = std::format("its picture {} can't be read: {}", i, block_why);
            } else {
                constexpr std::array<std::string_view, 16> kNames = {"BC1",  "BC1 sRGB", "BC1",       "BC1 sRGB", "BC2",  "BC2 sRGB", "BC3",       "BC3 sRGB",
                                                                     "BC4",  "BC4 SNORM", "BC5",       "BC5 SNORM", "BC6H", "BC6H",     "BC7", "BC7 sRGB"};
                why = std::format("its picture {} is a KTX2 of {} blocks (a model's picture is BC7 or BC5, UNORM)", i, kNames[format - 131]);
            }
            return nullptr;
        } else if (found && dcdata::ktx2::IsKtx2(bytes)) {
            std::uint32_t ktx2_width = 0;
            std::uint32_t ktx2_height = 0;
            std::string   ktx2_why;
            if (!dcdata::ktx2::Decode(bytes, ktx2_width, ktx2_height, picture.rgba, &ktx2_why)) {
                why = std::format("its picture {} can't be read: {}", i, ktx2_why);
                return nullptr;
            }
            width = static_cast<int>(ktx2_width);
            height = static_cast<int>(ktx2_height);
        } else if (!found || !platform::PngDecodeRgba(bytes, width, height, picture.rgba) || width <= 0 || height <= 0) {
            why = std::format("its picture {} can't be read (a PNG, a KTX2 of RGBA8, or one of BC7 or BC5 blocks)", i);
            return nullptr;
        }
        if (static_cast<std::uint32_t>(width) > kMostSide || static_cast<std::uint32_t>(height) > kMostSide) {
            why = std::format("its picture {} is larger than {} a side", i, kMostSide);
            return nullptr;
        }
        picture.width = static_cast<std::uint32_t>(width);
        picture.height = static_cast<std::uint32_t>(height);
        model->pictures.push_back(std::move(picture));
    }

    std::map<std::size_t, std::vector<noktus::MapMotion::Track>> glow_tracks = GlowTracks(file, asset);
    for (std::size_t m = 0; m < asset.materials.size(); m++) {
        const fastgltf::Material &material = asset.materials[m];
        const model_meshes::AlphaMode mode = material.alphaMode == fastgltf::AlphaMode::Opaque ? model_meshes::AlphaMode::Opaque
                                             : material.alphaMode == fastgltf::AlphaMode::Mask ? model_meshes::AlphaMode::Mask
                                                                                               : model_meshes::AlphaMode::Blend;
        // A glow an animation of the file lights from dark (its factor or strength 0 at rest) glows too.
        const bool animated = glow_tracks.contains(m);
        const bool lit_at_rest = material.emissiveFactor.x() > 0.0f || material.emissiveFactor.y() > 0.0f || material.emissiveFactor.z() > 0.0f;
        const bool emissive = material.emissiveTexture.has_value() || lit_at_rest;
        Material   read;
        read.blended = mode == model_meshes::AlphaMode::Blend;
        const auto image_of = [&](std::size_t texture) { return texture < asset.textures.size() ? asset.textures[texture].imageIndex : fastgltf::Optional<std::size_t>{}; };
        // A surface that glows with its own picture is a light, as the game's lamps are (and as export-model writes them, one without a picture by its
        // factor alone); a map of its own, or a colour over a picture, is light added to it. Over a picture that's the game's texture, which takes no
        // maps of the model's, it stays a light.
        const bool with_picture = material.pbrData.baseColorTexture.has_value();
        const auto base = with_picture ? image_of(material.pbrData.baseColorTexture->textureIndex) : fastgltf::Optional<std::size_t>{};
        const bool games_texture = base && *base < model->pictures.size() && model->pictures[*base].game_texture;
        const bool own_picture = with_picture && material.emissiveTexture && image_of(material.emissiveTexture->textureIndex) == base;
        // An animation of its glow makes it glow, never a light: that's what it is at rest (over the game's texture it's neither).
        read.glows = (emissive || animated) && !games_texture && !own_picture && (with_picture || material.emissiveTexture) && (lit_at_rest || animated);
        read.look = model_meshes::StandardLook(mode, material.alphaCutoff, material.doubleSided, material.unlit, emissive && !read.glows);
        if (const auto codes = extras.codes.find(m); codes != extras.codes.end()) {
            read.look = model_meshes::CodedLook(read.look, codes->second);
        }
        read.look.coded = false; // a pack's model is drawn as its own materials say
        read.look.foliage = extras.foliage.contains(m);
        const auto &factor = material.pbrData.baseColorFactor;
        read.colour = {factor[0], factor[1], factor[2], factor[3]};
        const auto picture_of = [&](std::size_t index) -> std::optional<std::size_t> {
            if (index >= asset.textures.size() || !asset.textures[index].imageIndex || *asset.textures[index].imageIndex >= model->pictures.size()) {
                return std::nullopt;
            }
            return *asset.textures[index].imageIndex;
        };
        if (material.pbrData.baseColorTexture) {
            read.picture = picture_of(material.pbrData.baseColorTexture->textureIndex);
        }
        if (material.normalTexture) {
            read.normal = picture_of(material.normalTexture->textureIndex);
            read.normal_scale = static_cast<float>(material.normalTexture->scale);
        }
        if (material.occlusionTexture) {
            read.occlusion = picture_of(material.occlusionTexture->textureIndex);
        }
        if (material.pbrData.metallicRoughnessTexture) {
            read.roughness = picture_of(material.pbrData.metallicRoughnessTexture->textureIndex);
        }
        read.roughness_factor = static_cast<float>(material.pbrData.roughnessFactor);
        read.metal_factor = static_cast<float>(material.pbrData.metallicFactor);
        if (read.glows) {
            if (material.emissiveTexture) {
                read.emissive = picture_of(material.emissiveTexture->textureIndex);
            }
            for (std::size_t c = 0; c < 3; c++) {
                read.emissive_colour[c] = static_cast<float>(material.emissiveFactor[c]) * static_cast<float>(material.emissiveStrength);
            }
            // Its map where its transform puts it, and moving where an animation moves it or its colour.
            const fastgltf::TextureTransform *transform = material.emissiveTexture ? material.emissiveTexture->transform.get() : nullptr;
            const auto                        tracks = glow_tracks.find(m);
            if (transform != nullptr || tracks != glow_tracks.end()) {
                auto motion = std::make_shared<noktus::MapMotion>();
                if (transform != nullptr) {
                    motion->offset = {static_cast<float>(transform->uvOffset[0]), static_cast<float>(transform->uvOffset[1])};
                    motion->rotation = static_cast<float>(transform->rotation);
                    motion->scale = {static_cast<float>(transform->uvScale[0]), static_cast<float>(transform->uvScale[1])};
                }
                motion->colour = {static_cast<float>(material.emissiveFactor[0]), static_cast<float>(material.emissiveFactor[1]),
                                  static_cast<float>(material.emissiveFactor[2])};
                motion->strength = static_cast<float>(material.emissiveStrength);
                if (tracks != glow_tracks.end()) {
                    motion->tracks = std::move(tracks->second);
                }
                read.emissive_motion = std::move(motion);
            }
        }
        model->materials.push_back(std::move(read));
    }
    return model;
}

namespace {

std::shared_ptr<const Model> FindUnlocked(const Identity &identity, std::span<const std::string> frames) {
    // Its nodes' frames are indices into these frames: the same file read against another model's frames is another entry.
    std::string key = identity.file.empty() ? identity.path : identity.file;
    for (const std::string &frame : frames) {
        key += '\n';
        key += frame;
    }
    if (const auto known = state.read.find(key); known != state.read.end()) {
        return known->second;
    }
    std::vector<std::string> alternatives;
    if (!identity.file.empty()) {
        alternatives.push_back(identity.file);
    }
    for (const std::string &path : identity.paths) {
        if (!identity.file.empty()) {
            break;
        }
        alternatives.push_back(path + ".glb");
        alternatives.push_back(path + ".gltf");
    }
    std::shared_ptr<const Model> model;
    if (const vfs::Ref ref = platform::datapacks::FindFirst(alternatives)) {
        std::vector<std::uint8_t> bytes;
        std::string               why;
        const std::string         name = ref.Name();
        // A .gltf's buffers and pictures from its own pack, never another's at the same path.
        const Neighbour neighbour = [&ref](std::string_view at, std::vector<std::uint8_t> &out) {
            for (const vfs::Ref &file : platform::datapacks::Find(at)) {
                if (file.mount() == ref.mount()) {
                    return vfs::Read(file, out);
                }
            }
            return false;
        };
        if (!vfs::Read(ref, bytes)) {
            why = "it can't be read";
        } else {
            model = Read(bytes, name, frames, neighbour, why);
        }
        if (!model) {
            std::println(stderr, "datapacks: {}: a model the game can't use, so it draws its own: {}", ref.Display(), why);
        }
    }
    return state.read[key] = model;
}

} // namespace

std::vector<bool> NamedFrames(const Model &model, std::size_t frames) {
    std::vector<bool> named(frames, false);
    for (const Node &node : model.nodes) {
        if (node.frame && *node.frame < frames) {
            named[*node.frame] = true;
        }
    }
    return named;
}

std::shared_ptr<const Model> Find(const Identity &identity, std::span<const std::string> frames) {
    const std::scoped_lock guard(lock);
    Fresh();
    if (!state.any) {
        return nullptr;
    }
    return FindUnlocked(identity, frames);
}

std::vector<Packed> PackedModels() {
    const std::scoped_lock guard(lock);
    Fresh();
    std::vector<Packed> out;
    if (!state.any) {
        return out;
    }
    if (!state.indexed) {
        ReadIndex();
    }
    // As FindUnlocked looks for each: the first model's path first, then the others of the same bytes.
    for (const auto &[key, models] : state.models) {
        std::vector<std::string> alternatives;
        for (const Known &model : models) {
            alternatives.push_back(model.path + ".glb");
            alternatives.push_back(model.path + ".gltf");
        }
        if (const vfs::Ref file = platform::datapacks::FindFirst(alternatives)) {
            for (const Known &model : models) {
                out.push_back({model.bundle, model.scene, file, key});
            }
        }
    }
    return out;
}

std::optional<std::string> KeyOf(std::string_view source) {
    const std::scoped_lock guard(lock);
    Fresh();
    if (!state.any) {
        return std::nullopt;
    }
    if (!state.indexed) {
        ReadIndex();
    }
    const auto found = state.keys.find(dcdata::FoldPath(source));
    return found == state.keys.end() ? std::nullopt : std::optional(found->second);
}

Matrix Multiply(const Matrix &a, const Matrix &b) {
    return noktus::convert::Multiply(a, b);
}

std::optional<Matrix> Inverse(const Matrix &m) {
    return noktus::convert::Inverse(m);
}

namespace {

// Every model of a key's bytes, the first models.json lists as its own. The lock held.
std::optional<Identity> IdentityOf(const std::string &key) {
    const auto known = state.models.find(key);
    if (known == state.models.end()) {
        return std::nullopt;
    }
    const Known &first = known->second.front();
    Identity     identity{first.bundle, first.scene, first.path, {}};
    for (const Known &model : known->second) {
        identity.paths.push_back(model.path);
    }
    return identity;
}

} // namespace

std::optional<Identity> Identify(const void *mds, std::size_t size, bool always) {
    if (mds == nullptr) {
        return std::nullopt;
    }
    const std::scoped_lock guard(lock);
    Fresh();
    if (!state.any && !always) {
        return std::nullopt;
    }
    if (!state.indexed) {
        ReadIndex();
    }
    const std::optional<std::string> key = noktus::convert::ModelKey(std::span(static_cast<const unsigned char *>(mds), size != 0 ? size : kMostBytes));
    return key ? IdentityOf(*key) : std::nullopt;
}

std::optional<Identity> IdentifyNamed(std::string_view alias, bool always) {
    const std::scoped_lock guard(lock);
    Fresh();
    if (!state.any && !always) {
        return std::nullopt;
    }
    if (!state.indexed) {
        ReadIndex();
    }
    const auto key = state.keys.find(dcdata::FoldPath(alias));
    return key != state.keys.end() ? IdentityOf(key->second) : std::nullopt;
}

void Reset() {
    const std::scoped_lock guard(lock);
    state = State{};
}

namespace {

// The custom item model the loads in progress take (ItemModel), on this thread: the game loads on one.
thread_local std::vector<std::string> item_models;

} // namespace

ItemModel::ItemModel(std::string path) {
    item_models.push_back(std::move(path));
}

ItemModel::~ItemModel() {
    item_models.pop_back();
}

std::optional<Identity> ScopedItemModel() {
    if (item_models.empty() || item_models.back().empty()) {
        return std::nullopt;
    }
    std::string path = item_models.back();
    for (const std::string_view extension : {".glb", ".gltf"}) {
        if (vfs::FoldKey(path).ends_with(extension)) {
            path.resize(path.size() - extension.size());
        }
    }
    return Identity{.path = path, .paths = {path}, .file = item_models.back()};
}

} // namespace dc::data::pack_models
