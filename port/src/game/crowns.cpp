#include "crowns.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <numeric>
#include <print>
#include <span>
#include <string_view>
#include <utility>

#include "data/pack_models.hpp"
#include "pack_model_draw.hpp"
#include "render/draw3d.hpp"
#include "render/texture_registry.hpp"
#include "renderinfo.hpp"
#include "world/georama_view.hpp"

namespace dc::game::crowns {

namespace {

using data::pack_models::Matrix;

// DC_CROWNS_TRACE=1: each piece's crowns, where they're found and how they're fitted.
bool Tracing() {
    static const bool tracing = [] {
        const char *value = std::getenv("DC_CROWNS_TRACE");
        return value != nullptr && std::string_view(value) == "1";
    }();
    return tracing;
}

// DC_CROWNS=0: the game's crowns, the rules notwithstanding (for comparing).
bool Wanted() {
    static const bool wanted = [] {
        const char *value = std::getenv("DC_CROWNS");
        return value == nullptr || std::string_view(value) != "0";
    }();
    return wanted;
}

std::mutex        g_lock;
std::vector<Rule> g_rules;

// A rule's model, read once: its levels' drawings and each level's box, in its own space (+y up, metres).
struct Made {
    std::shared_ptr<const render::Draw3DReplacement> near;
    std::shared_ptr<const render::Draw3DReplacement> far;
    std::array<float, 3>                             low{};
    std::array<float, 3>                             high{};
    std::array<float, 3>                             far_low{};
    std::array<float, 3>                             far_high{};
};
std::map<std::string, std::shared_ptr<const Made>> g_made;

std::shared_ptr<const Made> MadeFor(const std::string &file) {
    if (const auto found = g_made.find(file); found != g_made.end()) {
        return found->second;
    }
    data::pack_models::Identity identity;
    identity.file = file;
    const std::shared_ptr<const data::pack_models::Model> model = data::pack_models::Find(identity, {});
    std::shared_ptr<Made> made;
    if (model) {
        made = std::make_shared<Made>();
        const std::array<std::string, 2> levels = {"lod0", "lod1"};
        const auto drawings = game::pack_model_draw::Standalone(model, levels);
        made->near = drawings[0];
        made->far = drawings[1];
        const auto box = game::pack_model_draw::PlacedBox(*model, "lod0");
        made->low = box[0];
        made->high = box[1];
        const auto far_box = game::pack_model_draw::PlacedBox(*model, "lod1");
        made->far_low = far_box[0];
        made->far_high = far_box[1];
        if (made->far && (made->far_high[0] <= made->far_low[0] || made->far_high[1] <= made->far_low[1] || made->far_high[2] <= made->far_low[2])) {
            made->far.reset();
        }
        if (!made->near || made->high[0] <= made->low[0] || made->high[1] <= made->low[1] || made->high[2] <= made->low[2]) {
            std::println(stderr, "vegetation: {}: no level \"lod0\" to draw; the game's crowns are drawn", file);
            made.reset();
        }
    } else {
        std::println(stderr, "vegetation: {}: a model the game can't read; the game's crowns are drawn", file);
    }
    return g_made[file] = made;
}

// One tree's crown: where its model stands in the piece (from its own space to the piece's), and its middle and width there.
struct Placed {
    std::shared_ptr<const Made> made;
    Matrix                      fit{};
    Matrix                      far_fit{}; // its next level's, fitted by its own box
    std::array<float, 3>        middle{};
    float                       width = 0.0f;
};

// In Georama, a crown narrower than this share of its distance from the eye is drawn at its next level (lod1), where the model has one;
// walking through the town, always at its nearest (the owner, 2026-12-08: the change showed too close).
constexpr float kNearShare = 0.125f;

class Crowns final : public render::Draw3DStandIn {
public:
    std::vector<Placed> trees;

    bool Drawing(const float[4][4], const RenderInfo &) const override {
        return Wanted();
    }

