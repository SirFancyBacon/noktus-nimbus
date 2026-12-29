#include "pack_model_draw.hpp"
#include "visual_finish.hpp"

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <cmath>
#include <cstring>
#include <format>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <print>
#include <set>
#include <string>
#include <span>
#include <string_view>
#include <utility>

#include "framevu1.hpp"
#include "render/draw3d.hpp"
#include "render/renderer_calls.hpp"
#include "render/texture_registry.hpp"
#include "render/types.hpp"
#include "renderinfo.hpp"
#include "texture.hpp"

namespace dc::game::pack_model_draw {

using render::PortDecodedTexture;
using render::PortReleaseKey;
using render::PortTextureOwner;
using render::PortCreateTexture;

namespace {

using data::pack_models::Matrix;
using data::pack_models::Model;

constexpr Matrix kIdentity = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};

// Set as the game exits: the visuals holding what's made here outlive the texture registry and the renderer then, so nothing is let go.
std::atomic<bool> g_exiting = false;

// DC_PACK_MODELS_TRACE=1: which frames draw which of a pack's meshes, and each frame's first draw.
bool Tracing() {
    static const bool tracing = [] {
        const char *value = std::getenv("DC_PACK_MODELS_TRACE");
        return value != nullptr && std::string_view(value) == "1";
    }();
    return tracing;
}

// The pack's own pictures, made once for the model and gone with the last of its frames' pieces.
struct Pictures {
    std::vector<unsigned> keys;        // by picture, 0 for one the game's texture stands for
    std::vector<unsigned> by_material; // a model's in the game's place: by material, which its picture's maps go with; some the same key, held once in keys
    std::vector<bool>     coloured;    // by material: its colour is in its texture already (glTF's, linear), not to be multiplied in again
    ~Pictures() {
        if (g_exiting) {
            return;
        }
        for (const unsigned key : keys) {
            if (key != 0) {
                PortReleaseKey(key);
            }
        }
    }
};

// One of the pack's meshes, built as the game builds a visual, and the frames its skin's joints are.
struct Piece {
    render::Draw3DVisual     visual;
    std::vector<std::size_t> joints;
    Piece() = default;
    Piece(const Piece &) = delete;
    Piece &operator=(const Piece &) = delete;
    ~Piece() {
        if (!g_exiting) {
            render::Draw3DReleaseVisual(visual);
        }
    }
};

class Replacement final : public render::Draw3DReplacement {
public:
    Replacement(CFrameVu1 *frames, std::shared_ptr<const Model> model, std::shared_ptr<const Pictures> pictures, std::string frame)
        : frames_(frames), model_(std::move(model)), pictures_(std::move(pictures)), frame_(std::move(frame)) {}

    std::vector<std::unique_ptr<Piece>> pieces;
    std::vector<std::size_t>            own_meshes; // the pack's meshes on this frame's own node, unskinned, for LoneMesh
    bool                                own_skinned = false;

    const Model                    &model() const { return *model_; }
    const Pictures                 &pictures() const { return *pictures_; }
    const std::string              &frame() const { return frame_; }

