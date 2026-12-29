#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <numbers>
#include <string>
#include <vector>

#include "character.hpp"
#include "collision.hpp"
#include "enemies/species.hpp"
#include "framevu1.hpp"
#include "game/foot_ik.hpp"
#include "game/frame.hpp"
#include "platform/config.hpp"
#include "platform/paths.hpp"
#include "platform_fixture.hpp"
#include "world/legs.hpp"

namespace dc::test {

using namespace dc::game::foot_ik;

namespace {

// The character faces +z (its turn 0).
constexpr Vec3 kForward = {0.0f, 0.0f, 1.0f};

float Distance(const Vec3 &a, const Vec3 &b) {
    return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]);
}

} // namespace

// A leg standing: hip over a forward-bent knee over the ankle, lifted onto a step: the knee bends more, the bones keep their lengths and
// the ankle reaches the step.
TEST(FootIk, AKneeBendsToLiftTheFootKeepingTheBones) {
    const Vec3 hip = {0.0f, 9.0f, 0.0f};
    const Vec3 knee = {0.0f, 4.6f, 0.5f};
    const Vec3 ankle = {0.0f, 0.4f, 0.0f};
    const Vec3 target = {0.0f, 2.4f, 0.0f};
    Vec3       out{};
    ASSERT_TRUE(SolveKnee(hip, knee, ankle, target, kForward, 0.0f, out));
    EXPECT_NEAR(Distance(out, hip), Distance(knee, hip), 1e-3f);
    EXPECT_NEAR(Distance(out, target), Distance(ankle, knee), 1e-3f);
    EXPECT_GT(out[2], knee[2]);       // further forward: the knee bends the way it already bent
    EXPECT_NEAR(out[0], 0.0f, 1e-4f); // in the leg's own plane
}

// A target out of reach: the leg straightens towards it, as far as it reaches.
TEST(FootIk, ATargetOutOfReachStraightensTheLeg) {
    const Vec3 hip = {0.0f, 9.0f, 0.0f};
    const Vec3 knee = {0.0f, 4.6f, 0.5f};
    const Vec3 ankle = {0.0f, 0.4f, 0.0f};
    Vec3       out{};
    ASSERT_TRUE(SolveKnee(hip, knee, ankle, {0.0f, -10.0f, 0.0f}, kForward, 0.0f, out));
    EXPECT_NEAR(Distance(out, hip), Distance(knee, hip), 1e-3f);
    EXPECT_LT(std::abs(out[2]), 0.2f);
}

// A straight leg (the PS2's standing pose, near enough) has no plane of its own to bend in: lifted, its knee goes forward, the way the
// character faces, never sideways or back from a hair's lean.
TEST(FootIk, AStraightLegBendsItsKneeForward) {
    const Vec3 hip = {0.0f, 9.0f, 0.0f};
    const Vec3 knee = {0.001f, 4.5f, -0.002f}; // a hair to the side and back
    const Vec3 ankle = {0.0f, 0.0f, 0.0f};
    const Vec3 target = {0.0f, 2.0f, 0.0f};
    Vec3       out{};
    ASSERT_TRUE(SolveKnee(hip, knee, ankle, target, kForward, 0.0f, out));
    EXPECT_NEAR(Distance(out, hip), Distance(knee, hip), 1e-3f);
    EXPECT_NEAR(Distance(out, target), Distance(ankle, knee), 1e-3f);
    EXPECT_GT(out[2], 1.0f);
    EXPECT_NEAR(out[0], 0.0f, 1e-3f);
}

// A foot ahead of the hip, its knee bent a little forward and out, lifted onto a step as it lands (walking up stairs): the line from the hip
// to the step swings forward past the knee, and the knee stays in front of it, still a little out, rather than flipping behind.
TEST(FootIk, AFootAheadLiftedOntoAStepKeepsItsKneeInFront) {
    const float leg = 2.0f * 3.25f * std::sin(86.0f * std::numbers::pi_v<float> / 180.0f); // bent 8 degrees at the knee
    const Vec3  hip = {0.0f, 6.5f, 0.0f};
    const Vec3  ankle = {0.0f, 6.5f - std::sqrt(leg * leg - 1.9f * 1.9f), 1.9f};
    const Vec3  line = {0.0f, (ankle[1] - hip[1]) / leg, 1.9f / leg};
    const Vec3  in_front = {0.0f, line[2], -line[1]}; // across the line, forward
    const float offset = 3.25f * std::cos(86.0f * std::numbers::pi_v<float> / 180.0f);
    const float out_share = std::sin(20.0f * std::numbers::pi_v<float> / 180.0f);
    const float front_share = std::cos(20.0f * std::numbers::pi_v<float> / 180.0f);
    const Vec3  knee = {offset * out_share, (hip[1] + ankle[1]) / 2.0f + offset * front_share * in_front[1],
                        ankle[2] / 2.0f + offset * front_share * in_front[2]};
    const Vec3  target = {ankle[0], ankle[1] + 1.4f, ankle[2]};
    Vec3        out{};
    ASSERT_TRUE(SolveKnee(hip, knee, ankle, target, kForward, 0.0f, out));
    EXPECT_NEAR(Distance(out, hip), Distance(knee, hip), 1e-3f);
    EXPECT_NEAR(Distance(out, target), Distance(ankle, knee), 1e-3f);
    // In front of the line from the hip to the step, and still out to the side.
    const float to_target = Distance(target, hip);
    const Vec3  along = {(target[0] - hip[0]) / to_target, (target[1] - hip[1]) / to_target, (target[2] - hip[2]) / to_target};
    const Vec3  ahead = {0.0f, -along[1] * along[2], 1.0f - along[2] * along[2]};
    EXPECT_GT((out[1] - hip[1]) * ahead[1] + (out[2] - hip[2]) * ahead[2], 1.0f);
    EXPECT_GT(out[0], 0.0f);
}

