#include "game/foot_ik.hpp"

#include <libvu0.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <format>
#include <initializer_list>
#include <limits>
#include <numbers>
#include <print>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include "character.hpp"
#include "collision.hpp"
#include "frame.hpp"
#include "gameutil.hpp"
#include "mathutil.hpp"
#include "platform/config.hpp"

namespace dc::game::foot_ik {

namespace {

// A body's planting, for the four bodies the owner set out (2026-12-28). Lengths are in the leg's own length (thigh and shin; Toan's is
// about 6.5 of the game's units, a child villager's about 4.5), so a smaller body reaches and lifts as far for its size. Male and female
// share their numbers until play says otherwise; a person's model is taken as a child's by its leg's length. Monsters have a body of their
// own, a grown body's numbers for now (a small monster's legs are short without being a child's).
struct Profile {
    const char *name;
    float       most_lift;  // the most a foot is lifted or lowered, and the body lowered
    float       look_above; // the ground is looked for from this far over the feet
    float       look_depth; // down this far
    float       raised;     // an ankle this far over where it stands planted is in the air
    float       up_share;   // the share of the gap to its ground a planted foot closes a tick rising,
    float       down_share; // and falling (a foot lifts sooner than it settles, so it never sinks into a step)
    float       air_share;  // the share of those a foot in the air closes (it follows the ground under it more loosely)
    float       least_knee; // degrees between thigh and shin, folded no tighter
    float       most_tilt;  // degrees a planted foot tilts to the slope at the most (stairs are ramps to the walk, their treads flat)
};

constexpr std::array<Profile, 5> kProfiles = {
    {
     {"adult male", 0.62f, 0.92f, 2.15f, 0.22f, 0.5f, 0.3f, 0.6f, 35.0f, 12.0f},
     {"adult female", 0.62f, 0.92f, 2.15f, 0.22f, 0.5f, 0.3f, 0.6f, 35.0f, 12.0f},
     {"child male", 0.66f, 0.92f, 2.15f, 0.26f, 0.6f, 0.35f, 0.6f, 30.0f, 15.0f},
     {"child female", 0.66f, 0.92f, 2.15f, 0.26f, 0.6f, 0.35f, 0.6f, 30.0f, 15.0f},
     {"creature", 0.62f, 0.92f, 2.15f, 0.22f, 0.5f, 0.3f, 0.6f, 35.0f, 12.0f},
     }
};
constexpr int kAdultProfile = 0;
constexpr int kChildProfile = 2;
constexpr int kCreatureProfile = 4;
// A person's leg shorter than this is a child's.
constexpr float kChildLeg = 5.0f;
// A leg as the model stands, its ankle at least this far from its hip in its length: a leg folded tighter (a tail, a curled arm) isn't
// one to stand on.
constexpr float kLeastStraight = 0.55f;
// Another leg off the same joint as the two, its ankle this near theirs in the leg's length, makes a body of more than two legs, left as
// posed (four legs need the body tipped to the slope, which this doesn't do).
constexpr float kMoreLegsNear = 0.35f;
// Ticks between looks for legs that didn't stand as the model was first posed.
constexpr int kLookAgainTicks = 15;
// Looks for those, at the most: about three seconds, a monster's waking or appearing.
constexpr int kLooksAgain = 12;
// How far the planted height creeps back up a tick, in the leg's length.
constexpr float kPlantedCreep = 0.002f;
// The ticks the whole eases in or out over.
constexpr float kEaseTicks = 8.0f;
// The steepest ground a foot stands on: 60 degrees (a wall or a step's face isn't ground).
constexpr float kLeastUp = 0.5f;
// How far the character may be from where its walk gathered the ground and the ground still be taken as under it: further (a door's
// jump, an event's walk) and the feet ease back to the motion's.
constexpr float kGroundReach = 4.0f;
constexpr float kDegrees = std::numbers::pi_v<float> / 180.0f;

Vec3 Sub(const Vec3 &a, const Vec3 &b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }

Vec3 Add(const Vec3 &a, const Vec3 &b) { return {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; }

Vec3 Scale(const Vec3 &a, float s) { return {a[0] * s, a[1] * s, a[2] * s}; }

float Dot(const Vec3 &a, const Vec3 &b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

Vec3 Cross(const Vec3 &a, const Vec3 &b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }

float Length(const Vec3 &a) { return std::sqrt(Dot(a, a)); }

// a turned about the unit `axis` by `angle` (Rodrigues).
Vec3 Turn(const Vec3 &a, const Vec3 &axis, float angle) {
    const float c = std::cos(angle);
    const float s = std::sin(angle);
    return Add(Add(Scale(a, c), Scale(Cross(axis, a), s)), Scale(axis, Dot(axis, a) * (1.0f - c)));
}

Vec3 Column(const sceVu0FMATRIX m, int i) { return {m[i][0], m[i][1], m[i][2]}; }

void SetColumn(sceVu0FMATRIX m, int i, const Vec3 &v) {
    m[i][0] = v[0];
    m[i][1] = v[1];
    m[i][2] = v[2];
}

Vec3 WorldPosition(CFrame *frame) {
    sceVu0FMATRIX world;
    frame->GetLWMatrix(world);
    return Column(world, 3);
}

// The inverse of an affine matrix, scaled or mirrored as well as turned (sceVu0InversMatrix only transposes the turn). False where it
// has none (a scale of 0).
bool Invert(const sceVu0FMATRIX m, sceVu0FMATRIX out) {
    // a(r, c) = m[c][r]: the columns are the axes.
    const float a00 = m[0][0], a01 = m[1][0], a02 = m[2][0];
    const float a10 = m[0][1], a11 = m[1][1], a12 = m[2][1];
    const float a20 = m[0][2], a21 = m[1][2], a22 = m[2][2];
    const float c00 = a11 * a22 - a12 * a21;
    const float c01 = a12 * a20 - a10 * a22;
    const float c02 = a10 * a21 - a11 * a20;
    const float det = a00 * c00 + a01 * c01 + a02 * c02;
    if (!(std::abs(det) > 1e-12f)) {
        return false;
    }
    const float k = 1.0f / det;
    // inverse(r, c) = cofactor(c, r) / det, written back column by column.
    const float i00 = c00 * k, i01 = (a02 * a21 - a01 * a22) * k, i02 = (a01 * a12 - a02 * a11) * k;
    const float i10 = c01 * k, i11 = (a00 * a22 - a02 * a20) * k, i12 = (a02 * a10 - a00 * a12) * k;
    const float i20 = c02 * k, i21 = (a01 * a20 - a00 * a21) * k, i22 = (a00 * a11 - a01 * a10) * k;
    const float t0 = m[3][0], t1 = m[3][1], t2 = m[3][2];
    out[0][0] = i00, out[0][1] = i10, out[0][2] = i20, out[0][3] = 0.0f;
    out[1][0] = i01, out[1][1] = i11, out[1][2] = i21, out[1][3] = 0.0f;
    out[2][0] = i02, out[2][1] = i12, out[2][2] = i22, out[2][3] = 0.0f;
    out[3][0] = -(i00 * t0 + i01 * t1 + i02 * t2);
    out[3][1] = -(i10 * t0 + i11 * t1 + i12 * t2);
    out[3][2] = -(i20 * t0 + i21 * t1 + i22 * t2);
    out[3][3] = 1.0f;
    return true;
}

// A frame's world matrix replaced: its local worked out under its parent's world.
void SetWorld(CFrame *frame, sceVu0FMATRIX world) {
    sceVu0FMATRIX parent;
    sceVu0FMATRIX inverse;
    sceVu0FMATRIX local;
    if (frame->parent == nullptr) {
        frame->SetTransMatrix(world);
        return;
    }
    frame->parent->GetLWMatrix(parent);
    if (!Invert(parent, inverse)) {
        return;
    }
    MulMatrix(local, inverse, world);
    frame->SetTransMatrix(local);
}

// The turn in the world, about `from`, that points a bone from `from` towards `to_now` towards `to_want`. False where there's none to
// make.
bool Aim(const Vec3 &from, const Vec3 &to_now, const Vec3 &to_want, sceVu0FMATRIX turn) {
    const Vec3  now = Sub(to_now, from);
    const Vec3  want = Sub(to_want, from);
    const float lengths = Length(now) * Length(want);
    if (!(lengths > 1e-6f)) {
        return false;
    }
    const Vec3  axis_raw = Cross(now, want);
    const float sin_angle = Length(axis_raw) / lengths;
    const float cos_angle = Dot(now, want) / lengths;
    if (!(sin_angle > 1e-6f)) {
        return false;
    }
    const Vec3  axis = Scale(axis_raw, 1.0f / Length(axis_raw));
    const float angle = std::atan2(sin_angle, cos_angle);
    for (int i = 0; i < 3; ++i) {
        Vec3 unit{};
        unit[i] = 1.0f;
        SetColumn(turn, i, Turn(unit, axis, angle));
        turn[i][3] = 0.0f;
    }
    // Moved so `from` stays where it is.
    const Vec3 turned = Turn(from, axis, angle);
    SetColumn(turn, 3, Sub(from, turned));
    turn[3][3] = 1.0f;
    return true;
}

bool HangsFrom(const CFrame *joint, const CFrame *above) {
    for (const CFrame *at = joint->parent; at != nullptr; at = at->parent) {
        if (at == above) {
            return true;
        }
    }
    return false;
}

bool NameIs(const CFrame *frame, std::string_view name) {
    return std::string_view(frame->name, strnlen(frame->name, sizeof frame->name)) == name;
}

std::string_view Name(const CFrame *frame) {
    return {frame->name, strnlen(frame->name, sizeof frame->name)};
}

template <typename Visit>
void Each(CFrame *frame, Visit &&visit) {
    for (CFrame *at = frame; at != nullptr; at = at->brother) {
        visit(at);
        if (at->child != nullptr) {
            Each(at->child, visit);
        }
    }
}

// `root` and all that hangs from it (not its brothers).
template <typename Visit>
void Tree(CFrame *root, Visit &&visit) {
    visit(root);
    if (root->child != nullptr) {
        Each(root->child, visit);
    }
}

CFrame *Find(CFrame *root, std::string_view name) {
    CFrame *found = nullptr;
    Each(root, [&](CFrame *frame) {
        if (found == nullptr && NameIs(frame, name)) {
            found = frame;
        }
    });
    return found;
}

struct Leg {
    CFrame *thigh = nullptr; // the hip joint
    CFrame *shin = nullptr;  // the knee
    CFrame *ankle = nullptr; // where the foot meets the leg
    CFrame *foot = nullptr;  // the foot's own joint, kept facing as the motion has it (may be null)
    CFrame *toe = nullptr;   // a toe of its own, where a rig names one apart from the ankle (may be null)

    // The leg's joints down it: hip, knee, ankle, the foot where it's a joint of its own, the toe.
    std::array<CFrame *, 5> Parts() const { return {thigh, shin, ankle, foot != ankle ? foot : nullptr, toe != ankle ? toe : nullptr}; }
};

struct Rig {
    bool               found = false;
    bool               bent = false; // none found, but some leg didn't stand as posed (a crouch, a monster's waking): looked for again
    std::array<Leg, 2> legs{};
};

int Depth(const CFrame *frame) {
    int depth = 0;
    for (const CFrame *at = frame->parent; at != nullptr; at = at->parent) {
        ++depth;
    }
    return depth;
}

// A joint's name is its side's (0 left, 1 right) and `word`'s: l_upleg, lupleg, Lupleg or upleg_l, with a _N after it or without (the
// monsters' rigs name their legs all these ways).
bool NamedAs(std::string_view name, int side, std::string_view word) {
    static constexpr std::array<std::array<std::string_view, 3>, 2> kBefore = {
        {{"l_", "l", "L"}, {"r_", "r", "R"}}
    };
    static constexpr std::array<std::string_view, 2> kAfter = {"_l", "_r"};
    const std::size_t                                under = name.rfind('_');
    if (under != std::string_view::npos && under + 1 < name.size() &&
        std::ranges::all_of(name.substr(under + 1), [](char c) { return c >= '0' && c <= '9'; })) {
        name = name.substr(0, under);
    }
    for (const std::string_view before : kBefore[side]) {
        if (name.size() == before.size() + word.size() && name.starts_with(before) && name.ends_with(word)) {
            return true;
        }
    }
    return name.size() == word.size() + kAfter[side].size() && name.starts_with(word) && name.ends_with(kAfter[side]);
}

// The first joint in the model named for `side` and the first of `words` that names one.
CFrame *Named(CFrame *root, int side, std::initializer_list<std::string_view> words) {
    for (const std::string_view word : words) {
        CFrame *found = nullptr;
        Tree(root, [&](CFrame *frame) {
            if (found == nullptr && NamedAs(Name(frame), side, word)) {
                found = frame;
            }
        });
        if (found != nullptr) {
            return found;
        }
    }
    return nullptr;
}

float LegLength(const Leg &leg) {
    return Length(Sub(WorldPosition(leg.shin), WorldPosition(leg.thigh))) + Length(Sub(WorldPosition(leg.ankle), WorldPosition(leg.shin)));
}

// A leg to stand on as the model stands: its ankle below its hip, and not folded up as a tail or a curled arm is.
bool Stands(const Leg &leg) {
    const Vec3  hip = WorldPosition(leg.thigh);
    const Vec3  ankle = WorldPosition(leg.ankle);
    const float length = LegLength(leg);
    return ankle[1] < hip[1] && length > 1e-4f && Length(Sub(ankle, hip)) >= kLeastStraight * length;
}

// The legs, by their names: upleg (or momo), leg (sune, hiza) and foot, or the toe where there's no foot (Ruby, Osmond, most villagers,
// many monsters); or Softimage's chains, jntN_1 (thigh) over jntN_2 (shin) over effN (ankle), a jntM_1 (the foot) under it (the party,
// some villagers and monsters). Of the chains, the two nearest the root, the legs hanging off the hips where the arms hang off a chest
// further down, the lower ankles first among those as near: not by the pose alone, which can hang an arm lower than a raised knee. The
// two in the model's own order, so a leg keeps its place from tick to tick. A named leg's parts needn't hang from each other: many
// monsters' are each keyed under the body, and planting carries them along (TurnParts). A body with more than two chains off one joint
// (a mount) is left as posed.
Rig FindRig(CFrame *root) {
    Rig rig;
    int named = 0;
    for (int side = 0; side < 2; ++side) {
        Leg leg{Named(root, side, {"upleg", "momo"}), Named(root, side, {"leg", "sune", "hiza"}), Named(root, side, {"foot"}), nullptr,
                Named(root, side, {"toe"})};
        if (leg.ankle == nullptr) {
            leg.ankle = leg.toe;
        }
        leg.foot = leg.ankle;
        if (leg.thigh != nullptr && leg.shin != nullptr && leg.ankle != nullptr) {
            if (Stands(leg)) {
                rig.legs[named++] = leg;
            } else {
                rig.bent = true;
            }
        }
    }
    if (named == 2) {
        rig.found = true;
        rig.bent = false;
        return rig;
    }

    struct Chain {
        int   depth = 0;
        float end_y = 0.0f;
        float length = 0.0f;
        int   order = 0;
        Leg   leg;
    };

    std::vector<Chain> chains;
    int                order = 0;
    int                least_bent_depth = std::numeric_limits<int>::max(); // of the chains that didn't stand
    Tree(root, [&](CFrame *frame) {
        ++order;
        const std::string_view name = Name(frame);
        if (!name.starts_with("jnt") || !name.ends_with("_1")) {
            return;
        }
        const std::string number(name.substr(3, name.size() - 5));
        CFrame           *shin = frame->child != nullptr ? Find(frame->child, "jnt" + number + "_2") : nullptr;
        CFrame           *ankle = shin != nullptr && shin->child != nullptr ? Find(shin->child, "eff" + number) : nullptr;
        if (ankle == nullptr) {
            return;
        }
        CFrame *foot = nullptr;
        if (ankle->child != nullptr) {
            Each(ankle->child, [&](CFrame *under) {
                const std::string_view under_name = Name(under);
                if (foot == nullptr && under_name.starts_with("jnt") && under_name.ends_with("_1")) {
                    foot = under;
                }
            });
        }
        const Leg leg{frame, shin, ankle, foot, nullptr};
        if (!Stands(leg)) {
            least_bent_depth = std::min(least_bent_depth, Depth(frame));
            return;
        }
        chains.push_back({.depth = Depth(frame), .end_y = WorldPosition(ankle)[1], .length = LegLength(leg), .order = order, .leg = leg});
    });
    std::ranges::sort(chains, [](const Chain &a, const Chain &b) { return a.depth != b.depth ? a.depth < b.depth : a.end_y < b.end_y; });
    if (chains.size() < 2) {
        // A chain that didn't stand is looked for again only where legs would be, no deeper than the one that stood (an arm off a chest
        // further down is no leg however it's posed).
        rig.bent = rig.bent || (least_bent_depth != std::numeric_limits<int>::max() &&
                                least_bent_depth <= (chains.empty() ? std::numeric_limits<int>::max() : chains[0].depth));
        return rig;
    }
    if (chains.size() > 2 && chains[2].depth == chains[1].depth &&
        chains[2].end_y - std::max(chains[0].end_y, chains[1].end_y) < kMoreLegsNear * chains[0].length) {
        return rig;
    }
    if (chains[0].order > chains[1].order) {
        std::swap(chains[0], chains[1]);
    }
    rig.legs = {chains[0].leg, chains[1].leg};
    rig.found = true;
    rig.bent = false;
    return rig;
}

using Local = std::array<float, 16>;

struct State {
    CFrame        *frame = nullptr;  // the model the rig was found on
    CFrame        *shadow = nullptr; // its shadow model, once the shadow has been posed
    Rig            rig;
    const Profile *profile = &kProfiles[0];
    bool           creature = false; // a monster's body
    int            look_again = 0;   // ticks until legs that didn't stand as posed are looked for again
    int            looks_left = kLooksAgain;
    float          leg = 0.0f;     // the leg's length (thigh and shin)
    float          planted = 1e9f; // the ankle's height over the feet as it stands planted: the lowest the motions have put it
    float          weight = 0.0f;
    float          lift[2] = {};
    // Each foot's last stance and ground slope, kept as planting eases out after its ground is lost (a jump, a ledge), so the tilt eases
    // out with the lift rather than dropping at once.
    float stance[2] = {};
    Vec3  slope_normal[2] = {
        {0.0f, 1.0f, 0.0f},
        {0.0f, 1.0f, 0.0f}
    };
    // The changed joints' names and new locals, for the shadow model's joints of the same names.
    std::vector<std::pair<std::string, Local>> edits;
};

// Made on first use: global characters (the dungeon map's) are reset, and so forget theirs, before this file's globals are made.
std::unordered_map<const CCharacter *, State> &States() {
    static std::unordered_map<const CCharacter *, State> states;
    return states;
}

// The ground each character's walk handed over: the polygons, CheckHitVertical's mode, where it stood, and whose body it is.
struct Ground {
    std::vector<CCPoly> polys;
    int                 mode = 1;
    Vec3                at{};
    Body                body = Body::kPerson;
};

// A joint planting changed, its local as the motion left it, and its name.
struct KeptJoint {
    CFrame     *joint = nullptr;
    Local       local{};
    std::string name;
};

using KeptList = std::vector<KeptJoint>;

// The joints planting changed on each model (a character's own or its shadow), with their locals as the motion left them, put back before
// the model is posed again so that a joint the motion doesn't key isn't moved again on top. By the model, not the character: monsters of a
// kind share theirs, each posing and drawing it in turn, so whichever poses it next first undoes the last planting on it.
std::unordered_map<const CFrame *, KeptList> &KeptOn() {
    static std::unordered_map<const CFrame *, KeptList> kept;
    return kept;
}

std::unordered_map<const CCharacter *, Ground> &Grounds() {
    static std::unordered_map<const CCharacter *, Ground> grounds;
    return grounds;
}

struct Scope {
    CCharacter *character = nullptr;
    CFrame     *frame = nullptr;
    bool        shadow = false;
};

Scope g_scope;

// The highest ground under `at` from `above` over the feet down `depth`: CheckHitVertical's walk over the polygons, held to that depth and
// to polygons flat enough to stand on (their normals may face either way, as the walk's do), with its normal turned up.
bool GroundUnder(const Ground &ground, const Vec3 &at, float feet_y, float above, float depth, float &ground_y, Vec3 &normal) {
    sceVu0FVECTOR from = {at[0], feet_y + above, at[2], 1.0f};
    sceVu0FVECTOR to = {at[0], feet_y + above - depth, at[2], 1.0f};
    bool          found = false;
    for (const CCPoly &poly : ground.polys) {
        if ((poly.attr.ignore_mask & ground.mode) != 0) {
            continue;
        }
        const float length = std::hypot(poly.normal[0], poly.normal[1], poly.normal[2]);
        if (!(std::abs(poly.normal[1]) > kLeastUp * length)) {
            continue;
        }
        // Under the foot at all: its corners round it (the copy below only for those).
        const float least_x = std::min({poly.vertex[0][0], poly.vertex[1][0], poly.vertex[2][0]});
        const float most_x = std::max({poly.vertex[0][0], poly.vertex[1][0], poly.vertex[2][0]});
        const float least_z = std::min({poly.vertex[0][2], poly.vertex[1][2], poly.vertex[2][2]});
        const float most_z = std::max({poly.vertex[0][2], poly.vertex[1][2], poly.vertex[2][2]});
        if (at[0] < least_x || at[0] > most_x || at[2] < least_z || at[2] > most_z) {
            continue;
        }
        sceVu0FVECTOR hit = {};
        CCPoly        copy = poly;
        if (!IntersectionPoint_line_poly3(from, to, copy.vertex[0], copy.vertex[1], copy.vertex[2], copy.normal, hit)) {
            continue;
        }
        if (hit[1] < from[1] && hit[1] >= to[1] && (!found || hit[1] > ground_y)) {
            ground_y = hit[1];
            const float up = poly.normal[1] < 0.0f ? -1.0f / length : 1.0f / length;
            normal = {poly.normal[0] * up, poly.normal[1] * up, poly.normal[2] * up};
            found = true;
        }
    }
    return found;
}

Local LocalOf(const CFrame *joint) {
    Local local{};
    std::memcpy(local.data(), joint->local, sizeof local);
    return local;
}

void SetLocal(CFrame *joint, const Local &local) {
    sceVu0FMATRIX matrix;
    std::memcpy(matrix, local.data(), sizeof matrix);
    joint->SetTransMatrix(matrix);
}

// A joint's local as the motion left it, kept before planting first changes it.
void Keep(KeptList &kept, CFrame *joint) {
    if (std::ranges::find(kept, joint, &KeptJoint::joint) == kept.end()) {
        kept.push_back({.joint = joint, .local = LocalOf(joint), .name = std::string(Name(joint))});
    }
}

// The joints kept on `model` put back, each only while it's still one of the model's own by place and name (a model loaded anew where an
// old one was, its record left from before, holds other joints).
void PutBack(CFrame *model, KeptList &kept) {
    if (kept.empty()) {
        return;
    }
    static std::vector<const CFrame *> joints;
    joints.clear();
    Tree(model, [](CFrame *joint) { joints.push_back(joint); });
    for (auto it = kept.rbegin(); it != kept.rend(); ++it) {
        if (std::ranges::find(joints, it->joint) != joints.end() && NameIs(it->joint, it->name)) {
            SetLocal(it->joint, it->local);
        }
    }
    kept.clear();
}

// `turn` (a world matrix) applied to part `from` of a leg and to the parts after it that don't hang from one already moved: a rig whose
// parts are each keyed under the body (many monsters') has its knee, foot and toe carried along by hand, as a chain's follow on their own.
void TurnParts(KeptList &kept, const std::array<CFrame *, 5> &parts, int from, const sceVu0FMATRIX turn) {
    sceVu0FMATRIX by;
    std::memcpy(by, turn, sizeof by);
    for (int i = from; i < static_cast<int>(parts.size()); ++i) {
        CFrame *part = parts[i];
        if (part == nullptr) {
            continue;
        }
        bool carried = false;
        for (int j = from; j < i && !carried; ++j) {
            carried = parts[j] != nullptr && HangsFrom(part, parts[j]);
        }
        if (carried) {
            continue;
        }
        sceVu0FMATRIX world;
        sceVu0FMATRIX moved;
        part->GetLWMatrix(world);
        MulMatrix(moved, by, world);
        Keep(kept, part);
        SetWorld(part, moved);
    }
}

// The joints the body is lowered by, moved down in the world so all that hangs from them (the weapon, a held item, the cloth, a monster's
// own parts) comes down with them: the skeleton's top joint, the one both legs hang from. Only that one: a skinned mesh beside it (the
// party's "skin") follows its bones already. A monster whose legs hang from the model's own root, its parts each keyed there, is lowered
// by all the root's joints. None where the legs don't hang from one top joint, or some part of a leg wouldn't come down with the rest
// (each foot then reaching its own ground).
void LoweredJoints(const CCharacter &character, const Rig &rig, bool creature, std::vector<CFrame *> &lowered) {
    lowered.clear();
    const auto top_of = [&](CFrame *joint) {
        while (joint != nullptr && joint->parent != character.frame) {
            joint = joint->parent;
        }
        return joint;
    };
    if (rig.legs[0].thigh->parent == character.frame && rig.legs[1].thigh->parent == character.frame) {
        if (creature) {
            for (CFrame *joint = character.frame->child; joint != nullptr; joint = joint->brother) {
                lowered.push_back(joint);
            }
        }
        return;
    }
    CFrame *top = top_of(rig.legs[0].thigh);
    if (top == nullptr || top != top_of(rig.legs[1].thigh) || top == rig.legs[0].thigh || top == rig.legs[1].thigh) {
        return;
    }
    for (const Leg &leg : rig.legs) {
        for (const CFrame *part : leg.Parts()) {
            if (part != nullptr && !HangsFrom(part, top)) {
                return;
            }
        }
    }
    lowered.push_back(top);
}

// Finds `state`'s legs on its model as posed now, and its body; says which (once, or when legs that didn't stand are found later).
void LookForLegs(const CCharacter &character, State &state) {
    const bool again = state.rig.bent;
    state.rig = FindRig(state.frame);
    Rig &rig = state.rig;
    if (!rig.found && rig.bent && (!again || --state.looks_left > 0)) {
        state.look_again = kLookAgainTicks;
        if (again) {
            return;
        }
    } else if (!rig.found) {
        rig.bent = false; // looked for long enough, or nothing left to look for: none
    }
    const bool child = !state.creature && rig.found && LegLength(rig.legs[0]) < kChildLeg;
    if (rig.found) {
        state.leg = LegLength(rig.legs[0]);
        state.profile = &kProfiles[state.creature ? kCreatureProfile : child ? kChildProfile
                                                                             : kAdultProfile];
    }
    std::vector<CFrame *> lowered;
    if (rig.found) {
        LoweredJoints(character, rig, state.creature, lowered);
    }
    const std::string lowered_by = lowered.empty()       ? std::string("nothing")
                                   : lowered.size() == 1 ? std::string(Name(lowered[0]))
                                                         : std::format("the root's {} joints", lowered.size());
    std::println(stderr, "foot_ik: {} {}", rig.found ? "legs" : rig.bent ? "no legs standing yet on"
                                                                         : "no legs found on",
                 rig.found ? std::format("{} {} {} / {} {} {}, leg {:.1f}, {}, lowered by {}", Name(rig.legs[0].thigh), Name(rig.legs[0].shin),
                                         Name(rig.legs[0].ankle), Name(rig.legs[1].thigh), Name(rig.legs[1].shin), Name(rig.legs[1].ankle),
                                         state.leg, state.creature ? "creature" : child ? "child"
                                                                                        : "adult",
                                         lowered_by)
                           : std::string(Name(state.frame)));
}

void Plant(CCharacter &character, State &state) {
    // The ground counts while the character stands near where its walk gathered it: standing still through a menu or a talk keeps the
    // feet planted; moved away without its walk (a door's jump, an event's walk) they ease back to the motion's.
    const auto found_ground = Grounds().find(&character);
    const bool ours = found_ground != Grounds().end() &&
                      std::hypot(character.pos[0] - found_ground->second.at[0], character.pos[2] - found_ground->second.at[2]) < kGroundReach &&
                      std::abs(character.pos[1] - found_ground->second.at[1]) < kGroundReach;
    const bool on = platform::ConfigGet().enhanced_cloth && ours;
    if (!on && !(state.weight > 0.0f)) {
        state.lift[0] = state.lift[1] = 0.0f;
        return;
    }
    // The character's own model placed where it stands, as its cloth's step places it, so its joints' world places are its pose's.
    character.frame->SetPosition(character.pos[0], character.pos[1], character.pos[2]);
    character.frame->SetRotation(character.rotation.x, character.rotation.y, character.rotation.z);
    const float    feet_y = character.pos[1];
    const Profile &body = *state.profile;
    const float    leg = state.leg;
    const float    most = body.most_lift * leg;

    // Each foot's ground (its height over the feet, and its slope), which it's lifted to, its swing kept over it as the motion has it;
    // and how planted the motion has it: an ankle near the height it stands planted at is on the ground, one raised a fifth of the leg
    // over it is in the air (Havok's footPlanted and footRaised heights, found from the motions themselves). A planted foot follows its
    // ground closely and tilts to its slope; one in the air follows more loosely, so a step's edge passing under it doesn't jerk it.
    std::array<float, 2> ground_lift = {0.0f, 0.0f};
    std::array<float, 2> height = {0.0f, 0.0f};
    std::array<float, 2> stance = {0.0f, 0.0f};
    std::array<Vec3, 2>  normal = {
        Vec3{0.0f, 1.0f, 0.0f},
        Vec3{0.0f, 1.0f, 0.0f}
    };
    bool grounded = on && state.rig.found && leg > 0.0f;
    for (int i = 0; i < 2 && grounded; ++i) {
        const Vec3 ankle = WorldPosition(state.rig.legs[i].ankle);
        height[i] = ankle[1] - feet_y;
        float ground_y = 0.0f;
        if (!GroundUnder(found_ground->second, ankle, feet_y, body.look_above * leg, body.look_depth * leg, ground_y, normal[i])) {
            grounded = false;
            break;
        }
        ground_lift[i] = std::clamp(ground_y - feet_y, -most, most);
    }
    if (grounded) {
        // The lowest the motions put the ankle, creeping back up a little each tick so one low pose (a fall, a kneel) doesn't stay it;
        // the walk's and the idle's planted feet pull it down again as they go.
        state.planted = std::min({state.planted + kPlantedCreep * leg, height[0], height[1]});
        for (int i = 0; i < 2; ++i) {
            stance[i] = Stance(height[i], state.planted, state.planted + body.raised * leg);
            state.stance[i] = stance[i];
            state.slope_normal[i] = normal[i];
        }
    }
    state.weight = std::clamp(state.weight + (grounded ? 1.0f : -1.0f) / kEaseTicks, 0.0f, 1.0f);
    for (int i = 0; i < 2; ++i) {
        const float target = grounded ? ground_lift[i] : 0.0f;
        const float speed = target > state.lift[i] ? body.up_share : body.down_share;
        state.lift[i] += (target - state.lift[i]) * speed * (body.air_share + (1.0f - body.air_share) * stance[i]);
    }
    if (!(state.weight > 0.0f) || !state.rig.found) {
        return;
    }
    // The body lowered to the lower foot (LoweredJoints), and the character's own place stays the walk's.
    KeptList                    &kept = KeptOn()[state.frame];
    static std::vector<CFrame *> lowered;
    LoweredJoints(character, state.rig, state.creature, lowered);
    const float drop = !lowered.empty() ? BodyDrop(state.lift[0] * state.weight, state.lift[1] * state.weight, most) : 0.0f;
    if (drop < -0.005f) {
        for (CFrame *joint : lowered) {
            sceVu0FMATRIX world;
            joint->GetLWMatrix(world);
            world[3][1] += drop;
            Keep(kept, joint);
            SetWorld(joint, world);
        }
    }
    const float turn = character.rotation.y;
    const Vec3  forward = {std::sin(turn), 0.0f, std::cos(turn)};
    for (int i = 0; i < 2; ++i) {
        const Leg                    &leg_joints = state.rig.legs[i];
        const std::array<CFrame *, 5> parts = leg_joints.Parts();
        // The ankle's lift, less what lowering the body already brought it down, and the foot's tilt to the slope while it's planted.
        const float rise = state.lift[i] * state.weight - drop;
        const Vec3 &up = state.slope_normal[i];
        const float slope = std::acos(std::clamp(up[1], -1.0f, 1.0f));
        const float tilt = std::min(slope, body.most_tilt * kDegrees) * state.stance[i] * state.weight;
        const bool  lifts = std::abs(rise) > 0.005f;
        const bool  tilts = tilt > 0.002f && leg_joints.foot != nullptr;
        if (!lifts && !tilts) {
            continue;
        }
        sceVu0FMATRIX foot_world{};
        if (leg_joints.foot != nullptr) {
            leg_joints.foot->GetLWMatrix(foot_world);
        }
        if (lifts) {
            const Vec3 hip = WorldPosition(leg_joints.thigh);
            const Vec3 knee = WorldPosition(leg_joints.shin);
            const Vec3 ankle = WorldPosition(leg_joints.ankle);
            const Vec3 target = {ankle[0], ankle[1] + rise, ankle[2]};
            Vec3       new_knee = knee;
            if (SolveKnee(hip, knee, ankle, target, forward, body.least_knee * kDegrees, new_knee)) {
                sceVu0FMATRIX turn;
                if (Aim(hip, knee, new_knee, turn)) {
                    TurnParts(kept, parts, 0, turn);
                }
                if (Aim(WorldPosition(leg_joints.shin), WorldPosition(leg_joints.ankle), target, turn)) {
                    TurnParts(kept, parts, 1, turn);
                }
            }
        }
        // The foot keeps facing as the motion has it, wherever the leg now puts it, tilted to the ground's slope as it's planted.
        if (leg_joints.foot != nullptr) {
            if (tilts) {
                const Vec3  axis_raw = Cross({0.0f, 1.0f, 0.0f}, up);
                const float axis_length = Length(axis_raw);
                if (axis_length > 1e-5f) {
                    const Vec3 axis = Scale(axis_raw, 1.0f / axis_length);
                    for (int c = 0; c < 3; ++c) {
                        SetColumn(foot_world, c, Turn(Column(foot_world, c), axis, tilt));
                    }
                }
            }
            SetColumn(foot_world, 3, WorldPosition(leg_joints.foot));
            // As a turn from where the foot is now, so a toe keyed beside it rather than under it comes along.
            sceVu0FMATRIX now;
            sceVu0FMATRIX inverse;
            sceVu0FMATRIX turn;
            leg_joints.foot->GetLWMatrix(now);
            if (Invert(now, inverse)) {
                MulMatrix(turn, foot_world, inverse);
                TurnParts(kept, parts, leg_joints.foot != leg_joints.ankle ? 3 : 2, turn);
            }
        }
    }
    for (const KeptJoint &changed : kept) {
        state.edits.emplace_back(changed.name, LocalOf(changed.joint));
    }
}

} // namespace

void ClearGround(const CCharacter *character) {
    Grounds().erase(character);
}

void SetGround(const CCharacter *character, const CCPoly *polys, int count, int mode, bool landed, const float *standing, Body body) {
    if (character == nullptr) {
        return;
    }
    // In the air (a fall, a jump), or with Physics on Original, the feet hang as the motion has them.
    if (!landed || standing == nullptr || !platform::ConfigGet().enhanced_cloth) {
        ClearGround(character);
        return;
    }
    // A model with no legs to plant keeps only where it stood (its polygons are no use to it), unless its legs are to be looked for again.
    const auto known = States().find(character);
    const bool legless = known != States().end() && known->second.frame != nullptr && !known->second.rig.found && !known->second.rig.bent;
    Ground    &ground = Grounds()[character];
    if (legless) {
        ground.polys.clear();
    } else {
        ground.polys.assign(polys, polys + std::max(count, 0));
    }
    ground.mode = mode;
    ground.at = {standing[0], standing[1], standing[2]};
    ground.body = body;
}

ScopedPose::ScopedPose(CCharacter *character, CFrame *frame, bool shadow) {
    g_scope = {.character = character, .frame = frame, .shadow = shadow};
    // The joints the last planting on this model changed (this character's or another's sharing it) put back as the motion left them,
    // before the motion poses it again.
    if (frame != nullptr) {
        if (const auto found = KeptOn().find(frame); found != KeptOn().end()) {
            PutBack(frame, found->second);
        }
    }
}

ScopedPose::~ScopedPose() {
    g_scope = {};
}

void Apply(CFrame *frame) {
    if (g_scope.character == nullptr || g_scope.frame != frame || frame == nullptr) {
        return;
    }
    // Only a character whose walk gave its ground (another without one keeps its pose, and no state).
    if (!Grounds().contains(g_scope.character) && !States().contains(g_scope.character)) {
        return;
    }
    State &state = States()[g_scope.character];
    if (g_scope.shadow) {
        state.shadow = frame;
        if (state.edits.empty()) {
            return;
        }
        KeptList &kept = KeptOn()[frame];
        for (const auto &[name, local] : state.edits) {
            if (CFrame *joint = Find(frame, name)) {
                Keep(kept, joint);
                SetLocal(joint, local);
            }
        }
        return;
    }
    state.edits.clear();
    if (state.frame != frame) {
        state = State{};
        state.frame = frame;
        const auto ground = Grounds().find(g_scope.character);
        state.creature = ground != Grounds().end() && ground->second.body == Body::kCreature;
        LookForLegs(*g_scope.character, state);
    } else if (!state.rig.found && state.rig.bent && --state.look_again <= 0) {
        LookForLegs(*g_scope.character, state);
    }
    Plant(*g_scope.character, state);
}

bool FindLegs(CFrame *root, std::array<CFrame *, 2> &thighs) {
    const Rig rig = FindRig(root);
    thighs = {rig.legs[0].thigh, rig.legs[1].thigh};
    return rig.found;
}

void Forget(const CCharacter *character) {
    Restart(character);
    // Its models go with it: what planting kept on them goes too.
    if (character != nullptr) {
        KeptOn().erase(character->frame);
        KeptOn().erase(character->shadow_frame);
    }
}

void Restart(const CCharacter *character) {
    States().erase(character);
    Grounds().erase(character);
}

float Stance(float height, float planted, float raised) {
    if (!(raised > planted)) {
        return 1.0f;
    }
    return std::clamp((raised - height) / (raised - planted), 0.0f, 1.0f);
}

bool SolveKnee(const Vec3 &hip, const Vec3 &knee, const Vec3 &ankle, const Vec3 &target, const Vec3 &forward, float least_knee,
               Vec3 &knee_out) {
    const float upper = Length(Sub(knee, hip));
    const float lower = Length(Sub(ankle, knee));
    const Vec3  to_target = Sub(target, hip);
    float       reach = Length(to_target);
    if (!(upper > 1e-4f) || !(lower > 1e-4f) || !(reach > 1e-4f)) {
        return false;
    }
    // Folded no tighter than `least_knee` between the bones, straight at the most.
    // A knee the motion already folds tighter (a kneel, a crouch) is held to its own fold, never opened to the limit.
    const Vec3  to_hip = Sub(hip, knee);
    const Vec3  to_ankle = Sub(ankle, knee);
    const float folded = std::acos(std::clamp(Dot(to_hip, to_ankle) / (upper * lower), -1.0f, 1.0f));
    const float least = std::min(least_knee, folded);
    const float least_reach = std::sqrt(std::max(upper * upper + lower * lower - 2.0f * upper * lower * std::cos(least), 0.0f));
    reach = std::clamp(reach, std::max(std::abs(upper - lower), least_reach) + 1e-3f, upper + lower - 1e-3f);
    const Vec3 along = Scale(to_target, 1.0f / Length(to_target));
    // The plane the leg bends in now, and the side the knee is on; a leg near straight (bent less than about 2 degrees) has no plane to
    // speak of, so its knee goes forward, as a knee bends.
    const Vec3  hip_to_ankle = Sub(ankle, hip);
    const Vec3  bend = Cross(hip_to_ankle, Sub(knee, hip));
    const float bend_length = Length(bend);
    Vec3        out{};
    if (bend_length > 0.035f * Length(hip_to_ankle) * upper) {
        out = Cross(Scale(bend, 1.0f / bend_length), along);
        if (Dot(out, Sub(knee, hip)) < 0.0f) {
            out = Scale(out, -1.0f);
        }
    } else {
        out = Sub(forward, Scale(along, Dot(forward, along)));
        const float out_length = Length(out);
        if (!(out_length > 1e-4f)) {
            return false;
        }
        out = Scale(out, 1.0f / out_length);
    }
    const float a = (upper * upper - lower * lower + reach * reach) / (2.0f * reach);
    const float h = std::sqrt(std::max(upper * upper - a * a, 0.0f));
    knee_out = Add(Add(hip, Scale(along, a)), Scale(out, h));
    return true;
}

float BodyDrop(float left, float right, float most) {
    return std::clamp(std::min({left, right, 0.0f}), -most, 0.0f);
}

} // namespace dc::game::foot_ik