    void Draw(const float model[4][4], const RenderInfo &info, int program) const override {
        if (Tracing() && !drawn_.exchange(true)) {
            std::println(stderr, "pack models: {} frame {} draws {} pieces", model_->file, frame_, pieces.size());
        }
        Matrix drawing{};
        std::memcpy(drawing.data(), model, sizeof(drawing));
        const std::optional<Matrix> back = data::pack_models::Inverse(drawing);
        for (const std::unique_ptr<Piece> &piece : pieces) {
            if (!piece->joints.empty()) {
                if (!back) {
                    continue;
                }
                std::vector<render::Matrix4> joints;
                joints.reserve(piece->joints.size());
                for (const std::size_t frame : piece->joints) {
                    sceVu0FMATRIX world;
                    frames_[frame].GetLWMatrix(world);
                    Matrix at{};
                    std::memcpy(at.data(), world, sizeof(at));
                    joints.push_back(data::pack_models::Multiply(*back, at));
                }
                render::PoseMesh(piece->visual.mesh, joints);
            }
            render::Draw3DDrawVisual(piece->visual, model, info, program);
        }
    }

private:
    CFrameVu1                      *frames_;
    std::shared_ptr<const Model>    model_;
    std::shared_ptr<const Pictures> pictures_;
    std::string                     frame_;
    mutable std::atomic<bool>       drawn_ = false;
};

std::uint8_t ColourByte(float value) {
    const float scaled = value * 128.0f; // the game's 0x80 is the art's own brightness
    return scaled <= 0.0f ? 0 : scaled >= 255.0f ? 255 : static_cast<std::uint8_t>(scaled + 0.5f);
}

std::array<float, 3> Place(const Matrix &m, const std::array<float, 3> &p) {
    return {m[0] * p[0] + m[4] * p[1] + m[8] * p[2] + m[12], m[1] * p[0] + m[5] * p[1] + m[9] * p[2] + m[13],
            m[2] * p[0] + m[6] * p[1] + m[10] * p[2] + m[14]};
}

std::array<float, 3> Turn(const Matrix &m, const std::array<float, 3> &n) {
    const std::array<float, 3> out = {m[0] * n[0] + m[4] * n[1] + m[8] * n[2], m[1] * n[0] + m[5] * n[1] + m[9] * n[2],
                                      m[2] * n[0] + m[6] * n[1] + m[10] * n[2]};
    const float length = std::sqrt(out[0] * out[0] + out[1] * out[1] + out[2] * out[2]);
    return length > 1e-20f ? std::array<float, 3>{out[0] / length, out[1] / length, out[2] / length} : n;
}

// Each node's place at rest in the model, from its parents'.
std::vector<Matrix> RestWorlds(const Model &model) {
    std::vector<Matrix> worlds(model.nodes.size(), kIdentity);
    std::vector<bool>   done(model.nodes.size(), false);
    const auto          place = [&](auto &self, std::size_t n, int depth) -> const Matrix & {
        if (!done[n]) {
            const int parent = model.nodes[n].parent;
            worlds[n] = parent >= 0 && depth < 256 ? data::pack_models::Multiply(self(self, static_cast<std::size_t>(parent), depth + 1), model.nodes[n].local)
                                                   : model.nodes[n].local;
            done[n] = true;
        }
        return worlds[n];
    };
    for (std::size_t n = 0; n < model.nodes.size(); n++) {
        place(place, n, 0);
    }
    return worlds;
}

// Rigid: on a frame of the game's model. Skinned and carried: moved by its frames. Placed: a model drawn on its own, each mesh where its node
// stands in the model at rest.
enum class Kind { Rigid, Skinned, Carried, Placed };

// A game texture's coordinates as the game scales them (visualvu1.cpp's UvScale): to its own size from the power of two the GS samples.
void UvScale(const render::Draw3DStrip &strip, float &su, float &sv) {
    su = 1.0f;
    sv = 1.0f;
    if (strip.texture < 0) {
        return;
    }
    CTexture  *texture = TexManager.GetTexture(strip.texture);
    const auto tw = static_cast<unsigned>((strip.tex0 >> 26) & 0xF);
    const auto th = static_cast<unsigned>((strip.tex0 >> 30) & 0xF);
    if (texture->width > 0) {
        su = static_cast<float>(1u << tw) / static_cast<float>(texture->width);
    }
    if (texture->height > 0) {
        sv = static_cast<float>(1u << th) / static_cast<float>(texture->height);
    }
}

// Each joint's parent among the joints: its frame's parent, where that is a joint too.
std::vector<std::int32_t> JointParents(std::span<const std::size_t> joints, const CFrameVu1 *frames, std::size_t frame_count) {
    std::vector<std::int32_t> parents;
    for (const std::size_t frame : joints) {
        std::int32_t  parent = -1;
        const CFrame *above = frame < frame_count && frames[frame].reference == 0 ? frames[frame].parent : nullptr;
        for (std::size_t j = 0; above != nullptr && j < joints.size(); j++) {
            if (joints[j] < frame_count && static_cast<const CFrame *>(&frames[joints[j]]) == above) {
                parent = static_cast<std::int32_t>(j);
                break;
            }
        }
        parents.push_back(parent);
    }
    return parents;
}

// uvs_as_drawn: a game texture's uvs given as the game draws them (a game mesh's own), not as its model holds them, to be scaled.
// game_rest: each of the game's frames' place at rest in the model, for a skinned mesh bound there (BindAtGameRest).
std::unique_ptr<Piece> Build(const Model &model, std::size_t m, Kind kind, const std::vector<Matrix> &rest, const Pictures &pictures,
                             CFrameVu1 *frames, std::size_t frame_count, bool uvs_as_drawn = false, std::span<const Matrix> game_rest = {}) {
    const data::pack_models::Mesh &mesh = model.meshes[m];
    auto                           piece = std::make_unique<Piece>();
    render::Draw3DVisual          &visual = piece->visual;
    std::vector<render::Matrix4>   binds;
    std::vector<render::SkinWeights> weights;
    // Carried: the mesh in the model's space at rest, bound wholly to the frame nearest above its node.
    Matrix                         carry = kIdentity;
    std::vector<std::uint16_t>     renumber; // a skin's joint as the vertices name it, to where it stands now
    bool                           rebound = false; // bound at the game's rest: its vertices placed by carry
    if (kind == Kind::Skinned) {
        const data::pack_models::Skin &skin = model.skins[*mesh.skin];
        piece->joints = skin.frames;
        binds.assign(skin.inverse_binds.begin(), skin.inverse_binds.end());
        if (mesh.game_rest) {
            if (std::optional<GameRestBind> bound = BindAtGameRest(model, mesh, game_rest)) {
                carry = bound->place;
                binds = std::move(bound->inverse_binds);
                rebound = true;
            } else {
                static std::mutex            lock;
                static std::set<std::string> said;
                const std::scoped_lock       held(lock);
                if (said.insert(model.file).second) {
                    std::println(stderr, "datapacks: {}: a mesh bound at the game's rest names a frame with no place at rest; it keeps the file's binds",
                                 model.file);
                }
            }
        }
        // Parent first, as the renderer takes them (the game's own Flamingo and Matador, exported, list a joint before its parent); the
        // vertices are told where their joints went.
        const std::vector<std::size_t> order = ParentFirst(JointParents(piece->joints, frames, frame_count));
        renumber.resize(order.size());
        std::vector<std::size_t>     joints(order.size());
        std::vector<render::Matrix4> placed(order.size());
        for (std::size_t j = 0; j < order.size(); j++) {
            joints[j] = piece->joints[order[j]];
            placed[j] = binds[order[j]];
            renumber[order[j]] = static_cast<std::uint16_t>(j);
        }
        piece->joints = std::move(joints);
        binds = std::move(placed);
    } else if (kind == Kind::Carried) {
        carry = rest[mesh.node];
        int above = static_cast<int>(mesh.node);
        while (above >= 0 && !model.nodes[static_cast<std::size_t>(above)].frame) {
            above = model.nodes[static_cast<std::size_t>(above)].parent;
        }
        piece->joints = {above >= 0 ? *model.nodes[static_cast<std::size_t>(above)].frame : 0};
        binds = {above >= 0 ? data::pack_models::Inverse(rest[static_cast<std::size_t>(above)]).value_or(kIdentity) : kIdentity};
    } else if (kind == Kind::Placed) {
        carry = rest[mesh.node];
    }
    // Bound at the game's rest, its normals turn by the frame's rest inverted and transposed: a game's frame may shear or scale unevenly.
    const Matrix carry_inverse = rebound ? data::pack_models::Inverse(carry).value_or(kIdentity) : kIdentity;
    std::vector<VisualTextureRun> runs;
    for (const data::pack_models::Primitive &primitive : mesh.primitives) {
        render::Draw3DStrip strip;
        float               su = 1.0f;
        float               sv = 1.0f;
        if (primitive.material && *primitive.material < model.materials.size()) {
            const data::pack_models::Material &material = model.materials[*primitive.material];
            strip.look = material.look;
            for (int c = 0; c < 4; c++) {
                strip.diffuse[c] = material.colour[c];
                strip.ambient[c] = material.colour[c];
            }
            if (material.picture) {
                const data::pack_models::Picture &picture = model.pictures[*material.picture];
                if (picture.game_texture) {
                    std::string name = *picture.game_texture;
                    const int   handle = TexManager.GetTextureHandle(name.data(), -1);
                    if (handle >= 0) {
                        strip.texture = handle;
                        strip.texture_name = TexManager.GetTexture(handle)->name;
                        strip.tex0 = TexManager.GetTexture(handle)->tex0;
                        strip.tex1 = TexManager.GetTexture(handle)->tex1;
                        if (!uvs_as_drawn) {
                            UvScale(strip, su, sv);
                        }
                    }
                } else if (pictures.by_material.empty() && pictures.keys[*material.picture] != 0) {
                    strip.own_texture = true;
                    strip.tex0 = static_cast<u_long>(pictures.keys[*material.picture]) | (1ull << 34); // TCC: its alpha counts
                }
            }
            if (!pictures.coloured.empty() && pictures.coloured[*primitive.material]) {
                std::ranges::fill(strip.diffuse, 1.0f);
                std::ranges::fill(strip.ambient, 1.0f);
            }
            if (!pictures.by_material.empty() && pictures.by_material[*primitive.material] != 0) {
                strip.own_texture = true;
                strip.tex0 = static_cast<u_long>(pictures.by_material[*primitive.material]) | (1ull << 34); // as above
            }
        }
        const auto first = static_cast<std::uint32_t>(visual.vertices.size());
        // Occlusion from the shape where the pack's model keeps it; open for the primitives without, once any has it.
        if (!primitive.occlusion.empty() || !visual.occlusion.empty()) {
            visual.occlusion.resize(first, 1.0f);
            if (primitive.occlusion.empty()) {
                visual.occlusion.resize(first + primitive.positions.size(), 1.0f);
            } else {
                visual.occlusion.insert(visual.occlusion.end(), primitive.occlusion.begin(), primitive.occlusion.end());
            }
        }
        for (std::size_t v = 0; v < primitive.positions.size(); v++) {
            render::Vertex3D vertex = {};
            const bool       placed = kind == Kind::Carried || kind == Kind::Placed || rebound;
            const auto       position = placed ? Place(carry, primitive.positions[v]) : primitive.positions[v];
            const auto       normal = rebound ? TurnNormal(carry_inverse, primitive.normals[v])
                                       : placed ? Turn(carry, primitive.normals[v]) : primitive.normals[v];
            std::memcpy(vertex.position, position.data(), sizeof(vertex.position));
            std::memcpy(vertex.normal, normal.data(), sizeof(vertex.normal));
            vertex.uv[0] = primitive.uvs[v][0] * su;
            vertex.uv[1] = primitive.uvs[v][1] * sv;
            for (int c = 0; c < 4; c++) {
                vertex.color[c] = primitive.colours.empty() ? 0x80 : ColourByte(primitive.colours[v][static_cast<std::size_t>(c)]);
            }
            visual.vertices.push_back(vertex);
            if (kind == Kind::Skinned) {
                render::SkinWeights weight;
                weight.joints = primitive.joints[v];
                for (std::uint16_t &joint : weight.joints) {
                    joint = joint < renumber.size() ? renumber[joint] : joint;
                }
                weight.weights = primitive.weights[v];
                weights.push_back(weight);
            } else if (kind == Kind::Carried) {
                render::SkinWeights weight;
                weight.weights[0] = 1.0f;
                weights.push_back(weight);
            }
        }
        visual.vertex_colour = visual.vertex_colour || !primitive.colours.empty();
        strip.first_index = static_cast<std::uint32_t>(visual.indices.size());
        for (const std::uint32_t index : primitive.indices) {
            visual.indices.push_back(first + index);
        }
        strip.index_count = static_cast<std::uint32_t>(primitive.indices.size());
        runs.push_back({first, static_cast<std::uint32_t>(primitive.positions.size()), strip.texture});
        visual.strips.push_back(std::move(strip));
    }
    // Finished as the game finishes its own (textures spanned, Wise Owl Forest's ground transitions and borders over a rigid mesh), or a
    // map piece from a pack loses them and draws otherwise than the game's.
    FinishVisualAsGame(visual, runs, kind == Kind::Rigid);
    visual.cache_strip_runs_on_finish = true;
    visual.keep_indices = !piece->joints.empty();
    render::Draw3DFinishVisual(visual);
    if (!piece->joints.empty()) {
        // Joints interpolate about their parents between ticks.
        const std::vector<std::int32_t> parents = JointParents(piece->joints, frames, frame_count);
        if (!render::SkinMesh(visual.mesh, visual.vertices, visual.kept_indices, weights, binds, parents)) {
            std::println(stderr, "datapacks: {}: a mesh can't be skinned; it's left out", model.file);
            render::Draw3DReleaseVisual(visual);
            visual.strips.clear();
            piece->joints.clear();
        }
    }
    return piece;
}

// A generated model's own pictures as textures (Standalone's; a model in the game's place has MakeMaterials'): those its materials take as base colour, each with the normal and occlusion maps of the first material
// taking it (surface detail, read by their paths), where those are files beside the model. Pictures only ever maps aren't made: Noktus reads
// those itself.
// A picture as a colour texture: held compressed where the pack holds it so (BC7), its blocks as they are; otherwise its pixels (a BC5 picture,
// a normal map used as a colour, unpacked).
void SetColour(PortDecodedTexture &decoded, const data::pack_models::Picture &picture) {
    if (picture.blocks && picture.blocks->format == render::BlockPicture::Format::Bc7) {
        decoded.blocks = picture.blocks;
    } else {
        decoded.levels.push_back(picture.blocks ? render::BlockPictureRgba(*picture.blocks) : picture.rgba);
    }
}

// A picture's pixels, unpacked where it's held compressed: for what must work on them.
std::vector<std::uint8_t> RgbaOf(const data::pack_models::Picture &picture) {
    return picture.blocks ? render::BlockPictureRgba(*picture.blocks) : picture.rgba;
}

std::shared_ptr<Pictures> MakePictures(const Model &model) {
    auto pictures = std::make_shared<Pictures>();
    for (std::size_t p = 0; p < model.pictures.size(); p++) {
        const data::pack_models::Picture &picture = model.pictures[p];
        unsigned                          key = 0;
        const auto taking = std::ranges::find_if(model.materials, [&](const data::pack_models::Material &material) { return material.picture == p; });
        if (!picture.game_texture && taking != model.materials.end()) {
            PortDecodedTexture decoded;
            decoded.width = picture.width;
            decoded.height = picture.height;
            decoded.format = render::TextureFormat::Rgba8;
            decoded.has_alpha = true;
            SetColour(decoded, picture);
            const auto map_path = [&](const std::optional<std::size_t> &map) {
                return map && *map < model.pictures.size() && !model.pictures[*map].path.empty() ? std::vector<std::string>{model.pictures[*map].path}
                                                                                                : std::vector<std::string>{};
            };
            // Its roughness where it's packed with its occlusion in one picture (glTF's usual way, and the generated plants'), which the occlusion
            // map's texture already holds.
            render::PortSurfaceMaps maps{.normal = map_path(taking->normal),
                                         .occlusion = map_path(taking->occlusion),
                                         .green_up = true,
                                         .roughness_in_occlusion = taking->roughness && taking->roughness == taking->occlusion,
                                         .roughness = taking->roughness_factor,
                                         .normal_scale = taking->normal_scale};
            if (!maps.normal.empty() || !maps.occlusion.empty()) {
                decoded.surface_maps = std::make_shared<const render::PortSurfaceMaps>(std::move(maps));
            }
            key = PortCreateTexture(decoded, PortTextureOwner::Other, nullptr);
        }
        pictures->keys.push_back(key);
    }
    return pictures;
}

std::shared_ptr<const render::PortSurfaceMaps::Pixels> PixelsOf(const data::pack_models::Picture &picture) {
    return std::make_shared<const render::PortSurfaceMaps::Pixels>(render::PortSurfaceMaps::Pixels{
        .width = picture.width, .height = picture.height, .rgba = picture.blocks ? std::vector<std::uint8_t>{} : picture.rgba, .blocks = picture.blocks});
}

// glTF's occlusion (red), roughness (green) and metal (blue) put in one picture, as Noktus reads them, from two or from a metallic-roughness
// picture alone, whose red means nothing: at the larger one's size.
std::shared_ptr<const render::PortSurfaceMaps::Pixels> Packed(const data::pack_models::Picture *occlusion, const data::pack_models::Picture &roughness) {
    auto packed = std::make_shared<render::PortSurfaceMaps::Pixels>();
    packed->width = std::max(roughness.width, occlusion != nullptr ? occlusion->width : 0u);
    packed->height = std::max(roughness.height, occlusion != nullptr ? occlusion->height : 0u);
    packed->rgba.resize(static_cast<std::size_t>(packed->width) * packed->height * 4, 255);
    // Held compressed, unpacked to be joined (a picture held as RGBA read as it is).
    const std::vector<std::uint8_t>  occlusion_unpacked = occlusion != nullptr && occlusion->blocks ? RgbaOf(*occlusion) : std::vector<std::uint8_t>{};
    const std::vector<std::uint8_t>  roughness_unpacked = roughness.blocks ? RgbaOf(roughness) : std::vector<std::uint8_t>{};
    const std::vector<std::uint8_t> &occlusion_rgba = occlusion != nullptr && occlusion->blocks ? occlusion_unpacked : occlusion != nullptr ? occlusion->rgba : occlusion_unpacked;
    const std::vector<std::uint8_t> &roughness_rgba = roughness.blocks ? roughness_unpacked : roughness.rgba;
    const auto texel = [&](const data::pack_models::Picture &picture, std::uint32_t x, std::uint32_t y) {
        const std::size_t across = static_cast<std::size_t>(x) * picture.width / packed->width;
        const std::size_t down = static_cast<std::size_t>(y) * picture.height / packed->height;
        return (&picture == occlusion ? occlusion_rgba : roughness_rgba).data() + (down * picture.width + across) * 4;
    };
    for (std::uint32_t y = 0; y < packed->height; y++) {
        for (std::uint32_t x = 0; x < packed->width; x++) {
            std::uint8_t *to = packed->rgba.data() + (static_cast<std::size_t>(y) * packed->width + x) * 4;
            to[0] = occlusion != nullptr ? texel(*occlusion, x, y)[0] : 255;
            to[1] = texel(roughness, x, y)[1];
            to[2] = texel(roughness, x, y)[2];
        }
    }
    return packed;
}

} // namespace