// A knee coming off straight eases from forward into its own plane: a hair either side of where it's taken as bent, it barely moves.
TEST(FootIk, AKneeComingOffStraightDoesntJump) {
    const Vec3 hip = {0.0f, 9.0f, 0.0f};
    const Vec3 ankle = {0.0f, 0.0f, 0.0f};
    const Vec3 target = {0.0f, 2.0f, 0.0f};
    // Bent out to the side, where forward and the leg's own plane differ most, either side of the straight leg's limit.
    const float limit = 0.035f * 4.5f; // the knee this far off the line: bent about 4 degrees, where the old solve jumped
    Vec3        below{};
    Vec3        above{};
    ASSERT_TRUE(SolveKnee(hip, {limit * 0.99f, 4.5f, 0.0f}, ankle, target, kForward, 0.0f, below));
    ASSERT_TRUE(SolveKnee(hip, {limit * 1.01f, 4.5f, 0.0f}, ankle, target, kForward, 0.0f, above));
    EXPECT_LT(Distance(below, above), 0.1f);
}

// A knee coming off straight bent across, its side turning from a little forward to a little back: the knee turns smoothly, no snap.
TEST(FootIk, AKneesSideTurningAcrossDoesntJump) {
    const Vec3  hip = {0.0f, 9.0f, 0.0f};
    const Vec3  ankle = {0.0f, 0.0f, 0.0f};
    const Vec3  target = {0.0f, 2.0f, 0.0f};
    const float offset = 0.035f * 4.5f * 1.5f; // halfway through the easing
    const float before = 89.9f * std::numbers::pi_v<float> / 180.0f;
    const float after = 90.1f * std::numbers::pi_v<float> / 180.0f;
    Vec3        a{};
    Vec3        b{};
    ASSERT_TRUE(SolveKnee(hip, {offset * std::sin(before), 4.5f, offset * std::cos(before)}, ankle, target, kForward, 0.0f, a));
    ASSERT_TRUE(SolveKnee(hip, {offset * std::sin(after), 4.5f, offset * std::cos(after)}, ankle, target, kForward, 0.0f, b));
    EXPECT_LT(Distance(a, b), 0.1f);
}

// A knee bent back as it comes off straight (a creature's elbow, standing for a knee) keeps its own plane once it has one, never turned
// forward.
TEST(FootIk, AKneeBentBackKeepsItsPlane) {
    const Vec3 hip = {0.0f, 9.0f, 0.0f};
    const Vec3 ankle = {0.0f, 0.0f, 0.0f};
    const Vec3 target = {0.0f, 2.0f, 0.0f};
    Vec3       out{};
    ASSERT_TRUE(SolveKnee(hip, {0.0f, 4.5f, -0.035f * 4.5f * 1.5f}, ankle, target, kForward, 0.0f, out)); // bent about 6 degrees back
    EXPECT_LT(out[2], -1.0f);
}

// A straight leg pointing the way the character faces has nowhere forward to bend: left as it is.
TEST(FootIk, AStraightLegAlongForwardIsLeft) {
    Vec3 out{};
    EXPECT_FALSE(SolveKnee({0.0f, 0.0f, 9.0f}, {0.0f, 0.0f, 4.5f}, {0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, -1.0f}, 0.0f, out));
}

TEST(FootIk, TheBodyDropsToTheLowerFootNeverUp) {
    EXPECT_FLOAT_EQ(BodyDrop(1.0f, 2.0f, 4.0f), 0.0f);
    EXPECT_FLOAT_EQ(BodyDrop(-1.5f, 0.5f, 4.0f), -1.5f);
    EXPECT_FLOAT_EQ(BodyDrop(-9.0f, -2.0f, 4.0f), -4.0f);
}

namespace {

// A body: hips at 10, two legs hanging off them (the left knee raised high, as in a stride), and a chest further down the tree with
// an arm hanging lower than that raised foot.
struct Body {
    std::array<dc::game::CFrame, 13> frames;

    dc::game::CFrame &Joint(int i, const char *name, dc::game::CFrame *parent, float x, float y, float z) {
        dc::game::CFrame &frame = frames[i];
        frame.Initialize();
        std::strcpy(frame.name, name);
        if (parent != nullptr) {
            frame.SetParent(parent);
        }
        frame.local[3][0] = x;
        frame.local[3][1] = y;
        frame.local[3][2] = z;
        return frame;
    }

    Body() {
        dc::game::CFrame &hips = Joint(0, "body", nullptr, 0.0f, 10.0f, 0.0f);
        dc::game::CFrame &left = Joint(1, "jnt5_1", &hips, 1.0f, 0.0f, 0.0f);
        dc::game::CFrame &left_knee = Joint(2, "jnt5_2", &left, 0.0f, -1.0f, 4.0f); // raised forward
        Joint(3, "eff5", &left_knee, 0.0f, -3.0f, 0.0f);                            // the foot 4 under the hips
        dc::game::CFrame &right = Joint(4, "jnt22_1", &hips, -1.0f, 0.0f, 0.0f);
        dc::game::CFrame &right_knee = Joint(5, "jnt22_2", &right, 0.0f, -4.5f, 0.5f);
        Joint(6, "eff22", &right_knee, 0.0f, -4.5f, -0.5f);
        dc::game::CFrame &spine = Joint(7, "spine", &hips, 0.0f, 3.0f, 0.0f);
        dc::game::CFrame &chest = Joint(8, "chest", &spine, 0.0f, 3.0f, 0.0f);
        dc::game::CFrame &arm = Joint(9, "jnt9_1", &chest, 2.0f, 0.0f, 0.0f);
        dc::game::CFrame &elbow = Joint(10, "jnt9_2", &arm, 0.0f, -6.0f, 0.0f);
        Joint(11, "eff9", &elbow, 0.0f, -6.0f, 0.0f); // the hand at 4, below the raised foot at 6
        Joint(12, "head", &chest, 0.0f, 2.0f, 0.0f);
    }
};

} // namespace

