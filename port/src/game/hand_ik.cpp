#include "game/hand_ik.hpp"

#include <libvu0.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <numbers>
#include <optional>
#include <print>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include "character.hpp"
#include "frame.hpp"
#include "game/foot_ik.hpp"
#include "mathutil.hpp"
#include "platform/config.hpp"

namespace dc::game::hand_ik {

namespace {

using rig::Add;
using rig::Distance;
using rig::Length;
using rig::Scale;
using rig::Sub;

// The grip: how far past the wrist, along the forearm, the hand closes on a handle, in the forearm's length.
constexpr float kGrip = 0.3f;
// A hand starts reaching for a handle this far from it, in the arm's length (shoulder to grip), and is on it from this near (a door's
// motion brings it beside the handle, the character stood for it: DoorShift; the reach closes the rest, most of it the handle's height).
constexpr float kReachFrom = 1.0f;
constexpr float kReachAt = 0.6f;
// The share of the gap to how far it reaches a hand closes a tick, so a reach never jumps between ticks.
constexpr float kEase = 0.35f;
// An elbow folded no tighter than this, in degrees between the upper arm and the forearm.
constexpr float kLeastElbow = 30.0f;
// Frames nearer than this stand in one place (a Softimage chain's chain and effector frames at its joint).
constexpr float kSamePlace = 0.01f;
// A handle this far from the hand, in the arm's length, is out of all reach: the reach ends at once.
constexpr float kGoneFrom = 2.0f;
// The furthest a character is moved to stand at a door's handle: a handle further is another door's.
constexpr float kMostDoorShift = 4.0f;

struct State {
    std::vector<Vec3>   handles;
    bool                reaching = false;
    int                 only_arm = -1;   // the arm the motion reaches with, or -1 for whichever comes nearest
    CFrame             *frame = nullptr; // the model its arms were found on
    std::array<Arm, 2>  arms{};
    std::array<bool, 2> found{};
    int                 arm = -1; // the arm reaching, chosen as the reach starts
    float               share = 0.0f;
    Vec3                last{}; // the handle it last reached for, which it eases back from
    // What the reach changed, by joint name, for the shadow's arms.
    std::vector<std::pair<std::string, rig::Local>> edits;
};

struct KeptJoint {
    CFrame     *joint = nullptr;
    rig::Local  local{};
    std::string name;
};

std::unordered_map<const CCharacter *, State> &States() {
    static std::unordered_map<const CCharacter *, State> states;
    return states;
}

// The joints the reach changed on each model, as the motion left them, put back before it's posed again (a joint the motion doesn't key
// would otherwise be turned again on top).
std::unordered_map<const CFrame *, std::vector<KeptJoint>> &KeptOn() {
    static std::unordered_map<const CFrame *, std::vector<KeptJoint>> kept;
    return kept;
}

struct Scope {
    CCharacter *character = nullptr;
    CFrame     *frame = nullptr;
    bool        shadow = false;
};

Scope g_scope;

template <typename Visit>
void Each(CFrame *frame, Visit &&visit) {
    for (CFrame *at = frame; at != nullptr; at = at->brother) {
        visit(at);
        if (at->child != nullptr) {
            Each(at->child, visit);
        }
    }
}

// `root` and all that hangs from it.
template <typename Visit>
void Tree(CFrame *root, Visit &&visit) {
    visit(root);
    if (root->child != nullptr) {
        Each(root->child, visit);
    }
}

CFrame *Find(CFrame *root, std::string_view name) {
    CFrame *found = nullptr;
    Tree(root, [&](CFrame *frame) {
        if (found == nullptr && rig::Name(frame) == name) {
            found = frame;
        }
    });
    return found;
}

// The hand's frame on one side: `l_hand`, `l_hand_1` and so on.
CFrame *Hand(CFrame *root, int side) {
    const std::string_view base = side == 0 ? "l_hand" : "r_hand";
    CFrame                *found = nullptr;
    Tree(root, [&](CFrame *frame) {
        const std::string_view name = rig::Name(frame);
        if (found != nullptr || name.substr(0, base.size()) != base) {
            return;
        }
        const std::string_view rest = name.substr(base.size());
        if (rest.empty() || (rest.size() > 1 && rest[0] == '_' && std::ranges::all_of(rest.substr(1), [](char c) { return c >= '0' && c <= '9'; }))) {
            found = frame;
        }
    });
    return found;
}

bool HangsFrom(const CFrame *frame, const CFrame *above) {
    for (const CFrame *at = frame->parent; at != nullptr; at = at->parent) {
        if (at == above) {
            return true;
        }
    }
    return false;
}

bool IsChainJoint(const CFrame *frame) { return rig::Name(frame).starts_with("jnt"); }

// The nearest frame above `below` standing somewhere else than it: the joint the bone up to `below` turns about.
CFrame *JointAbove(CFrame *below) {
    const Vec3 at = rig::WorldPosition(below);
    for (CFrame *up = below->parent; up != nullptr; up = up->parent) {
        if (Distance(rig::WorldPosition(up), at) > kSamePlace) {
            return up;
        }
    }
    return nullptr;
}

void Keep(std::vector<KeptJoint> &kept, CFrame *joint) {
    if (std::ranges::find(kept, joint, &KeptJoint::joint) == kept.end()) {
        kept.push_back({.joint = joint, .local = rig::LocalOf(joint), .name = std::string(rig::Name(joint))});
    }
}

void PutBack(CFrame *model, std::vector<KeptJoint> &kept) {
    if (kept.empty()) {
        return;
    }
    std::vector<const CFrame *> joints;
    Tree(model, [&](CFrame *joint) { joints.push_back(joint); });
    for (auto it = kept.rbegin(); it != kept.rend(); ++it) {
        if (std::ranges::find(joints, it->joint) != joints.end() && rig::Name(it->joint) == it->name) {
            rig::SetLocal(it->joint, it->local);
        }
    }
    kept.clear();
}

// `turn` (in the world) applied to `joint`, what hangs from it coming along.
void TurnJoint(std::vector<KeptJoint> &kept, CFrame *joint, const sceVu0FMATRIX turn) {
    sceVu0FMATRIX by;
    sceVu0FMATRIX world;
    sceVu0FMATRIX moved;
    std::memcpy(by, turn, sizeof by);
    joint->GetLWMatrix(world);
    MulMatrix(moved, by, world);
    Keep(kept, joint);
    rig::SetWorld(joint, moved);
}

struct ArmNow {
    Vec3  shoulder{};
    Vec3  elbow{};
    Vec3  wrist{};
    Vec3  grip{};
    float length = 0.0f; // shoulder to grip, the arm straight
};

ArmNow Measure(const Arm &arm) {
    ArmNow now;
    now.shoulder = rig::WorldPosition(arm.shoulder);
    now.elbow = rig::WorldPosition(arm.elbow);
    now.wrist = rig::WorldPosition(arm.wrist);
    now.grip = Add(now.wrist, Scale(Sub(now.wrist, now.elbow), kGrip));
    now.length = Distance(now.elbow, now.shoulder) + Distance(now.grip, now.elbow);
    return now;
}

void Plant(CCharacter &character, State &state) {
    // How far the hand the motion brings nearest a handle reaches for it this tick: the arm chosen as the reach starts keeps it.
    float want = 0.0f;
    int   best_arm = -1;
    Vec3  handle{};
    if (platform::ConfigGet().enhanced_cloth && state.reaching) {
        float best = 0.0f;
        float nearest = 0.0f;
        for (int i = 0; i < 2; ++i) {
            if (!state.found[i] || (state.arm >= 0 && state.arm != i) || (state.only_arm >= 0 && state.only_arm != i)) {
                continue;
            }
            const ArmNow now = Measure(state.arms[i]);
            for (const Vec3 &at : state.handles) {
                const float distance = Distance(now.grip, at);
                const float share = ReachShare(distance, now.length);
                if (best_arm < 0 || share > best || (share == best && distance < nearest)) {
                    best = share;
                    nearest = distance;
                    best_arm = i;
                    handle = at;
                }
            }
        }
        want = best;
    }
    state.share += (want - state.share) * kEase;
    if (state.arm < 0 && best_arm >= 0 && want > 0.0f) {
        state.arm = best_arm;
    }
    if (best_arm >= 0 && best_arm == state.arm) {
        state.last = handle;
    }
    if (!(state.share > 0.002f) || state.arm < 0) {
        state.share = std::max(state.share, 0.0f);
        if (!state.reaching) {
            state.arm = -1;
        }
        return;
    }
    handle = state.last;

    const Arm   &arm = state.arms[state.arm];
    const ArmNow now = Measure(arm);
    // A handle out of all reach (the character moved away: a door's map jump) ends the reach at once rather than easing from across the map.
    if (Distance(now.grip, handle) > kGoneFrom * now.length) {
        state.share = 0.0f;
        if (!state.reaching) {
            state.arm = -1;
        }
        return;
    }
    const Vec3 target = Add(now.grip, Scale(Sub(handle, now.grip), state.share));
    // The elbow, where the arm is near straight, down and a little back, as an elbow bends.
    const float facing = character.rotation.y;
    const Vec3  down_back = {-0.4f * std::sin(facing), -1.0f, -0.4f * std::cos(facing)};
    Vec3        new_elbow = now.elbow;
    if (!foot_ik::SolveKnee(now.shoulder, now.elbow, now.grip, target, down_back, kLeastElbow * std::numbers::pi_v<float> / 180.0f,
                            new_elbow)) {
        return;
    }
    std::vector<KeptJoint> &kept = KeptOn()[state.frame];
    sceVu0FMATRIX           turn;
    if (rig::Aim(now.shoulder, now.elbow, new_elbow, turn)) {
        TurnJoint(kept, arm.shoulder, turn);
    }
    const ArmNow bent = Measure(arm);
    if (rig::Aim(bent.elbow, bent.grip, target, turn)) {
        TurnJoint(kept, arm.elbow, turn);
    }
    for (CFrame *joint : {arm.shoulder, arm.elbow}) {
        state.edits.emplace_back(std::string(rig::Name(joint)), rig::LocalOf(joint));
    }
}

} // namespace

float ReachShare(float distance, float arm) {
    if (!(arm > 0.0f)) {
        return 0.0f;
    }
    const float from = kReachFrom * arm;
    const float at = kReachAt * arm;
    const float t = std::clamp((from - distance) / (from - at), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

std::array<bool, 2> FindArms(CFrame *root, std::array<Arm, 2> &arms) {
    std::array<bool, 2> found{};
    for (int side = 0; side < 2; ++side) {
        arms[side] = {};
        CFrame *hand = root != nullptr ? Hand(root, side) : nullptr;
        if (hand == nullptr) {
            continue;
        }
        // A Softimage chain's hand frame hangs from its wrist's joint; a named rig's hand is the wrist.
        CFrame *wrist = hand->parent != nullptr && IsChainJoint(hand->parent) ? hand->parent : hand;
        CFrame *elbow = JointAbove(wrist);
        CFrame *shoulder = elbow != nullptr ? JointAbove(elbow) : nullptr;
        if (elbow == nullptr || shoulder == nullptr) {
            continue;
        }
        const float upper = Distance(rig::WorldPosition(shoulder), rig::WorldPosition(elbow));
        const float forearm = Distance(rig::WorldPosition(elbow), rig::WorldPosition(wrist));
        // Two bones of an arm's proportions, not a hand hung straight off the body.
        if (!(upper > kSamePlace) || !(forearm > kSamePlace) || upper > 3.0f * forearm || forearm > 3.0f * upper) {
            continue;
        }
        arms[side] = {.shoulder = shoulder, .elbow = elbow, .wrist = wrist};
        found[side] = true;
    }
    // An arm whose elbow or shoulder the other hand hangs from too is a body's joints (a hand hung off the spine), not an arm: both sides
    // judged before either is dropped.
    std::array<bool, 2> body{};
    for (int side = 0; side < 2; ++side) {
        CFrame *other = found[1 - side] ? arms[1 - side].wrist : nullptr;
        body[side] = found[side] && other != nullptr && (HangsFrom(other, arms[side].elbow) || HangsFrom(other, arms[side].shoulder));
    }
    for (int side = 0; side < 2; ++side) {
        if (body[side]) {
            found[side] = false;
            arms[side] = {};
        }
    }
    return found;
}

void Reach(const CCharacter *character, std::vector<Vec3> handles, int arm) {
    if (character == nullptr) {
        return;
    }
    State &state = States()[character];
    state.reaching = !handles.empty();
    state.handles = std::move(handles);
    state.only_arm = arm;
}

std::optional<DoorGrip> DoorMotionGrip(int motion) {
    // Measured from the game's door motions on Toan (Norune's doors, 2026-12-29): where the hand comes to rest on the door.
    switch (motion) {
        case 3:
            return DoorGrip{.arm = 1, .ahead = 0.03f, .across = 0.25f, .up = 10.95f};
        case 10:
            return DoorGrip{.arm = 1, .ahead = 0.39f, .across = 1.86f, .up = 11.9f};
        default:
            return std::nullopt;
    }
}

Vec3 DoorShift(const DoorGrip &grip, const Vec3 &at, float turn, const std::vector<Vec3> &handles) {
    const Vec3 ahead = {std::sin(turn), 0.0f, std::cos(turn)};
    const Vec3 across = {-ahead[2], 0.0f, ahead[0]};
    const Vec3 rests = Add(Add(at, Scale(ahead, grip.ahead)), Scale(across, grip.across));
    Vec3       shift{};
    float      nearest = kMostDoorShift;
    for (const Vec3 &handle : handles) {
        const Vec3  to = {handle[0] - rests[0], 0.0f, handle[2] - rests[2]};
        const float distance = Length(to);
        if (distance < nearest) {
            nearest = distance;
            shift = to;
        }
    }
    return shift;
}

void StopReaching(const CCharacter *character) {
    const auto found = States().find(character);
    if (found != States().end()) {
        found->second.reaching = false;
    }
}

void Forget(const CCharacter *character) {
    States().erase(character);
    if (character != nullptr) {
        KeptOn().erase(character->frame);
        KeptOn().erase(character->shadow_frame);
    }
}

ScopedPose::ScopedPose(CCharacter *character, CFrame *frame, bool shadow) {
    g_scope = {.character = character, .frame = frame, .shadow = shadow};
    if (frame != nullptr) {
        if (const auto found = KeptOn().find(frame); found != KeptOn().end()) {
            PutBack(frame, found->second);
        }
    }
}

ScopedPose::~ScopedPose() { g_scope = {}; }

void Apply(CFrame *frame) {
    if (g_scope.character == nullptr || g_scope.frame != frame || frame == nullptr) {
        return;
    }
    const auto found = States().find(g_scope.character);
    if (found == States().end()) {
        return;
    }
    State &state = found->second;
    if (g_scope.shadow) {
        if (state.edits.empty()) {
            return;
        }
        std::vector<KeptJoint> &kept = KeptOn()[frame];
        for (const auto &[name, local] : state.edits) {
            if (CFrame *joint = Find(frame, name)) {
                Keep(kept, joint);
                rig::SetLocal(joint, local);
            }
        }
        return;
    }
    state.edits.clear();
    if (state.frame != frame) {
        state.frame = frame;
        state.found = FindArms(frame, state.arms);
        state.arm = -1;
        state.share = 0.0f;
        for (int side = 0; side < 2; ++side) {
            if (state.found[side]) {
                std::println(stderr, "hand_ik: {} arm {} {} {}", side == 0 ? "left" : "right", rig::Name(state.arms[side].shoulder),
                             rig::Name(state.arms[side].elbow), rig::Name(state.arms[side].wrist));
            }
        }
    }
    Plant(*g_scope.character, state);
}

} // namespace dc::game::hand_ik