std::array<float, 3> TurnNormal(const Matrix &inverse, const std::array<float, 3> &n) {
    const std::array<float, 3> out = {inverse[0] * n[0] + inverse[1] * n[1] + inverse[2] * n[2], inverse[4] * n[0] + inverse[5] * n[1] + inverse[6] * n[2],
                                      inverse[8] * n[0] + inverse[9] * n[1] + inverse[10] * n[2]};
    const float length = std::sqrt(out[0] * out[0] + out[1] * out[1] + out[2] * out[2]);
    return length > 1e-20f ? std::array<float, 3>{out[0] / length, out[1] / length, out[2] / length} : n;
}

std::optional<GameRestBind> BindAtGameRest(const Model &model, const data::pack_models::Mesh &mesh, std::span<const Matrix> game_rest) {
    if (!mesh.skin || *mesh.skin >= model.skins.size() || mesh.node >= model.nodes.size()) {
        return std::nullopt;
    }
    const std::vector<Matrix> pack_rest = RestWorlds(model);
    GameRestBind              bound;
    int                       above = static_cast<int>(mesh.node);
    while (above >= 0 && !model.nodes[static_cast<std::size_t>(above)].frame) {
        above = model.nodes[static_cast<std::size_t>(above)].parent;
    }
    if (above < 0) {
        // As a carried mesh with no frame above it is: on the model's first frame.
        if (game_rest.empty()) {
            return std::nullopt;
        }
        bound.place = data::pack_models::Multiply(game_rest[0], pack_rest[mesh.node]);
    } else {
        const std::size_t           frame = *model.nodes[static_cast<std::size_t>(above)].frame;
        const std::optional<Matrix> back = data::pack_models::Inverse(pack_rest[static_cast<std::size_t>(above)]);
        if (frame >= game_rest.size() || !back) {
            return std::nullopt;
        }
        // On the frame itself this is the frame's rest alone: a mesh on a frame lies in the frame's space whatever its node's own matrix.
        bound.place = static_cast<std::size_t>(above) == mesh.node
                          ? game_rest[frame]
                          : data::pack_models::Multiply(game_rest[frame], data::pack_models::Multiply(*back, pack_rest[mesh.node]));
    }
    for (const std::size_t frame : model.skins[*mesh.skin].frames) {
        const std::optional<Matrix> inverse = frame < game_rest.size() ? data::pack_models::Inverse(game_rest[frame]) : std::nullopt;
        if (!inverse) {
            return std::nullopt;
        }
        bound.inverse_binds.push_back(*inverse);
    }
    return bound;
}