// The legs are the chains hanging off the hips, though an arm off the chest hangs lower than a raised foot, and they come in the
// model's order whichever foot is lower.
TEST(FootIk, TheLegsAreTheChainsOffTheHipsInTheModelsOrder) {
    Body                              body;
    std::array<dc::game::CFrame *, 2> thighs{};
    ASSERT_TRUE(FindLegs(&body.frames[0], thighs));
    EXPECT_EQ(thighs[0], &body.frames[1]);
    EXPECT_EQ(thighs[1], &body.frames[4]);
}

// A model with no chains (a prop) has no legs found.
TEST(FootIk, AModelWithoutChainsHasNoLegs) {
    Body body;
    for (int i : {1, 4, 9}) {
        body.frames[i].name[0] = 'x';
    }
    std::array<dc::game::CFrame *, 2> thighs{};
    EXPECT_FALSE(FindLegs(&body.frames[0], thighs));
}

// A knee folds no tighter than its limit: a foot lifted beyond what the limit lets the leg reach goes only as high as it allows.
TEST(FootIk, AKneeFoldsNoTighterThanItsLimit) {
    const Vec3  hip = {0.0f, 9.0f, 0.0f};
    const Vec3  knee = {0.0f, 4.6f, 0.5f};
    const Vec3  ankle = {0.0f, 0.4f, 0.0f};
    const Vec3  target = {0.0f, 7.0f, 0.0f}; // nearly at the hip
    const float least = 60.0f * std::numbers::pi_v<float> / 180.0f;
    Vec3        out{};
    ASSERT_TRUE(SolveKnee(hip, knee, ankle, target, kForward, least, out));
    const float upper = Distance(knee, hip);
    const float lower = Distance(ankle, knee);
    // The knee sits where a triangle with the limit's angle puts it: its distance from the hip is the thigh's, and the reach the limit's.
    EXPECT_NEAR(Distance(out, hip), upper, 1e-3f);
    const float reach = std::sqrt(upper * upper + lower * lower - 2.0f * upper * lower * std::cos(least));
    const Vec3  along = {0.0f, -1.0f, 0.0f};
    const Vec3  ankle_out = {hip[0] + along[0] * reach, hip[1] + along[1] * reach, hip[2] + along[2] * reach};
    EXPECT_NEAR(Distance(out, ankle_out), lower, 1e-2f);
}

// A foot near where it stands planted is on the ground; one raised past the raised height is in the air; between, in a line.
TEST(FootIk, AFootIsPlantedByItsAnklesHeight) {
    EXPECT_FLOAT_EQ(Stance(0.5f, 0.5f, 2.0f), 1.0f);
    EXPECT_FLOAT_EQ(Stance(0.2f, 0.5f, 2.0f), 1.0f);
    EXPECT_FLOAT_EQ(Stance(2.5f, 0.5f, 2.0f), 0.0f);
    EXPECT_FLOAT_EQ(Stance(1.25f, 0.5f, 2.0f), 0.5f);
}

// A knee the motion already folds tighter than the limit (a kneel) stays as folded: the limit never opens it.
TEST(FootIk, AKneeFoldedTighterThanTheLimitStaysFolded) {
    const Vec3  hip = {0.0f, 5.0f, 0.0f};
    const Vec3  knee = {0.0f, 5.0f, 4.5f};   // the thigh forward
    const Vec3  ankle = {0.0f, 4.0f, 0.5f};  // the shin folded back under it, about 14 degrees between them
    const Vec3  target = {0.0f, 3.8f, 0.5f}; // lowered a little: less folded than now, more than the limit
    const float least = 35.0f * std::numbers::pi_v<float> / 180.0f;
    Vec3        out{};
    ASSERT_TRUE(SolveKnee(hip, knee, ankle, target, kForward, least, out));
    // The ankle reaches its target: the reach wasn't held open to the limit's.
    const Vec3 shin = {target[0] - out[0], target[1] - out[1], target[2] - out[2]};
    EXPECT_NEAR(std::hypot(shin[0], shin[1], shin[2]), Distance(ankle, knee), 2e-2f);
}

namespace {

// A model of named parts, each placed where it is in the world (the root at the origin, unturned).
struct Parts {
    std::array<dc::game::CFrame, 24> frames;
    int                              used = 0;

    dc::game::CFrame &Part(const char *name, dc::game::CFrame *parent, Vec3 at) {
        dc::game::CFrame &frame = frames.at(used++);
        frame.Initialize();
        std::strcpy(frame.name, name);
        if (parent != nullptr) {
            frame.SetParent(parent);
            sceVu0FMATRIX world;
            parent->GetLWMatrix(world);
            at = {at[0] - world[3][0], at[1] - world[3][1], at[2] - world[3][2]};
        }
        frame.local[3][0] = at[0];
        frame.local[3][1] = at[1];
        frame.local[3][2] = at[2];
        return frame;
    }

    dc::game::CFrame &Root() { return frames[0]; }
};

Vec3 At(dc::game::CFrame &frame) {
    sceVu0FMATRIX world;
    frame.GetLWMatrix(world);
    return {world[3][0], world[3][1], world[3][2]};
}

// A monster's flat rig, as the Mummy's: the thighs, knees, feet and toes each keyed under the model's root, beside the body.
struct FlatRig : Parts {
    std::array<dc::game::CFrame *, 2> thigh{}, knee{}, foot{}, toe{};
    dc::game::CFrame                 *body = nullptr;

