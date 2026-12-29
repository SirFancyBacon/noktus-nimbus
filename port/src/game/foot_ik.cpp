#include "game/foot_ik.hpp"

#include <libvu0.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <format>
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

// How far a foot is lifted or lowered to the ground under it, and the body lowered, at most (the game's units: a character is about 20
// tall), the share of the gap a foot's lift closes a tick, and the ticks the whole eases in or out over.
constexpr float kMostLift = 4.0f;
constexpr float kLiftShare = 0.35f;
constexpr float kEaseTicks = 8.0f;
// Where the ground is looked for under a foot: from this far over the character's feet down this far, on a polygon no steeper than
// 60 degrees (a wall or a step's face isn't ground).
constexpr float kLookAbove = 6.0f;
constexpr float kLookDepth = 14.0f;
constexpr float kLeastUp = 0.5f;
// How far the character may be from where its walk gathered the ground and the ground still be taken as under it: further (a door's
// jump, an event's walk) and the feet ease back to the motion's.
constexpr float kGroundReach = 4.0f;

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

// A joint turned in the world so its bone, from `from` towards `to_now`, points towards `to_want`, about the joint's own place.
void Aim(CFrame *joint, const Vec3 &from, const Vec3 &to_now, const Vec3 &to_want) {
    const Vec3  now = Sub(to_now, from);
    const Vec3  want = Sub(to_want, from);
    const float lengths = Length(now) * Length(want);
    if (!(lengths > 1e-6f)) {
        return;
    }
    const Vec3  axis_raw = Cross(now, want);
    const float sin_angle = Length(axis_raw) / lengths;
    const float cos_angle = Dot(now, want) / lengths;
    if (!(sin_angle > 1e-6f)) {
        return;
    }
    const Vec3    axis = Scale(axis_raw, 1.0f / Length(axis_raw));
    const float   angle = std::atan2(sin_angle, cos_angle);
    sceVu0FMATRIX world;
    joint->GetLWMatrix(world);
    for (int i = 0; i < 3; ++i) {
        SetColumn(world, i, Turn(Column(world, i), axis, angle));
    }
    SetWorld(joint, world);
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
};

struct Rig {
    bool               found = false;
    std::array<Leg, 2> legs{};
};

int Depth(const CFrame *frame) {
    int depth = 0;
    for (const CFrame *at = frame->parent; at != nullptr; at = at->parent) {
        ++depth;
    }
    return depth;
}

// The legs, by their names: upleg, leg and foot (Ruby, Osmond, most villagers), or Softimage's chains, jntN_1 (thigh) over jntN_2
// (shin) over effN (ankle), a jntM_1 (the foot) under it (the party, some villagers). Of the chains, the two nearest the root, the legs
// hanging off the hips where the arms hang off a chest further down, the lower ankles first among those as near: not by the pose alone,
// which can hang an arm lower than a raised knee. The two in the model's own order, so a leg keeps its place from tick to tick.
Rig FindRig(CFrame *root) {
    Rig                         rig;
    std::array<const char *, 2> sides = {"l_", "r_"};
    int                         named = 0;
    for (int i = 0; i < 2; ++i) {
        Leg leg{Find(root, std::string(sides[i]) + "upleg"), Find(root, std::string(sides[i]) + "leg"), Find(root, std::string(sides[i]) + "foot"),
                nullptr};
        leg.foot = leg.ankle;
        if (leg.thigh != nullptr && leg.shin != nullptr && leg.ankle != nullptr) {
            rig.legs[named++] = leg;
        }
    }
    if (named == 2) {
        rig.found = true;
        return rig;
    }

    struct Chain {
        int   depth = 0;
        float end_y = 0.0f;
        int   order = 0;
        Leg   leg;
    };

    std::vector<Chain> chains;
    int                order = 0;
    Each(root, [&](CFrame *frame) {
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
        // A leg ends below its hip.
        const Vec3 hip = WorldPosition(frame);
        const Vec3 end = WorldPosition(ankle);
        if (!(end[1] < hip[1])) {
            return;
        }
        chains.push_back({
            .depth = Depth(frame), .end_y = end[1], .order = order, .leg = Leg{frame, shin, ankle, foot}
        });
    });
    if (chains.size() < 2) {
        return rig;
    }
    std::ranges::sort(chains, [](const Chain &a, const Chain &b) { return a.depth != b.depth ? a.depth < b.depth : a.end_y < b.end_y; });
    if (chains[0].order > chains[1].order) {
        std::swap(chains[0], chains[1]);
    }
    rig.legs = {chains[0].leg, chains[1].leg};
    rig.found = true;
    return rig;
}