std::vector<std::size_t> ParentFirst(std::span<const std::int32_t> parents) {
    const std::size_t        count = parents.size();
    std::vector<std::size_t> order(count);
    for (std::size_t j = 0; j < count; j++) {
        order[j] = j;
    }
    if (std::ranges::all_of(order, [&](std::size_t j) { return parents[j] < static_cast<std::int32_t>(j); })) {
        return order;
    }
    std::vector<std::size_t> depth(count, 0);
    for (std::size_t j = 0; j < count; j++) {
        // A parent outside the list, or a loop (which glTF forbids), ends the walk.
        for (std::int32_t above = parents[j]; above >= 0 && static_cast<std::size_t>(above) < count && depth[j] < count;
             above = parents[static_cast<std::size_t>(above)]) {
            depth[j]++;
        }
    }
    std::ranges::stable_sort(order, [&](std::size_t a, std::size_t b) { return depth[a] < depth[b]; });
    return order;
}

void Colour(std::vector<std::uint8_t> &rgba, const std::array<float, 4> &colour) {
    if (colour == std::array<float, 4>{1.0f, 1.0f, 1.0f, 1.0f}) {
        return;
    }
    std::array<std::array<std::uint8_t, 256>, 4> levels{};
    for (std::size_t c = 0; c < 4; c++) {
        for (std::size_t level = 0; level < 256; level++) {
            const float value = static_cast<float>(level) / 255.0f;
            const float light = c == 3 ? value : value <= 0.04045f ? value / 12.92f : std::pow((value + 0.055f) / 1.055f, 2.4f);
            const float product = std::clamp(light * colour[c], 0.0f, 1.0f);
            const float shown = c == 3 ? product : product <= 0.0031308f ? product * 12.92f : 1.055f * std::pow(product, 1.0f / 2.4f) - 0.055f;
            levels[c][level] = static_cast<std::uint8_t>(shown * 255.0f + 0.5f);
        }
    }
    for (std::size_t i = 0; i < rgba.size(); i++) {
        rgba[i] = levels[i % 4][rgba[i]];
    }
}