    FlatRig() {
        dc::game::CFrame *root = &Part("e50a", nullptr, {0.0f, 0.0f, 0.0f});
        body = &Part("body", root, {0.0f, 8.0f, 0.0f});
        for (int side = 0; side < 2; ++side) {
            const float       x = side == 0 ? 1.0f : -1.0f;
            const std::string s = side == 0 ? "l_" : "r_";
            thigh[side] = &Part((s + "upleg").c_str(), root, {x, 7.0f, 0.0f});
            knee[side] = &Part((s + "leg").c_str(), root, {x, 4.0f, 0.5f});
            foot[side] = &Part((s + "foot").c_str(), root, {x, 0.6f, 0.0f});
            toe[side] = &Part((s + "toe").c_str(), root, {x, 0.2f, 0.8f});
        }
    }
};

// Two triangles making a level square of ground at `y` over x and z from `low` to `high`.
void Square(std::vector<dc::game::CCPoly> &polys, float low_x, float high_x, float low_z, float high_z, float y) {
    const std::array<std::array<float, 2>, 4> corners = {
        {{low_x, low_z}, {high_x, low_z}, {high_x, high_z}, {low_x, high_z}}
    };
    for (const auto &triangle : {
             std::array<int, 3>{0, 1, 2},
             std::array<int, 3>{0, 2, 3}
    }) {
        dc::game::CCPoly poly{};
        for (int i = 0; i < 3; ++i) {
            poly.vertex[i][0] = corners[triangle[i]][0];
            poly.vertex[i][1] = y;
            poly.vertex[i][2] = corners[triangle[i]][1];
            poly.vertex[i][3] = 1.0f;
        }
        poly.normal[1] = 1.0f;
        polys.push_back(poly);
    }
}

struct EnhancedScope {
    std::filesystem::path root =
        std::filesystem::temp_directory_path() / ("chronicle-foot-ik-test-" + std::to_string(dc::test::ProcessId()));

    EnhancedScope() {
        PathsSetSaveRoot(root);
        dc::platform::Config config;
        config.enhanced_cloth = true;
        EXPECT_TRUE(dc::platform::ConfigChange(config));
    }

    ~EnhancedScope() {
        dc::platform::ConfigChange(dc::platform::Config{});
        std::error_code error;
        std::filesystem::remove_all(root, error);
    }
};

float Distance(dc::game::CFrame &a, dc::game::CFrame &b) {
    return Distance(At(a), At(b));
}

} // namespace

// The monsters' rigs spell their legs every which way: Lupleg, momo_r over sune_r over toe_r (no foot), with a _1 after.
TEST(FootIk, TheRigsSpellingsOfALegAreFound) {
    Parts             model;
    dc::game::CFrame *root = &model.Part("root", nullptr, {0.0f, 0.0f, 0.0f});
    dc::game::CFrame *left = &model.Part("Lupleg", root, {1.0f, 7.0f, 0.0f});
    dc::game::CFrame *left_knee = &model.Part("Lleg", left, {1.0f, 4.0f, 0.5f});
    model.Part("Lfoot", left_knee, {1.0f, 0.6f, 0.0f});
    dc::game::CFrame *right = &model.Part("momo_r_1", root, {-1.0f, 7.0f, 0.0f});
    dc::game::CFrame *right_knee = &model.Part("sune_r", right, {-1.0f, 4.0f, 0.5f});
    model.Part("toe_r", right_knee, {-1.0f, 0.6f, 0.0f});
    std::array<dc::game::CFrame *, 2> thighs{};
    ASSERT_TRUE(FindLegs(root, thighs));
    EXPECT_EQ(thighs[0], left);
    EXPECT_EQ(thighs[1], right);
}

// A rig whose leg parts are each keyed under the root (as many monsters' are) has its legs found by their names all the same.
TEST(FootIk, AFlatRigsLegsAreFoundByTheirNames) {
    FlatRig                           rig;
    std::array<dc::game::CFrame *, 2> thighs{};
    ASSERT_TRUE(FindLegs(&rig.Root(), thighs));
    EXPECT_EQ(thighs[0], rig.thigh[0]);
    EXPECT_EQ(thighs[1], rig.thigh[1]);
}

// Four chains as long off one joint, their ankles as low (a mount), are four legs, the hind pair the two further back; three are none;
// nor are chains curled up as a genie's arms are, folded far tighter than a leg stands.
TEST(FootIk, FourChainsAreFourLegsThreeOrCurledChainsNone) {
    const auto mount_of = [](Parts &mount, int legs) {
        dc::game::CFrame *root = &mount.Part("root", nullptr, {0.0f, 0.0f, 0.0f});
        dc::game::CFrame *body = &mount.Part("body", root, {0.0f, 18.0f, 0.0f});
        int               number = 1;
        for (const float x : {11.0f, -11.0f}) {
            for (const float z : {12.0f, -6.0f}) {
                if (number > legs) {
                    break;
                }
                const std::string n = std::to_string(number++);
                dc::game::CFrame *thigh = &mount.Part(("jnt" + n + "_1").c_str(), body, {x, 18.0f, z});
                dc::game::CFrame *shin = &mount.Part(("jnt" + n + "_2").c_str(), thigh, {x, 10.0f, z + 1.0f});
                mount.Part(("eff" + n).c_str(), shin, {x, 1.0f, z});
            }
        }
        return root;
    };
    Parts                             four;
    dc::game::CFrame                 *root = mount_of(four, 4);
    std::array<dc::game::CFrame *, 4> thighs{};
    ASSERT_EQ(FindLegs(root, thighs), 4);
    // The hind pair (z -6) first, then the front (z 12), each in the model's order.
    EXPECT_EQ(std::string(thighs[0]->name), "jnt2_1");
    EXPECT_EQ(std::string(thighs[1]->name), "jnt4_1");
    EXPECT_EQ(std::string(thighs[2]->name), "jnt1_1");
    EXPECT_EQ(std::string(thighs[3]->name), "jnt3_1");

    Parts three;
    EXPECT_EQ(FindLegs(mount_of(three, 3), thighs), 0);

    Parts             genie;
    dc::game::CFrame *top = &genie.Part("root", nullptr, {0.0f, 0.0f, 0.0f});
    for (const float x : {1.0f, -1.0f}) {
        const std::string n = x > 0.0f ? "6" : "21";
        dc::game::CFrame *thigh = &genie.Part(("jnt" + n + "_1").c_str(), top, {x * 39.0f, 17.0f, 64.0f});
        dc::game::CFrame *shin = &genie.Part(("jnt" + n + "_2").c_str(), thigh, {x * 100.0f, 30.0f, 120.0f});
        genie.Part(("eff" + n).c_str(), shin, {x * 78.0f, 7.0f, 76.0f});
    }
    EXPECT_EQ(FindLegs(top, thighs), 0);
}

