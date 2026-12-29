#include "game/model_markers.hpp"

#include <libvu0.h>

#include <algorithm>
#include <cctype>
#include <cstring>
#include <string>
#include <unordered_map>
#include <utility>

#include "data/pack_models.hpp"
#include "frame.hpp"
#include "framevu1.hpp"

namespace dc::game::model_markers {

namespace {

// By the loaded model's root: a model loaded anew where an old one was, a copy or an empty frame, notes over it.
std::unordered_map<const CFrameVu1 *, std::shared_ptr<const data::pack_models::Model>> &Notes() {
    static std::unordered_map<const CFrameVu1 *, std::shared_ptr<const data::pack_models::Model>> notes;
    return notes;
}

// A marker's name: the name itself, or with Blender's `.N` or a `_N` after it.
bool Named(std::string_view node, std::string_view name) {
    if (node.size() < name.size() || node.substr(0, name.size()) != name) {
        return false;
    }
    const std::string_view rest = node.substr(name.size());
    if (rest.empty()) {
        return true;
    }
    return rest.size() > 1 && (rest[0] == '.' || rest[0] == '_') && std::ranges::all_of(rest.substr(1), [](char c) { return c >= '0' && c <= '9'; });
}

bool SameIgnoringCase(std::string_view a, std::string_view b) {
    return a.size() == b.size() && std::ranges::equal(a, b, [](char x, char y) { return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y)); });
}

// The frame in the tree from `frame` whose name, before any "__" codes, is `name` (ASCII case ignored, as pack models name frames): the
// outermost, the first found going down.
CFrame *FrameNamed(CFrame *frame, std::string_view name) {
    for (CFrame *at = frame; at != nullptr; at = at->brother) {
        std::string_view own(at->name, strnlen(at->name, sizeof at->name));
        if (const std::size_t codes = own.find("__"); codes != std::string_view::npos) {
            own = own.substr(0, codes);
        }
        if (SameIgnoringCase(own, name)) {
            return at;
        }
    }
    for (CFrame *at = frame; at != nullptr; at = at->brother) {
        if (at->child != nullptr) {
            if (CFrame *found = FrameNamed(at->child, name)) {
                return found;
            }
        }
    }
    return nullptr;
}

} // namespace

void Note(const CFrameVu1 *frames, std::shared_ptr<const data::pack_models::Model> model) {
    if (frames == nullptr) {
        return;
    }
    if (model == nullptr) {
        Notes().erase(frames);
        return;
    }
    Notes()[frames] = std::move(model);
}

void NoteCopy(const CFrameVu1 *copy, const CFrameVu1 *source) {
    const auto found = Notes().find(source);
    Note(copy, found != Notes().end() ? found->second : nullptr);
}

std::vector<Vec3> PlacesIn(const data::pack_models::Model &model, std::string_view name,
                           const std::function<bool(const data::pack_models::Node &frame, std::array<float, 16> &world)> &frame_world) {
    std::vector<bool> has_mesh(model.nodes.size(), false);
    for (const data::pack_models::Mesh &mesh : model.meshes) {
        if (mesh.node < has_mesh.size()) {
            has_mesh[mesh.node] = true;
        }
    }
    std::vector<Vec3> places;
    for (std::size_t n = 0; n < model.nodes.size(); n++) {
        const data::pack_models::Node &marker = model.nodes[n];
        if (marker.frame || has_mesh[n] || !Named(marker.name, name)) {
            continue;
        }
        // Up to its nearest ancestor that names a frame of the game's model, then back down through the nodes' own matrices.
        std::vector<std::size_t> chain{n};
        int                      at = marker.parent;
        while (at >= 0 && !model.nodes[static_cast<std::size_t>(at)].frame) {
            chain.push_back(static_cast<std::size_t>(at));
            at = model.nodes[static_cast<std::size_t>(at)].parent;
        }
        if (at < 0) {
            continue; // under no frame of the game's model: nowhere to stand
        }
        std::array<float, 16> world{};
        if (!frame_world(model.nodes[static_cast<std::size_t>(at)], world)) {
            continue;
        }
        for (auto it = chain.rbegin(); it != chain.rend(); ++it) {
            world = data::pack_models::Multiply(world, model.nodes[*it].local);
        }
        places.push_back({world[12], world[13], world[14]});
    }
    return places;
}

std::vector<Vec3> Places(const CFrameVu1 *frames, std::string_view name) {
    const auto found = Notes().find(frames);
    if (found == Notes().end() || found->second == nullptr) {
        return {};
    }
    auto *root = const_cast<CFrameVu1 *>(frames);
    return PlacesIn(*found->second, name, [&](const data::pack_models::Node &node, std::array<float, 16> &world) {
        CFrame *frame = FrameNamed(root, node.name);
        if (frame == nullptr) {
            return false;
        }
        sceVu0FMATRIX matrix;
        frame->GetLWMatrix(matrix);
        std::memcpy(world.data(), matrix, sizeof matrix);
        return true;
    });
}

} // namespace dc::game::model_markers