using Local = std::array<float, 16>;

struct State {
    CFrame *frame = nullptr;  // the model the rig was found on
    CFrame *shadow = nullptr; // its shadow model, once the shadow has been posed
    Rig     rig;
    float   weight = 0.0f;
    float   lift[2] = {};
    // The joints planting changed, with their locals as the motion left them, put back before the next pose so that a joint the motion
    // doesn't key isn't moved again on top (the model's and the shadow's).
    std::vector<std::pair<CFrame *, Local>> kept;
    std::vector<std::pair<CFrame *, Local>> shadow_kept;
    // The changed joints' names and new locals, for the shadow model's joints of the same names.
    std::vector<std::pair<std::string, Local>> edits;
};

// Made on first use: global characters (the dungeon map's) are reset, and so forget theirs, before this file's globals are made.
std::unordered_map<const CCharacter *, State> &States() {
    static std::unordered_map<const CCharacter *, State> states;
    return states;
}

std::vector<CCPoly> g_ground;
int                 g_mode = 1;
bool                g_have_ground = false;
const CCharacter   *g_grounded = nullptr; // whose the ground is
Vec3                g_ground_at{};        // where the character stood as its walk gathered it

struct Scope {
    CCharacter *character = nullptr;
    CFrame     *frame = nullptr;
    bool        shadow = false;
};

Scope g_scope;