// A flat rig's foot set on a step down: all under the root comes down with the lower foot, and the other leg bends to keep its foot on
// its own ground, its knee, foot and toe carried along though none hangs from the thigh, each bone keeping its length.
TEST(FootIk, AFlatRigsLegBendsWithItsPartsCarriedAlong) {
    EnhancedScope        enhanced;
    FlatRig              rig;
    dc::game::CCharacter monster;
    monster.frame = &rig.Root();
    monster.SetPosition(0.0f, 0.0f, 0.0f);
    monster.SetRotation(0.0f, 0.0f, 0.0f);
    std::vector<dc::game::CCPoly> ground;
    Square(ground, 0.5f, 1.5f, -2.0f, 2.0f, -1.0f); // under the left foot, a step down
    Square(ground, -1.5f, -0.5f, -2.0f, 2.0f, 0.0f);
    const float standing[3] = {0.0f, 0.0f, 0.0f};
    const float thigh_bone = Distance(*rig.thigh[1], *rig.knee[1]);
    const float shin_bone = Distance(*rig.knee[1], *rig.foot[1]);
    const Vec3  toe_from_foot = {At(*rig.toe[1])[0] - At(*rig.foot[1])[0], At(*rig.toe[1])[1] - At(*rig.foot[1])[1],
                                 At(*rig.toe[1])[2] - At(*rig.foot[1])[2]};
    for (int tick = 0; tick < 60; ++tick) {
        SetGround(&monster, ground.data(), static_cast<int>(ground.size()), 0, true, standing, dc::game::foot_ik::Body::kCreature);
        const ScopedPose posing(&monster, monster.frame, false);
        Apply(monster.frame);
    }
    // The body, and the left foot with it, a step lower.
    EXPECT_NEAR(At(*rig.body)[1], 7.0f, 0.05f);
    EXPECT_NEAR(At(*rig.foot[0])[1], -0.4f, 0.05f);
    // The right foot on its own ground still, the leg bent to reach it, its bones as long, the toe where it was by the foot.
    EXPECT_NEAR(At(*rig.foot[1])[1], 0.6f, 0.05f);
    EXPECT_NEAR(Distance(*rig.thigh[1], *rig.knee[1]), thigh_bone, 1e-3f);
    EXPECT_NEAR(Distance(*rig.knee[1], *rig.foot[1]), shin_bone, 1e-3f);
    EXPECT_GT(At(*rig.knee[1])[2], 0.6f); // bent further forward than it was
    for (int i = 0; i < 3; ++i) {
        EXPECT_NEAR(At(*rig.toe[1])[i] - At(*rig.foot[1])[i], toe_from_foot[i], 1e-3f);
    }
    // Put back as the motion left them when posed again.
    Restart(&monster);
    {
        const ScopedPose posing(&monster, monster.frame, false);
    }
    EXPECT_NEAR(At(*rig.body)[1], 8.0f, 1e-4f);
    EXPECT_NEAR(At(*rig.knee[1])[2], 0.5f, 1e-4f);
    Forget(&monster);
    monster.frame = nullptr;
}

// Legs that don't stand as the model is first posed (a monster waking, a foot drawn up over the hip) are looked for again, and planted
// once they stand.
TEST(FootIk, LegsThatDidntStandAreLookedForAgain) {
    EnhancedScope        enhanced;
    FlatRig              rig;
    dc::game::CCharacter monster;
    monster.frame = &rig.Root();
    monster.SetPosition(0.0f, 0.0f, 0.0f);
    monster.SetRotation(0.0f, 0.0f, 0.0f);
    std::vector<dc::game::CCPoly> ground;
    Square(ground, 0.5f, 1.5f, -2.0f, 2.0f, -1.0f);
    Square(ground, -1.5f, -0.5f, -2.0f, 2.0f, 0.0f);
    const float standing[3] = {0.0f, 0.0f, 0.0f};
    const auto  tick = [&] {
        SetGround(&monster, ground.data(), static_cast<int>(ground.size()), 0, true, standing, dc::game::foot_ik::Body::kCreature);
        const ScopedPose posing(&monster, monster.frame, false);
        Apply(monster.frame);
    };
    const float foot_y = rig.foot[0]->local[3][1];
    rig.foot[0]->local[3][1] = 7.5f; // over the hip
    rig.foot[0]->SetTransMatrix(rig.foot[0]->local);
    tick();
    EXPECT_NEAR(At(*rig.body)[1], 8.0f, 1e-4f); // no legs yet: left as posed
    rig.foot[0]->local[3][1] = foot_y;
    rig.foot[0]->SetTransMatrix(rig.foot[0]->local);
    for (int i = 0; i < 80; ++i) {
        tick();
    }
    EXPECT_NEAR(At(*rig.body)[1], 7.0f, 0.05f);
    Forget(&monster);
    monster.frame = nullptr;
}