std::optional<render::PortSurfaceMaps> MapsOf(const Model &model, const data::pack_models::Material &material) {
    using data::pack_models::Picture;
    const auto picture_at = [&](const std::optional<std::size_t> &at) -> const Picture * {
        const bool its_own = at && *at < model.pictures.size() && !model.pictures[*at].game_texture &&
                             (!model.pictures[*at].rgba.empty() || model.pictures[*at].blocks);
        return its_own ? &model.pictures[*at] : nullptr;
    };
    render::PortSurfaceMaps maps;
    maps.green_up = true;
    maps.normal_scale = material.normal_scale;
    maps.roughness = material.roughness_factor;
    // Named by its file beside the model, whose picture a higher pack may replace, or by its place in the model, with its pixels.
    const auto give = [&](const Picture *picture, std::size_t at, std::vector<std::string> &name, std::shared_ptr<const render::PortSurfaceMaps::Pixels> &pixels) {
        if (picture == nullptr) {
            return;
        }
        if (!picture->path.empty()) {
            name = {picture->path};
        } else {
            name = {std::format("{}#{}", model.file, at)};
            pixels = PixelsOf(*picture);
        }
    };
    const Picture *occlusion = picture_at(material.occlusion);
    const Picture *roughness = picture_at(material.roughness);
    give(picture_at(material.normal), material.normal.value_or(0), maps.normal, maps.normal_pixels);
    if (roughness != nullptr && roughness != occlusion) {
        maps.occlusion = {std::format("{}#{}+{}", model.file, occlusion != nullptr ? static_cast<int>(*material.occlusion) : -1, *material.roughness)};
        maps.occlusion_pixels = Packed(occlusion, *roughness);
    } else {
        give(occlusion, material.occlusion.value_or(0), maps.occlusion, maps.occlusion_pixels);
    }
    maps.roughness_in_occlusion = roughness != nullptr;
    // What its maker left matte and bare, as a model with the game's own pictures is, is lit as the game's models are.
    maps.reflects = !material.look.foliage && (roughness != nullptr || material.metal_factor > 0.0f || material.roughness_factor < 1.0f);
    maps.metal = material.metal_factor;
    maps.see_through = maps.reflects && material.blended;
    if (material.glows) {
        maps.emissive_colour = material.emissive_colour;
        maps.emissive_motion = material.emissive_motion;
        if (const Picture *emissive = picture_at(material.emissive)) {
            give(emissive, *material.emissive, maps.emissive, maps.emissive_pixels);
        } else {
            maps.emissive = {"#white"};
            maps.emissive_pixels = std::make_shared<const render::PortSurfaceMaps::Pixels>(
                render::PortSurfaceMaps::Pixels{.width = 1, .height = 1, .rgba = {255, 255, 255, 255}});
        }
    }
    if (maps.normal.empty() && maps.occlusion.empty() && maps.emissive.empty() && !maps.reflects) {
        return std::nullopt;
    }
    return maps;
}