    void Draw(const float model[4][4], const RenderInfo &info, int program) const override {
        Matrix drawing{};
        std::memcpy(drawing.data(), model, sizeof(drawing));
        const bool georama = world::InGeorama();
        for (const Placed &tree : trees) {
            const std::array<float, 3> &m = tree.middle;
            const float dx = drawing[0] * m[0] + drawing[4] * m[1] + drawing[8] * m[2] + drawing[12] - info.view_position[0];
            const float dy = drawing[1] * m[0] + drawing[5] * m[1] + drawing[9] * m[2] + drawing[13] - info.view_position[1];
            const float dz = drawing[2] * m[0] + drawing[6] * m[1] + drawing[10] * m[2] + drawing[14] - info.view_position[2];
            const bool   near = !georama || tree.width >= kNearShare * std::sqrt(dx * dx + dy * dy + dz * dz) || !tree.made->far;
            const Matrix at = data::pack_models::Multiply(drawing, near ? tree.fit : tree.far_fit);
            float        placed[4][4];
            std::memcpy(placed, at.data(), sizeof(placed));
            (near ? tree.made->near : tree.made->far)->Draw(placed, info, program);
        }
    }
};

bool Within(const float uv[2], const std::array<float, 4> &region) {
    constexpr float kSlack = 1.0f / 64.0f; // the cards' corners sit on the region's edge, give or take a few texels (the game's padding)
    return uv[0] >= region[0] - kSlack && uv[0] <= region[2] + kSlack && uv[1] >= region[1] - kSlack && uv[1] <= region[3] + kSlack;
}

struct Box {
    std::array<float, 3> low{std::numeric_limits<float>::max(), std::numeric_limits<float>::max(), std::numeric_limits<float>::max()};
    std::array<float, 3> high{std::numeric_limits<float>::lowest(), std::numeric_limits<float>::lowest(), std::numeric_limits<float>::lowest()};
    void Add(const float p[3]) {
        for (int a = 0; a < 3; a++) {
            low[a] = std::min(low[a], p[a]);
            high[a] = std::max(high[a], p[a]);
        }
    }
    void Merge(const Box &other) {
        for (int a = 0; a < 3; a++) {
            low[a] = std::min(low[a], other.low[a]);
            high[a] = std::max(high[a], other.high[a]);
        }
    }
    bool Overlaps(const Box &other) const {
        for (int a = 0; a < 3; a++) {
            if (high[a] < other.low[a] || other.high[a] < low[a]) {
                return false;
            }
        }
        return true;
    }
};

// From the model's own space to the piece's (both +y up): its box onto the tree's cards' box.
Matrix Fit(const std::array<float, 3> &model_low, const std::array<float, 3> &model_high, const Box &tree) {
    const Box made{model_low, model_high};
    float sx = (tree.high[0] - tree.low[0]) / (made.high[0] - made.low[0]);
    const float sy = (tree.high[1] - tree.low[1]) / (made.high[1] - made.low[1]);
    float sz = (tree.high[2] - tree.low[2]) / (made.high[2] - made.low[2]);
    // Cards all in one upright plane say nothing of the crown's depth across it: a crown at least half as deep as it is wide (an oval one as
    // the game's cards make it).
    sx = std::max(sx, 0.5f * sz);
    sz = std::max(sz, 0.5f * sx);
    const float mx = 0.5f * (made.low[0] + made.high[0]);
    const float mz = 0.5f * (made.low[2] + made.high[2]);
    const float tx = 0.5f * (tree.low[0] + tree.high[0]);
    const float tz = 0.5f * (tree.low[2] + tree.high[2]);
    // x' = tx + sx (x - mx); y' = the tree's bottom + sy (y - the model's bottom); z' = tz + sz (z - mz).
    Matrix m{};
    m[0] = sx;
    m[5] = sy;
    m[10] = sz;
    m[15] = 1.0f;
    m[12] = tx - sx * mx;
    m[13] = tree.low[1] - sy * made.low[1];
    m[14] = tz - sz * mz;
    return m;
}

} // namespace

void SetRules(std::vector<Rule> rules) {
    const std::scoped_lock guard(g_lock);
    g_rules = std::move(rules);
}

std::vector<Rule> Rules() {
    const std::scoped_lock guard(g_lock);
    return g_rules;
}

std::vector<Tree> SplitCards(render::Draw3DVisual &visual, std::span<const Rule> rules, const std::function<std::string(int)> &picture_of) {
    if (rules.empty() || visual.immediate || visual.strips.empty() || visual.indices.empty()) {
        return {};
    }
    // The rules of each strip's picture (one picture may hold several crowns), by its texture.
    std::vector<std::vector<int>>      rules_of(visual.strips.size());
    std::map<int, std::vector<int>>    by_texture;
    bool                               any = false;
    for (std::size_t s = 0; s < visual.strips.size(); s++) {
        const render::Draw3DStrip &strip = visual.strips[s];
        if (strip.texture < 0 || strip.own_texture) {
            continue;
        }
        auto found = by_texture.find(strip.texture);
        if (found == by_texture.end()) {
            const std::string picture = picture_of(strip.texture);
            std::vector<int>  of;
            for (std::size_t r = 0; r < rules.size(); r++) {
                if (rules[r].picture == picture) {
                    of.push_back(static_cast<int>(r));
                }
            }
            found = by_texture.emplace(strip.texture, std::move(of)).first;
        }
        rules_of[s] = found->second;
        any = any || !found->second.empty();
    }
    if (!any) {
        return {};
    }
    // Each strip's triangles split: the rest where they were, the crown's cards after them in a strip of their own, stood in.
    std::vector<std::uint32_t>       indices;
    std::vector<render::Draw3DStrip> strips;
    std::vector<std::int32_t>        materials;
    std::vector<Box>                 cards;
    std::vector<int>                 card_rule;
    indices.reserve(visual.indices.size());
    for (std::size_t s = 0; s < visual.strips.size(); s++) {
        const render::Draw3DStrip &strip = visual.strips[s];
        const std::int32_t         material = s < visual.mdt_materials.size() ? visual.mdt_materials[s] : -1;
        std::vector<std::uint32_t> crown;
        render::Draw3DStrip        kept = strip;
        kept.first_index = static_cast<std::uint32_t>(indices.size());
        for (std::uint32_t i = strip.first_index; i + 2 < strip.first_index + strip.index_count; i += 3) {
            const std::uint32_t corner[3] = {visual.indices[i], visual.indices[i + 1], visual.indices[i + 2]};
            int                 card = -1; // the rule whose region holds every corner
            for (const int r : rules_of[s]) {
                if (std::ranges::all_of(corner, [&](std::uint32_t v) {
                        return v < visual.vertices.size() && Within(visual.vertices[v].uv, rules[static_cast<std::size_t>(r)].region);
                    })) {
                    card = r;
                    break;
                }
            }
            if (card >= 0) {
                crown.insert(crown.end(), corner, corner + 3);
                Box box;
                for (const std::uint32_t v : corner) {
                    box.Add(visual.vertices[v].position);
                }
                cards.push_back(box);
                card_rule.push_back(card);
            } else {
                indices.insert(indices.end(), corner, corner + 3);
            }
        }
        kept.index_count = static_cast<std::uint32_t>(indices.size()) - kept.first_index;
        if (kept.index_count > 0 || crown.empty()) {
            strips.push_back(kept);
            materials.push_back(material);
        }
        if (!crown.empty()) {
            render::Draw3DStrip cut = strip;
            cut.first_index = static_cast<std::uint32_t>(indices.size());
            cut.index_count = static_cast<std::uint32_t>(crown.size());
            cut.stood_in = true;
            indices.insert(indices.end(), crown.begin(), crown.end());
            strips.push_back(cut);
            materials.push_back(material);
        }
    }
    if (cards.empty()) {
        return {};
    }
    // Trees: cards whose boxes overlap, gathered until none more join, whichever crowns they show (a tree's crown on top and another's
    // under it, as Norune's), each tree the crown of the most of its cards.
    std::vector<int> tree_of(cards.size());
    std::iota(tree_of.begin(), tree_of.end(), 0);
    const auto root = [&](int c) {
        while (tree_of[static_cast<std::size_t>(c)] != c) {
            c = tree_of[static_cast<std::size_t>(c)] = tree_of[static_cast<std::size_t>(tree_of[static_cast<std::size_t>(c)])];
        }
        return c;
    };
    for (std::size_t a = 0; a < cards.size(); a++) {
        for (std::size_t b = a + 1; b < cards.size(); b++) {
            if (cards[a].Overlaps(cards[b])) {
                tree_of[static_cast<std::size_t>(root(static_cast<int>(a)))] = root(static_cast<int>(b));
            }
        }
    }
    std::map<int, Tree>                trees;
    std::map<int, std::map<int, int>>  votes; // each tree's cards by their crown
    for (std::size_t c = 0; c < cards.size(); c++) {
        Tree &tree = trees[root(static_cast<int>(c))];
        votes[root(static_cast<int>(c))][card_rule[c]]++;
        if (tree.rule < 0) {
            tree.low = cards[c].low;
            tree.high = cards[c].high;
            tree.rule = card_rule[c];
        }
        for (int a = 0; a < 3; a++) {
            tree.low[a] = std::min(tree.low[a], cards[c].low[a]);
            tree.high[a] = std::max(tree.high[a], cards[c].high[a]);
        }
    }
    visual.indices = std::move(indices);
    visual.strips = std::move(strips);
    if (!visual.mdt_materials.empty()) {
        visual.mdt_materials = std::move(materials);
    }
    std::vector<Tree> found;
    for (auto &[r, tree] : trees) {
        tree.rule = std::ranges::max_element(votes[r], {}, [](const auto &vote) { return vote.second; })->first;
        found.push_back(tree);
    }
    return found;
}

void Find(render::Draw3DVisual &visual) {
    const std::scoped_lock guard(g_lock);
    if (g_rules.empty() || visual.immediate || visual.strips.empty() || visual.indices.empty()) {
        return;
    }
    // The rules of the pictures this visual shows, their models read (once, at the first piece showing one): where one can't be, its crowns
    // stay the game's.
    std::map<int, std::string> pictures;
    for (const render::Draw3DStrip &strip : visual.strips) {
        if (strip.texture >= 0 && !strip.own_texture && !pictures.contains(strip.texture)) {
            pictures.emplace(strip.texture, render::PortTexturePicture(strip.texture));
        }
    }
    std::vector<Rule> usable;
    for (const Rule &rule : g_rules) {
        if (std::ranges::any_of(pictures, [&](const auto &shown) { return shown.second == rule.picture; }) && MadeFor(rule.model)) {
            usable.push_back(rule);
        }
    }
    if (usable.empty()) {
        return;
    }
    const std::vector<Tree> trees = SplitCards(visual, usable, [&](int texture) { return pictures.at(texture); });
    if (trees.empty()) {
        return;
    }
    auto crowns = std::make_shared<Crowns>();
    for (const Tree &tree : trees) {
        const Rule &rule = usable[static_cast<std::size_t>(tree.rule)];
        const Box   box{tree.low, tree.high};
        crowns->trees.push_back({.made = MadeFor(rule.model),
                                 .fit = Fit(MadeFor(rule.model)->low, MadeFor(rule.model)->high, box),
                                 .far_fit = Fit(MadeFor(rule.model)->far_low, MadeFor(rule.model)->far_high, box),
                                 .middle = {0.5f * (box.low[0] + box.high[0]), 0.5f * (box.low[1] + box.high[1]), 0.5f * (box.low[2] + box.high[2])},
                                 .width = std::max(box.high[0] - box.low[0], box.high[2] - box.low[2])});
        if (Tracing()) {
            std::println(stderr, "crowns: a tree of {} ({:.2f} {:.2f} {:.2f} {:.2f}) at ({:.1f} {:.1f} {:.1f}) to ({:.1f} {:.1f} {:.1f})", rule.picture, rule.region[0],
                         rule.region[1], rule.region[2], rule.region[3], box.low[0], box.low[1], box.low[2], box.high[0], box.high[1], box.high[2]);
        }
    }
    visual.stand_in = std::move(crowns);
}

} // namespace dc::game::crowns