// The highest ground under `at` between kLookAbove over the feet and kLookDepth under that: CheckHitVertical's walk over the polygons,
// held to that depth and to polygons flat enough to stand on (their normals may face either way, as the walk's do).
bool GroundUnder(const Vec3 &at, float feet_y, float &ground_y) {
    if (!g_have_ground || g_ground.empty()) {
        return false;
    }
    sceVu0FVECTOR from = {at[0], feet_y + kLookAbove, at[2], 1.0f};
    sceVu0FVECTOR to = {at[0], feet_y + kLookAbove - kLookDepth, at[2], 1.0f};
    bool          found = false;
    for (CCPoly &poly : g_ground) {
        if ((poly.attr.ignore_mask & g_mode) != 0) {
            continue;
        }
        const float length = std::hypot(poly.normal[0], poly.normal[1], poly.normal[2]);
        if (!(std::abs(poly.normal[1]) > kLeastUp * length)) {
            continue;
        }
        sceVu0FVECTOR hit = {};
        if (!IntersectionPoint_line_poly3(from, to, poly.vertex[0], poly.vertex[1], poly.vertex[2], poly.normal, hit)) {
            continue;
        }
        if (hit[1] < from[1] && hit[1] >= to[1] && (!found || hit[1] > ground_y)) {
            ground_y = hit[1];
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
void Keep(std::vector<std::pair<CFrame *, Local>> &kept, CFrame *joint) {
    if (std::ranges::find(kept, joint, &std::pair<CFrame *, Local>::first) == kept.end()) {
        kept.emplace_back(joint, LocalOf(joint));
    }
}

void PutBack(std::vector<std::pair<CFrame *, Local>> &kept) {
    for (auto it = kept.rbegin(); it != kept.rend(); ++it) {
        SetLocal(it->first, it->second);
    }
    kept.clear();
}

void Plant(CCharacter &character, State &state) {
    // The ground counts while the character stands near where its walk gathered it: standing still through a menu or a talk keeps the
    // feet planted; moved away without its walk (a door's jump, an event's walk) they ease back to the motion's.
    const bool ours = g_have_ground && g_grounded == &character &&
                      std::hypot(character.pos[0] - g_ground_at[0], character.pos[2] - g_ground_at[2]) < kGroundReach &&
                      std::abs(character.pos[1] - g_ground_at[1]) < kGroundReach;
    const bool on = platform::ConfigGet().enhanced_cloth && ours;
    if (!on && !(state.weight > 0.0f)) {
        state.lift[0] = state.lift[1] = 0.0f;
        return;
    }
    // The character's own model placed where it stands, as its cloth's step places it, so its joints' world places are its pose's.
    character.frame->SetPosition(character.pos[0], character.pos[1], character.pos[2]);
    character.frame->SetRotation(character.rotation.x, character.rotation.y, character.rotation.z);
    const float feet_y = character.pos[1];

    std::array<float, 2> want = {0.0f, 0.0f};
    bool                 grounded = on && state.rig.found;
    std::array<Vec3, 2>  ankles{};
    for (int i = 0; i < 2 && grounded; ++i) {
        ankles[i] = WorldPosition(state.rig.legs[i].ankle);
        float ground_y = 0.0f;
        if (!GroundUnder(ankles[i], feet_y, ground_y)) {
            grounded = false;
            break;
        }
        want[i] = std::clamp(ground_y - feet_y, -kMostLift, kMostLift);
    }
    state.weight = std::clamp(state.weight + (grounded ? 1.0f : -1.0f) / kEaseTicks, 0.0f, 1.0f);
    for (int i = 0; i < 2; ++i) {
        state.lift[i] += ((grounded ? want[i] : 0.0f) - state.lift[i]) * kLiftShare;
    }
    if (!(state.weight > 0.0f) || !state.rig.found) {
        return;
    }
    // The body lowered to the lower foot: the skeleton's top joint, the one the legs hang from, moved down in the world, so all that hangs
    // from the joints (the weapon, a held item, the cloth) comes down with it, and the character's own place stays the walk's. Only that
    // one: a skinned mesh beside it (the party's "skin") follows its bones already. A model whose legs don't hang from one top joint
    // above them isn't lowered, each foot reaching its own ground.
    const auto top_of = [&](CFrame *joint) {
        while (joint != nullptr && joint->parent != character.frame) {
            joint = joint->parent;
        }
        return joint;
    };
    CFrame     *top = top_of(state.rig.legs[0].thigh);
    const bool  lowers = top != nullptr && top == top_of(state.rig.legs[1].thigh) && top != state.rig.legs[0].thigh &&
                         top != state.rig.legs[1].thigh;
    const float drop = lowers ? BodyDrop(state.lift[0] * state.weight, state.lift[1] * state.weight, kMostLift) : 0.0f;
    if (drop < -0.005f) {
        sceVu0FMATRIX world;
        top->GetLWMatrix(world);
        world[3][1] += drop;
        Keep(state.kept, top);
        SetWorld(top, world);
    }
    const float turn = character.rotation.y;
    const Vec3  forward = {std::sin(turn), 0.0f, std::cos(turn)};
    for (int i = 0; i < 2; ++i) {
        const Leg &leg = state.rig.legs[i];
        // The ankle's lift, less what lowering the body already brought it down.
        const float rise = state.lift[i] * state.weight - drop;
        if (!(std::abs(rise) > 0.005f)) {
            continue;
        }
        sceVu0FMATRIX foot_world{};
        if (leg.foot != nullptr) {
            leg.foot->GetLWMatrix(foot_world);
        }
        const Vec3 hip = WorldPosition(leg.thigh);
        const Vec3 knee = WorldPosition(leg.shin);
        const Vec3 ankle = WorldPosition(leg.ankle);
        const Vec3 target = {ankle[0], ankle[1] + rise, ankle[2]};
        Vec3       new_knee = knee;
        if (!SolveKnee(hip, knee, ankle, target, forward, new_knee)) {
            continue;
        }
        Keep(state.kept, leg.thigh);
        Aim(leg.thigh, hip, knee, new_knee);
        Keep(state.kept, leg.shin);
        Aim(leg.shin, WorldPosition(leg.shin), WorldPosition(leg.ankle), target);
        // The foot keeps facing as the motion has it, wherever the leg now puts it.
        if (leg.foot != nullptr) {
            SetColumn(foot_world, 3, WorldPosition(leg.foot));
            Keep(state.kept, leg.foot);
            SetWorld(leg.foot, foot_world);
        }
    }
    for (const auto &[joint, motion_local] : state.kept) {
        state.edits.emplace_back(std::string(Name(joint)), LocalOf(joint));
    }
}

} // namespace

void ClearGround() {
    g_ground.clear();
    g_have_ground = false;
    g_grounded = nullptr;
}

void SetGround(const CCharacter *character, const CCPoly *polys, int count, int mode, bool landed, const float *standing) {
    // In the air (a fall, a jump), or with Physics on Original, the feet hang as the motion has them.
    if (!landed || character == nullptr || standing == nullptr || !platform::ConfigGet().enhanced_cloth) {
        ClearGround();
        return;
    }
    g_ground.assign(polys, polys + std::max(count, 0));
    g_mode = mode;
    g_ground_at = {standing[0], standing[1], standing[2]};
    g_have_ground = true;
    g_grounded = character;
}

ScopedPose::ScopedPose(CCharacter *character, CFrame *frame, bool shadow) {
    g_scope = {.character = character, .frame = frame, .shadow = shadow};
    // The joints the last planting changed put back as the motion left them, before the motion poses the model again.
    const auto found = States().find(character);
    if (found != States().end() && frame != nullptr) {
        State &state = found->second;
        if (!shadow && state.frame == frame) {
            PutBack(state.kept);
        } else if (shadow && state.shadow == frame) {
            PutBack(state.shadow_kept);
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
    if (!g_have_ground || g_grounded != g_scope.character) {
        const auto found = States().find(g_scope.character);
        if (found == States().end()) {
            return;
        }
    }
    State &state = States()[g_scope.character];
    if (g_scope.shadow) {
        if (state.shadow != frame) {
            state.shadow = frame;
            state.shadow_kept.clear();
        }
        for (const auto &[name, local] : state.edits) {
            if (CFrame *joint = Find(frame, name)) {
                Keep(state.shadow_kept, joint);
                SetLocal(joint, local);
            }
        }
        return;
    }
    state.edits.clear();
    if (state.frame != frame) {
        state = State{};
        state.frame = frame;
        state.rig = FindRig(frame);
        const Rig &rig = state.rig;
        std::println(stderr, "foot_ik: {} {}", rig.found ? "legs" : "no legs found on",
                     rig.found ? std::format("{} {} {} / {} {} {}", Name(rig.legs[0].thigh), Name(rig.legs[0].shin), Name(rig.legs[0].ankle),
                                             Name(rig.legs[1].thigh), Name(rig.legs[1].shin), Name(rig.legs[1].ankle))
                               : std::string(Name(frame)));
    }
    Plant(*g_scope.character, state);
}

bool FindLegs(CFrame *root, std::array<CFrame *, 2> &thighs) {
    const Rig rig = FindRig(root);
    thighs = {rig.legs[0].thigh, rig.legs[1].thigh};
    return rig.found;
}

void Forget(const CCharacter *character) {
    States().erase(character);
}

bool SolveKnee(const Vec3 &hip, const Vec3 &knee, const Vec3 &ankle, const Vec3 &target, const Vec3 &forward, Vec3 &knee_out) {
    const float upper = Length(Sub(knee, hip));
    const float lower = Length(Sub(ankle, knee));
    const Vec3  to_target = Sub(target, hip);
    float       reach = Length(to_target);
    if (!(upper > 1e-4f) || !(lower > 1e-4f) || !(reach > 1e-4f)) {
        return false;
    }
    reach = std::clamp(reach, std::abs(upper - lower) + 1e-3f, upper + lower - 1e-3f);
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
