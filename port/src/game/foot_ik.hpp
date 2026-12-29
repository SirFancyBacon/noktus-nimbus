#pragma once

#include <array>
#include <string>
#include <vector>

// Foot IK (Options, Display, Physics: Enhanced): a character's feet stand on the ground under them on slopes and stairs, the knees
// bending to reach it, a planted sole tilting to the slope and the body lowered to the lower foot, rather than floating over or sinking
// into it as the PS2's poses do; a foot in the air keeps the motion's swing over its ground. A pass on the pose the motion left (in
// SetMotionEX, beside the waist pivot's look, so the skin, the cloth, what hangs from the joints and the shadow take it), eased in and out
// over a few ticks so the drawing between ticks never sees a jump. The party, the town's villagers and the dungeons' monsters, whose walks
// hand their ground over. The character's place and collision stay the walk's; the body is lowered by its skeleton's top joint, so what
// reads the joints (the weapon's hits, a monster's own hit spheres) reads the pose as drawn, lower on a slope and the same on flat ground.
// The legs are found by their bones' names (upleg, leg and foot, as the rigs spell them; or Softimage's thigh, shin and ankle chains, the
// two nearest the root), two of them, or four (forelegs named as arms that stand as legs, or four chains off one joint), a body on four
// tipped to the slope; or as the legs document names them (gameplay/visuals/legs.json: world/legs.hpp) where the rig can't say; and the
// bodies (adult and child, male and female, and monsters') set its reach and limits.
// docs/MODEL_FRAMEWORK.md, "Feet on the ground".

namespace dc::game {
class CCharacter;
class CFrame;
class CCPoly;
} // namespace dc::game

namespace dc::game::foot_ik {

using Vec3 = std::array<float, 3>;

/** Whose body a character's is, for its reach and limits: a person's (adult or child by the leg) or a monster's. */
enum class Body {
    kPerson,
    kCreature
};

/**
 * The ground `character` stands on: the collision polygons its walk (or a villager's height pass) gathered round it this tick (copied),
 * read as the walk reads them (CheckHitVertical's mode), where it stood (`standing`, x y z) and whether the walk landed. The party's walks
 * and the monsters' set it before the character steps, as do an interior's villagers, a sub map's, and any town's in an event; the town's
 * villagers' walks, after (their pose takes the last tick's, a tick late at a step's edge). The ground counts while the character stays
 * within 4 of `standing`; a character with none, in the air, or with Physics on Original (which stores nothing) has its feet left as
 * posed.
 */
void SetGround(const CCharacter *character, const CCPoly *polys, int count, int mode, bool landed, const float *standing,
               Body body = Body::kPerson);

/**
 * A leg as the legs document names it, by its model's frames: the hip, the knee and the ankle the two bones turn; the foot, kept facing as
 * the motion has it (the ankle where none is named); a toe keyed beside the foot rather than under it; and the joints between the knee and
 * the ankle, at most three, carried with the shin, a leg of more bones held in its shape.
 */
struct LegNames {
    std::string              hip;
    std::string              knee;
    std::string              ankle;
    std::string              foot;
    std::string              toe;
    std::vector<std::string> carried;
};

/** The most joints a named leg carries with its shin. */
inline constexpr std::size_t kMostCarriedJoints = 3;

/**
 * The legs `character`'s model stands on as the legs document names them (two, or four, the hind pair first; none keeps its pose), in place
 * of those found by the rig's names; null to find them (a monster placed in a slot, after Restart).
 */
void NameLegs(const CCharacter *character, const std::vector<LegNames> *legs);

/** Forgets `character`'s ground: the party's walks start each tick with it, as do a sub map's villagers not drawn. */
void ClearGround(const CCharacter *character);

/**
 * While one is in scope, the motion's step plants `character`'s feet on `frame`'s pose (its own model), or with `shadow` copies the planted
 * legs onto the shadow model's joints of the same names.
 */
class ScopedPose {
public:
    ScopedPose(CCharacter *character, CFrame *frame, bool shadow);
    ScopedPose(const ScopedPose &) = delete;
    ScopedPose &operator=(const ScopedPose &) = delete;
    ~ScopedPose();
};

/** From SetMotionEX, once the motion and the look have posed `frame`: plants the feet of the character in scope, if it's that frame. */
void Apply(CFrame *frame);

/** Forgets `character`'s legs and planting, and what planting kept on its models (its model reset, as before a load). */
void Forget(const CCharacter *character);

/**
 * Forgets `character`'s legs, planting and ground, leaving its models' (a monster placed in a slot: it takes a model its kind shares, which
 * may have been loaded anew since the slot's last monster).
 */
void Restart(const CCharacter *character);

/**
 * The knee of a two-bone leg whose ankle moves to `target`: the bones keep their lengths, the knee bending in the plane the leg bends in
 * now and turning the same way about it, however far the target swings the line from the hip, or towards `forward` (the way the character
 * faces) where the leg is near straight, the two eased into each other as it comes off straight (a knee bent back keeps its own plane);
 * folded no tighter than `least_knee` (radians between the bones), so a target too near is reached as far as the knee allows. False,
 * leaving `knee_out` as it was, where a bone has no length or a straight leg points along `forward`.
 */
bool SolveKnee(const Vec3 &hip, const Vec3 &knee, const Vec3 &ankle, const Vec3 &target, const Vec3 &forward, float least_knee,
               Vec3 &knee_out);

/** The thighs of the two legs found on `root`, in the model's order; false where it has no two (for tests). */
bool FindLegs(CFrame *root, std::array<CFrame *, 2> &thighs);

/** The thighs of the legs found on `root`, the hind pair then the front, each in the model's order; how many (2, 4, or 0) (for tests). */
int FindLegs(CFrame *root, std::array<CFrame *, 4> &thighs);

/**
 * How planted a foot is, 1 to 0, by its ankle's `height` over the feet: 1 at or under `planted` (where it stands on the ground), 0 at or
 * over `raised` (in the air), between in a line.
 */
float Stance(float height, float planted, float raised);

/** The body's drop for each foot's lift (positive up), at most `most` down: the lower foot's, never up. */
float BodyDrop(float left, float right, float most);

} // namespace dc::game::foot_ik