namespace {

// A dragon's flat rig: hind legs (upleg, leg, foot) and forelegs named as arms (arm, farm, hand), each keyed under the root, the
// forelegs well ahead and standing as low.
struct DragonRig : Parts {
    std::array<dc::game::CFrame *, 2> thigh{}, knee{}, foot{}, shoulder{}, elbow{}, hand{};
    dc::game::CFrame                 *body = nullptr;

    explicit DragonRig(bool arms_down = true) {
        dc::game::CFrame *root = &Part("e59a", nullptr, {0.0f, 0.0f, 0.0f});
        body = &Part("body", root, {0.0f, 10.0f, 0.0f});
        for (int side = 0; side < 2; ++side) {
            const float       x = side == 0 ? 8.8f : -8.8f;
            const std::string s = side == 0 ? "l_" : "r_";
            thigh[side] = &Part((s + "upleg").c_str(), root, {x, 9.6f, -4.5f});
            knee[side] = &Part((s + "leg").c_str(), root, {x, 4.9f, -0.9f});
            foot[side] = &Part((s + "foot").c_str(), root, {x, 1.7f, -4.3f});
            shoulder[side] = &Part((s + "arm").c_str(), root, {x, 10.0f, 4.5f});
            elbow[side] = &Part((s + "farm").c_str(), root, {x, 4.1f, 3.4f});
            hand[side] = &Part((s + "hand").c_str(), root, arms_down ? Vec3{x, 2.5f, 7.4f} : Vec3{x, 6.0f, 14.0f});
        }
    }
};

} // namespace

// A dragon's forelegs, named as arms, are legs where they stand ahead of the hind legs and as low; a biped's arms, hanging by its sides
// over its hips, aren't.
TEST(FootIk, ForelegsNamedAsArmsAreLegsWhereTheyStandAhead) {
    DragonRig                         dragon;
    std::array<dc::game::CFrame *, 4> thighs{};
    ASSERT_EQ(FindLegs(&dragon.Root(), thighs), 4);
    EXPECT_EQ(thighs[2], dragon.shoulder[0]);
    EXPECT_EQ(thighs[3], dragon.shoulder[1]);
    // Forelegs ahead, standing as legs, but reaching forward high (a rearing pose) aren't stood on.
    DragonRig rearing(false);
    EXPECT_EQ(FindLegs(&rearing.Root(), thighs), 2);

    Parts             biped;
    dc::game::CFrame *root = &biped.Part("root", nullptr, {0.0f, 0.0f, 0.0f});
    for (int side = 0; side < 2; ++side) {
        const float       x = side == 0 ? 1.0f : -1.0f;
        const std::string s = side == 0 ? "l_" : "r_";
        biped.Part((s + "upleg").c_str(), root, {x, 7.0f, 0.0f});
        biped.Part((s + "leg").c_str(), root, {x, 4.0f, 0.5f});
        biped.Part((s + "foot").c_str(), root, {x, 0.6f, 0.0f});
        biped.Part((s + "arm").c_str(), root, {x * 2.0f, 12.0f, 0.0f});
        biped.Part((s + "farm").c_str(), root, {x * 2.0f, 9.0f, 0.0f});
        biped.Part((s + "hand").c_str(), root, {x * 2.0f, 6.0f, 0.3f});
    }
    EXPECT_EQ(FindLegs(root, thighs), 2);
}

// A dragon with its forefeet on a step up: its body tips to the slope about its hips, the forefeet reach the step, the hind feet stay on
// their ground, every bone keeping its length.
TEST(FootIk, ABodyOnFourLegsTipsToTheSlope) {
    EnhancedScope        enhanced;
    DragonRig            dragon;
    dc::game::CCharacter monster;
    monster.frame = &dragon.Root();
    monster.SetPosition(0.0f, 0.0f, 0.0f);
    monster.SetRotation(0.0f, 0.0f, 0.0f);
    std::vector<dc::game::CCPoly> ground;
    Square(ground, -12.0f, 12.0f, -8.0f, 1.0f, 0.0f);
    Square(ground, -12.0f, 12.0f, 1.0f, 12.0f, 1.5f); // the forefeet on a step up
    const float standing[3] = {0.0f, 0.0f, 0.0f};
    const float upper = Distance(*dragon.shoulder[0], *dragon.elbow[0]);
    const float lower = Distance(*dragon.elbow[0], *dragon.hand[0]);
    const float thigh_bone = Distance(*dragon.thigh[0], *dragon.knee[0]);
    const Vec3  hand_was = At(*dragon.hand[0]);
    const Vec3  foot_was = At(*dragon.foot[0]);
    for (int tick = 0; tick < 80; ++tick) {
        SetGround(&monster, ground.data(), static_cast<int>(ground.size()), 0, true, standing, dc::game::foot_ik::Body::kCreature);
        const ScopedPose posing(&monster, monster.frame, false);
        Apply(monster.frame);
    }
    // Tipped front up, about the hips: the shoulders higher, the hips where they were.
    EXPECT_GT(At(*dragon.shoulder[0])[1], 10.0f + 1.0f);
    EXPECT_NEAR(At(*dragon.thigh[0])[1], 9.6f, 0.05f);
    // The forefoot on the step, the hind foot on its ground.
    EXPECT_NEAR(At(*dragon.hand[0])[1], hand_was[1] + 1.5f, 0.05f);
    EXPECT_NEAR(At(*dragon.hand[0])[2], hand_was[2], 0.05f);
    EXPECT_NEAR(At(*dragon.foot[0])[1], foot_was[1], 0.05f);
    EXPECT_NEAR(Distance(*dragon.shoulder[0], *dragon.elbow[0]), upper, 1e-3f);
    EXPECT_NEAR(Distance(*dragon.elbow[0], *dragon.hand[0]), lower, 1e-3f);
    EXPECT_NEAR(Distance(*dragon.thigh[0], *dragon.knee[0]), thigh_bone, 1e-3f);
    Forget(&monster);
    monster.frame = nullptr;
}