namespace {

// The textures of a model in the game's place: one a material, its picture with that material's maps (two materials may take one picture with
// different maps), or plain white under its colour where it has maps or a finish and no picture. One with the game's own texture keeps that.
std::shared_ptr<Pictures> MakeMaterials(const Model &model) {
    auto pictures = std::make_shared<Pictures>();
    pictures->by_material.resize(model.materials.size(), 0);
    pictures->coloured.resize(model.materials.size(), false);
    for (std::size_t m = 0; m < model.materials.size(); m++) {
        const data::pack_models::Material &material = model.materials[m];
        if (material.picture && (*material.picture >= model.pictures.size() || model.pictures[*material.picture].game_texture)) {
            continue;
        }
        const auto same = [&](const data::pack_models::Material &other) {
            return other.picture == material.picture && other.colour == material.colour && other.normal == material.normal && other.normal_scale == material.normal_scale &&
                   other.occlusion == material.occlusion && other.roughness == material.roughness && other.roughness_factor == material.roughness_factor &&
                   other.metal_factor == material.metal_factor && other.glows == material.glows && other.emissive == material.emissive &&
                   other.emissive_colour == material.emissive_colour && other.emissive_motion == material.emissive_motion && other.blended == material.blended &&
                   other.look.foliage == material.look.foliage;
        };
        const auto before = std::find_if(model.materials.begin(), model.materials.begin() + static_cast<std::ptrdiff_t>(m), same);
        if (before != model.materials.begin() + static_cast<std::ptrdiff_t>(m)) {
            const auto at = static_cast<std::size_t>(before - model.materials.begin());
            pictures->by_material[m] = pictures->by_material[at];
            pictures->coloured[m] = pictures->coloured[at];
            continue;
        }
        std::optional<render::PortSurfaceMaps> maps = MapsOf(model, material);
        if (!material.picture && !maps) {
            continue;
        }
        PortDecodedTexture decoded;
        decoded.width = material.picture ? model.pictures[*material.picture].width : 1;
        decoded.height = material.picture ? model.pictures[*material.picture].height : 1;
        decoded.format = render::TextureFormat::Rgba8;
        decoded.has_alpha = true;
        // Held compressed it's drawn as it is, unless its colour factor is to be multiplied into it (below), which wants its pixels.
        const bool plain = material.colour == std::array<float, 4>{1.0f, 1.0f, 1.0f, 1.0f};
        if (material.picture && (plain || !maps)) {
            SetColour(decoded, model.pictures[*material.picture]);
        } else {
            decoded.levels.push_back(material.picture ? RgbaOf(model.pictures[*material.picture]) : std::vector<std::uint8_t>{255, 255, 255, 255});
        }
        if (maps) {
            // Its colour factor is glTF's, linear, and its surface's own: multiplied into the picture, as a factor left to the draw would colour the
            // light, its highlights with the rest (a picture held compressed has a factor of 1). A plain matte material keeps it for the draw, in
            // the game's terms, as export-model writes it.
            if (!decoded.blocks) {
                Colour(decoded.levels.front(), material.colour);
            }
            pictures->coloured[m] = true;
            decoded.surface_maps = std::make_shared<const render::PortSurfaceMaps>(std::move(*maps));
        }
        pictures->by_material[m] = PortCreateTexture(decoded, PortTextureOwner::Other, nullptr);
        pictures->keys.push_back(pictures->by_material[m]);
    }
    return pictures;
}

// A model drawn on its own (Standalone): its meshes on the nodes asked for, where they stand in it at rest.
class Placed final : public render::Draw3DReplacement {
public:
    Placed(std::shared_ptr<const Model> model, std::shared_ptr<const Pictures> pictures) : model_(std::move(model)), pictures_(std::move(pictures)) {}

