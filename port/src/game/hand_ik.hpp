#pragma once

#include <array>
#include <optional>
#include <vector>

#include "game/rig.hpp"

// The hands' reach (Physics: Enhanced): while a character is given handles to reach for (a door's, as it opens it: model markers named
// `door_handle`, game/model_markers), the hand its motion brings nearest one is put on it, the arm bending to reach (the elbow solved as
// the knee is, game/foot_ik's SolveKnee, kept down and back where the arm is near straight), eased in as that hand comes within reach and
// out as it pulls away, so each motion keeps its own timing. A pass on the pose the motion left, beside the feet's, the shadow's arms
// following. Original keeps the PS2's motion. docs/MODEL_FRAMEWORK.md, "Hands on handles".

namespace dc::game {
class CCharacter;
class CFrame;
} // namespace dc::game

namespace dc::game::hand_ik {

using rig::Vec3;

/** Gives `character` handles to reach for, in the world, while its motion plays, with arm `arm` (0 left, 1 right; -1 whichever comes
 * nearest); none stops it reaching. */
void Reach(const CCharacter *character, std::vector<Vec3> handles, int arm = -1);

/** Where a door's motion rests the hand on the door, from the character's feet in its own frame: `ahead` along its facing, `across` along
 * its facing turned a quarter (x and z of the facing (sin, cos) as (-cos, sin)), `up`; and with which arm. */
struct DoorGrip {
    int   arm = 1;
    float ahead = 0.0f;
    float across = 0.0f;
    float up = 0.0f;
};

/** The door motion's grip, measured from the game's door motions (3 and 10, Toan's); none for another. */
std::optional<DoorGrip> DoorMotionGrip(int motion);

/** How far to move a character standing at `at`, turned `turn`, so its door motion's grip rests at the nearest of `handles` across the
 * ground (its height left to the reach); none where none is within a few units. */
Vec3 DoorShift(const DoorGrip &grip, const Vec3 &at, float turn, const std::vector<Vec3> &handles);

/** Stops `character` reaching, its hands easing back to the motion's. */
void StopReaching(const CCharacter *character);

/** Forgets `character` (a model loaded anew). */
void Forget(const CCharacter *character);

/**
 * While one is in scope, the motion's pose of `frame` (the character's own model) has its hand put on the handle it reaches for, or with
 * `shadow` copies the reaching arms onto the shadow model's joints of the same names.
 */
class ScopedPose {
public:
    ScopedPose(CCharacter *character, CFrame *frame, bool shadow);
    ~ScopedPose();
    ScopedPose(const ScopedPose &) = delete;
    ScopedPose &operator=(const ScopedPose &) = delete;
};

/** The reach, on `frame` as its motion posed it (from SetMotionEX, beside foot_ik::Apply): nothing outside a ScopedPose for it. */
void Apply(CFrame *frame);

/** An arm: the joints that turn it (the shoulder's, the elbow's) and the wrist, whose joint keeps the hand as the motion turns it. */
struct Arm {
    CFrame *shoulder = nullptr;
    CFrame *elbow = nullptr;
    CFrame *wrist = nullptr;
};

/**
 * The arms of the model at `root`, left then right: each by its hand's frame (`l_hand`, `r_hand`, a `_N` after or not): a Softimage
 * chain's hand hangs from its wrist's joint, a named rig's is the wrist itself; the elbow and the shoulder the joints above it, each the
 * nearest where the arm bends (frames standing in the same place skipped: Softimage's chain and effector frames). False for an arm not found.
 */
std::array<bool, 2> FindArms(CFrame *root, std::array<Arm, 2> &arms);

/** How far a hand reaches for a handle `distance` from it, on an arm `arm` long: 0 out of reach, 1 at it, eased between. */
float ReachShare(float distance, float arm);

} // namespace dc::game::hand_ik