// A dragon facing down a slope, its hind feet on higher ground than the walk's: the body isn't raised, so the hips stay, and it tips
// front down only as far as its forefeet's ground, not twice the slope.
TEST(FootIk, ABodyOnFourLegsFacingDownhillTipsOnlyToItsForefeet) {
    EnhancedScope        enhanced;
    DragonRig            dragon;
    dc::game::CCharacter monster;
    monster.frame = &dragon.Root();
    monster.SetPosition(0.0f, 0.0f, 0.0f);
    monster.SetRotation(0.0f, 0.0f, 0.0f);
    std::vector<dc::game::CCPoly> ground;
    Square(ground, -12.0f, 12.0f, -8.0f, 1.0f, 1.0f);  // the hind feet a step up
    Square(ground, -12.0f, 12.0f, 1.0f, 12.0f, -1.0f); // the forefeet a step down
    const float standing[3] = {0.0f, 0.0f, 0.0f};
    const Vec3  hand_was = At(*dragon.hand[0]);
    const Vec3  shoulder_was = At(*dragon.shoulder[0]);
    const Vec3  foot_was = At(*dragon.foot[0]);
    for (int tick = 0; tick < 80; ++tick) {
        SetGround(&monster, ground.data(), static_cast<int>(ground.size()), 0, true, standing, dc::game::foot_ik::Body::kCreature);
        const ScopedPose posing(&monster, monster.frame, false);
        Apply(monster.frame);
    }
    EXPECT_NEAR(At(*dragon.thigh[0])[1], 9.6f, 0.05f);
    // The shoulders come down by the forefeet's step (1), not by both steps (2).
    EXPECT_NEAR(At(*dragon.shoulder[0])[1], shoulder_was[1] - 1.0f, 0.15f);
    EXPECT_NEAR(At(*dragon.hand[0])[1], hand_was[1] - 1.0f, 0.05f);
    // The hind feet reach their step, the hind legs folding for it.
    EXPECT_NEAR(At(*dragon.foot[0])[1], foot_was[1] + 1.0f, 0.05f);
    Forget(&monster);
    monster.frame = nullptr;
}

namespace {

// Dran's rig: every bone keyed under the root, the hind legs three bones (hip, knee, hock, foot), the forelegs two (shoulder, elbow, foot).
struct DranRig : Parts {
    std::array<dc::game::CFrame *, 2> hip{}, knee{}, hock{}, foot{}, shoulder{}, elbow{}, hand{};
    dc::game::CFrame                 *spine = nullptr;

    DranRig() {
        dc::game::CFrame *root = &Part("null74_1", nullptr, {0.0f, 0.0f, 0.0f});
        spine = &Part("spine", root, {0.0f, 31.0f, 0.0f});
        for (int side = 0; side < 2; ++side) {
            const float       x = side == 0 ? 18.0f : -18.0f;
            const std::string s = side == 0 ? "l_" : "r_";
            hip[side] = &Part((s + "leg1").c_str(), root, {x, 31.0f, -12.8f});
            knee[side] = &Part((s + "leg2").c_str(), root, {x, 12.7f, -19.2f});
            hock[side] = &Part((s + "leg3").c_str(), root, {x, 16.6f, -31.8f});
            foot[side] = &Part((s + "leg4").c_str(), root, {x, 2.2f, -32.1f});
            shoulder[side] = &Part((s + "arm1").c_str(), root, {x, 31.0f, 22.1f});
            elbow[side] = &Part((s + "arm2").c_str(), root, {x, 14.9f, 19.9f});
            hand[side] = &Part((s + "arm3").c_str(), root, {x, 1.4f, 21.1f});
        }
    }
};

constexpr std::string_view kDranLegs = R"({"schema_version": 2, "kind": "legs", "monsters": {"vanilla:dran": [
    {"hip": "l_leg1", "knee": "l_leg2", "carried": ["l_leg3"], "ankle": "l_leg4"},
    {"hip": "r_leg1", "knee": "r_leg2", "carried": ["r_leg3"], "ankle": "r_leg4"},
    {"hip": "l_arm1", "knee": "l_arm2", "ankle": "l_arm3"},
    {"hip": "r_arm1", "knee": "r_arm2", "ankle": "r_arm3"}]}})";

} // namespace