    std::vector<std::unique_ptr<Piece>> pieces;

    const std::shared_ptr<const Model>    &model() const { return model_; }
    const std::shared_ptr<const Pictures> &pictures() const { return pictures_; }

    void Draw(const float model[4][4], const RenderInfo &info, int program) const override {
        for (const std::unique_ptr<Piece> &piece : pieces) {
            render::Draw3DDrawVisual(piece->visual, model, info, program);
        }
    }

private:
    std::shared_ptr<const Model>    model_;
    std::shared_ptr<const Pictures> pictures_;
};

} // namespace

std::vector<std::shared_ptr<const render::Draw3DReplacement>> Standalone(std::shared_ptr<const Model> model, std::span<const std::string> nodes) {
    std::vector<std::shared_ptr<const render::Draw3DReplacement>> drawings(nodes.size());
    if (!model) {
        return drawings;
    }
    static const bool registered = [] { return std::atexit([] { g_exiting = true; }) == 0; }();
    (void)registered;
    const std::shared_ptr<Pictures> pictures = MakePictures(*model); // one set for all the drawings
    const std::vector<Matrix>       rest = RestWorlds(*model);
    for (std::size_t n = 0; n < nodes.size(); n++) {
        auto placed = std::make_shared<Placed>(model, pictures);
        for (std::size_t m = 0; m < model->meshes.size(); m++) {
            const data::pack_models::Mesh &mesh = model->meshes[m];
            if (!mesh.skin && model->nodes[mesh.node].name == nodes[n]) {
                placed->pieces.push_back(Build(*model, m, Kind::Placed, rest, *pictures, nullptr, 0));
            }
        }
        if (!placed->pieces.empty()) {
            drawings[n] = std::move(placed);
        }
    }
    return drawings;
}

std::shared_ptr<const render::Draw3DReplacement> Extra(const std::shared_ptr<const render::Draw3DReplacement> &sibling,
                                                       data::pack_models::Primitive primitive, const std::optional<std::string> &game_texture) {
    const auto *placed = dynamic_cast<const Placed *>(sibling.get());
    if (placed == nullptr || primitive.positions.empty() || primitive.indices.empty()) {
        return nullptr;
    }
    // A model of its own around the mesh, with the sibling's materials and its pictures' names (their pixels are made already).
    Model model;
    model.file = placed->model()->file;
    model.materials = placed->model()->materials;
    for (const data::pack_models::Picture &picture : placed->model()->pictures) {
        data::pack_models::Picture named;
        named.game_texture = picture.game_texture;
        named.width = picture.width;
        named.height = picture.height;
        named.path = picture.path;
        model.pictures.push_back(std::move(named));
    }
    // In the game's own texture: the material's copy taking it, its uvs the game's (no maps of the model's: the texture's own are its).
    if (game_texture && primitive.material && *primitive.material < model.materials.size()) {
        data::pack_models::Picture named;
        named.game_texture = *game_texture;
        model.pictures.push_back(std::move(named));
        data::pack_models::Material material = model.materials[*primitive.material];
        material.picture = model.pictures.size() - 1;
        material.normal.reset();
        material.occlusion.reset();
        model.materials.push_back(material);
        primitive.material = model.materials.size() - 1;
    }
    data::pack_models::Node node;
    node.local = kIdentity;
    model.nodes.push_back(node);
    data::pack_models::Mesh mesh;
    mesh.node = 0;
    mesh.primitives.push_back(std::move(primitive));
    model.meshes.push_back(std::move(mesh));
    auto drawing = std::make_shared<Placed>(placed->model(), placed->pictures());
    drawing->pieces.push_back(Build(model, 0, Kind::Placed, {kIdentity}, *placed->pictures(), nullptr, 0, game_texture.has_value()));
    return drawing;
}

std::array<std::array<float, 3>, 2> PlacedBox(const Model &model, std::string_view node) {
    const std::vector<Matrix>           rest = RestWorlds(model);
    std::array<std::array<float, 3>, 2> box = {{{std::numeric_limits<float>::max(), std::numeric_limits<float>::max(), std::numeric_limits<float>::max()},
                                                {std::numeric_limits<float>::lowest(), std::numeric_limits<float>::lowest(), std::numeric_limits<float>::lowest()}}};
    for (const data::pack_models::Mesh &mesh : model.meshes) {
        if (mesh.skin || model.nodes[mesh.node].name != node) {
            continue;
        }
        for (const data::pack_models::Primitive &primitive : mesh.primitives) {
            for (const auto &position : primitive.positions) {
                const std::array<float, 3> p = Place(rest[mesh.node], position);
                for (std::size_t a = 0; a < 3; a++) {
                    box[0][a] = std::min(box[0][a], p[a]);
                    box[1][a] = std::max(box[1][a], p[a]);
                }
            }
        }
    }
    return box;
}

