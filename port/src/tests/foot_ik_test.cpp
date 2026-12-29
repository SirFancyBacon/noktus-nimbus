#include <gtest/gtest.h>

#include <cmath>
#include <cstring>

#include "game/foot_ik.hpp"
#include "game/frame.hpp"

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
    ASSERT_TRUE(SolveKnee(hip, knee, ankle, target, kForward, out));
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
    ASSERT_TRUE(SolveKnee(hip, knee, ankle, {0.0f, -10.0f, 0.0f}, kForward, out));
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
    ASSERT_TRUE(SolveKnee(hip, knee, ankle, target, kForward, out));
    EXPECT_NEAR(Distance(out, hip), Distance(knee, hip), 1e-3f);
    EXPECT_NEAR(Distance(out, target), Distance(ankle, knee), 1e-3f);
    EXPECT_GT(out[2], 1.0f);
    EXPECT_NEAR(out[0], 0.0f, 1e-3f);
}

// A straight leg pointing the way the character faces has nowhere forward to bend: left as it is.
TEST(FootIk, AStraightLegAlongForwardIsLeft) {
    Vec3 out{};
    EXPECT_FALSE(SolveKnee({0.0f, 0.0f, 9.0f}, {0.0f, 0.0f, 4.5f}, {0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, -1.0f}, out));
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

} // namespace dc::test