// The legs document names a species' legs by its frames: two or four, or none; a list of three, or a species there isn't, is refused.
TEST(FootIk, TheLegsDocumentNamesASpeciesLegs) {
    std::string why;
    ASSERT_TRUE(dc::world::legs::LoadText(kDranLegs, &why)) << why;
    const auto *legs = dc::world::legs::ForMonster(dc::enemies::SpeciesEntry("vanilla:dran"));
    ASSERT_NE(legs, nullptr);
    ASSERT_EQ(legs->size(), 4u);
    EXPECT_EQ((*legs)[0].hip, "l_leg1");
    ASSERT_EQ((*legs)[0].carried.size(), 1u);
    EXPECT_EQ((*legs)[0].carried[0], "l_leg3");
    EXPECT_EQ(dc::world::legs::ForMonster(dc::enemies::SpeciesEntry("vanilla:cave_bat")), nullptr);
    EXPECT_FALSE(dc::world::legs::LoadText(
        R"({"schema_version": 2, "kind": "legs", "monsters": {"vanilla:dran": [{"hip": "a", "knee": "b", "ankle": "c"}]}})", &why));
    EXPECT_FALSE(dc::world::legs::LoadText(R"({"schema_version": 2, "kind": "legs", "monsters": {"vanilla:nobody": []}})", &why));
    // A frame named twice in a leg would be turned twice.
    EXPECT_FALSE(dc::world::legs::LoadText(R"({"schema_version": 2, "kind": "legs", "monsters": {"vanilla:dran": [
        {"hip": "a", "knee": "b", "ankle": "c", "carried": ["b"]}, {"hip": "d", "knee": "e", "ankle": "f"}]}})",
                                           &why));
    EXPECT_NE(why.find("names b twice"), std::string::npos) << why;
    ASSERT_TRUE(dc::world::legs::LoadText(R"({"schema_version": 2, "kind": "legs", "monsters": {"vanilla:dran": []}})", &why)) << why;
    EXPECT_TRUE(dc::world::legs::ForMonster(dc::enemies::SpeciesEntry("vanilla:dran"))->empty());
    dc::world::legs::LoadText("{}", nullptr);
}

// Dran's legs as the document names them, a hind foot on a step down: the body comes down with it, and the other hind leg bends to keep
// its foot on its ground, its hock carried with its shin so the leg keeps its shape, each bone as long.
TEST(FootIk, NamedLegsCarryTheirHocksWithTheShin) {
    EnhancedScope        enhanced;
    DranRig              dran;
    dc::game::CCharacter monster;
    monster.frame = &dran.Root();
    monster.SetPosition(0.0f, 0.0f, 0.0f);
    monster.SetRotation(0.0f, 0.0f, 0.0f);
    std::string why;
    ASSERT_TRUE(dc::world::legs::LoadText(kDranLegs, &why)) << why;
    NameLegs(&monster, dc::world::legs::ForMonster(dc::enemies::SpeciesEntry("vanilla:dran")));
    std::vector<dc::game::CCPoly> ground;
    Square(ground, 10.0f, 26.0f, -40.0f, -10.0f, -3.0f); // under the left hind foot, a step down
    Square(ground, -26.0f, -10.0f, -40.0f, -10.0f, 0.0f);
    Square(ground, -26.0f, 26.0f, 10.0f, 30.0f, 0.0f);
    const float standing[3] = {0.0f, 0.0f, 0.0f};
    const float upper = Distance(*dran.hip[1], *dran.knee[1]);
    const float knee_hock = Distance(*dran.knee[1], *dran.hock[1]);
    const float hock_foot = Distance(*dran.hock[1], *dran.foot[1]);
    const Vec3  foot_was = At(*dran.foot[1]);
    for (int tick = 0; tick < 80; ++tick) {
        SetGround(&monster, ground.data(), static_cast<int>(ground.size()), 0, true, standing, dc::game::foot_ik::Body::kCreature);
        const ScopedPose posing(&monster, monster.frame, false);
        Apply(monster.frame);
    }
    EXPECT_LT(At(*dran.spine)[1], 31.0f - 1.0f); // the body lowered
    EXPECT_NEAR(At(*dran.foot[1])[1], foot_was[1], 0.05f);
    EXPECT_NEAR(Distance(*dran.hip[1], *dran.knee[1]), upper, 1e-3f);
    EXPECT_NEAR(Distance(*dran.knee[1], *dran.hock[1]), knee_hock, 1e-3f);
    EXPECT_NEAR(Distance(*dran.hock[1], *dran.foot[1]), hock_foot, 1e-3f);
    Forget(&monster);
    monster.frame = nullptr;
    dc::world::legs::LoadText("{}", nullptr);
}

// A villager's rig is flat too, its parts each keyed under the root: its body comes down with the lower foot as a monster's does.
TEST(FootIk, APersonsFlatRigIsLoweredByItsRootsJoints) {
    EnhancedScope       enhanced;
    FlatRig             rig;
    dc::game::CFrameVu1 skin;
    skin.Initialize();
    std::strcpy(skin.name, "skin");
    skin.SetParent(&rig.Root());
    int mesh = 0; // a stand-in for its mesh, which planting only asks is there
    skin.visual = reinterpret_cast<dc::game::CVisualVu1 *>(&mesh);
    dc::game::CCharacter villager;
    villager.frame = &rig.Root();
    villager.SetPosition(0.0f, 0.0f, 0.0f);
    villager.SetRotation(0.0f, 0.0f, 0.0f);
    std::vector<dc::game::CCPoly> ground;
    Square(ground, 0.5f, 1.5f, -2.0f, 2.0f, -1.0f); // under the left foot, a step down
    Square(ground, -1.5f, -0.5f, -2.0f, 2.0f, 0.0f);
    const float standing[3] = {0.0f, 0.0f, 0.0f};
    for (int tick = 0; tick < 60; ++tick) {
        SetGround(&villager, ground.data(), static_cast<int>(ground.size()), 0, true, standing);
        const ScopedPose posing(&villager, villager.frame, false);
        Apply(villager.frame);
    }
    EXPECT_NEAR(At(*rig.body)[1], 7.0f, 0.05f);
    EXPECT_NEAR(At(*rig.foot[1])[1], 0.6f, 0.05f);
    // Its skin, a mesh at the root, isn't moved: it follows its bones already.
    EXPECT_NEAR(At(skin)[1], 0.0f, 1e-4f);
    Forget(&villager);
    villager.frame = nullptr;
}

} // namespace dc::test