std::optional<FrameMesh> LoneMesh(const void *block) {
    const render::Draw3DVisual *visual = render::Draw3DFindVisual(block);
    if (visual == nullptr || !visual->replacement) {
        return std::nullopt;
    }
    const auto *replacement = dynamic_cast<const Replacement *>(visual->replacement.get());
    if (replacement == nullptr || (replacement->own_meshes.empty() && !replacement->own_skinned)) {
        return std::nullopt;
    }
    const Model &model = replacement->model();
    FrameMesh    found;
    found.file = model.file;
    found.frame = replacement->frame();
    found.drawing = visual->replacement;
    if (replacement->own_meshes.size() != 1 || replacement->own_skinned ||
        model.meshes[replacement->own_meshes.front()].primitives.size() != 1) {
        return found;
    }
    const data::pack_models::Primitive &primitive = model.meshes[replacement->own_meshes.front()].primitives.front();
    found.lone = true;
    found.positions = primitive.positions;
    found.uvs = primitive.uvs;
    found.indices = primitive.indices;
    if (primitive.material && *primitive.material < model.materials.size()) {
        const data::pack_models::Material &material = model.materials[*primitive.material];
        found.colour = replacement->pictures().coloured[*primitive.material] ? std::array<float, 4>{1.0f, 1.0f, 1.0f, 1.0f} : material.colour;
        if (material.picture) {
            found.picture = true;
            if (model.pictures[*material.picture].game_texture) {
                found.game_texture = model.pictures[*material.picture].game_texture;
            } else {
                found.own_texture = replacement->pictures().by_material[*primitive.material];
            }
        }
    }
    return found;
}

void Attach(const data::pack_models::Identity &identity, CFrameVu1 *frames, std::span<const std::string> names,
            std::span<const std::vector<const void *>> blocks, std::span<const Matrix> rest_frames, bool whole) {
    const std::shared_ptr<const Model> model = data::pack_models::Find(identity, names);
    if (!model || frames == nullptr) {
        return;
    }
    // Registered after the registry and the visuals' table were made, so it runs before either is destroyed.
    static const bool registered = [] { return std::atexit([] { g_exiting = true; }) == 0; }();
    (void)registered;
    const auto first_mesh = std::ranges::find_if(blocks, [](const std::vector<const void *> &list) { return !list.empty(); });
    if (first_mesh == blocks.end()) {
        return;
    }
    const auto root = static_cast<std::size_t>(first_mesh - blocks.begin());

    const std::shared_ptr<Pictures> pictures = MakeMaterials(*model);

    const std::vector<Matrix> rest = RestWorlds(*model);
    std::vector<std::shared_ptr<Replacement>> replacements(blocks.size());
    for (std::size_t f = 0; f < blocks.size(); f++) {
        if (!blocks[f].empty()) {
            replacements[f] = std::make_shared<Replacement>(frames, model, pictures, names[f]);
        }
    }
    for (std::size_t m = 0; m < model->meshes.size(); m++) {
        const data::pack_models::Mesh &mesh = model->meshes[m];
        const std::optional<std::size_t> frame = model->nodes[mesh.node].frame;
        const bool                       own = frame && *frame < blocks.size() && !blocks[*frame].empty();
        const Kind kind = mesh.skin ? Kind::Skinned : (own ? Kind::Rigid : Kind::Carried);
        if (kind == Kind::Carried && !whole) {
            // Said, as the frame it was meant for (a node misnamed?) now keeps the game's mesh beside it, and the first frame loses its own.
            std::println(stderr, "datapacks: {}: the mesh on {} sits on no frame of the model's that has a mesh: drawn with {}, in its place", model->file,
                         model->nodes[mesh.node].name, names[root]);
        }
        replacements[own ? *frame : root]->pieces.push_back(Build(*model, m, kind, rest, *pictures, frames, blocks.size(), false, rest_frames));
        if (own) {
            if (kind == Kind::Rigid) {
                replacements[*frame]->own_meshes.push_back(m);
            } else {
                replacements[*frame]->own_skinned = true;
            }
        }
    }
    // Only the frames the pack's model names are its own (data::pack_models::NamedFrames), and the one that carries its meshes on no
    // frame; any other keeps the game's own mesh.
    const std::vector<bool> named = data::pack_models::NamedFrames(*model, blocks.size());
    for (std::size_t f = 0; f < blocks.size(); f++) {
        if (blocks[f].empty()) {
            continue;
        }
        if (!data::pack_models::ReplacesFrame(named[f], !replacements[f]->pieces.empty(), whole)) {
            if (Tracing()) {
                std::println(stderr, "pack models: {} frame {}: not named, the game's own", model->file, names[f]);
            }
            continue;
        }
        std::size_t found = 0;
        for (const void *block : blocks[f]) {
            if (render::Draw3DVisual *visual = render::Draw3DFindVisual(block)) {
                visual->replacement = replacements[f];
                found++;
            }
        }
        if (Tracing()) {
            std::println(stderr, "pack models: {} frame {}: {} pieces on {} of {} blocks", model->file, names[f], replacements[f]->pieces.size(), found,
                         blocks[f].size());
        }
    }
    std::println(stderr, "datapacks: {}: drawn as {} ({} meshes)", model->file, identity.path, model->meshes.size());
}

} // namespace dc::game::pack_model_draw
