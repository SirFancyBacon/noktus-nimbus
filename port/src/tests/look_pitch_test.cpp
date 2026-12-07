// The pivot's tilt (game/frame.hpp LookPitch, docs/COMBAT_ACTIONS.md "Pivot"): a joint tilts up or down about the character's side,
// turning no other way and staying where its pose put it, and a tilt never builds on the one before it.

#include <gtest/gtest.h>

#include <cstring>

#include "frame.hpp"
#include "framevu1.hpp"

namespace dc::test {

using namespace dc::game;

namespace {

struct Joint {
    CFrameVu1 root;
    CFrameVu1 chest;

    Joint() {
        root.Initialize();
        chest.Initialize();
        std::strcpy(root.name, "root");
        std::strcpy(chest.name, "jnt2_1");
        chest.SetParent(&root);
        // The chest 10 above the root, its pose upright.
        chest.local[3][1] = 10.0f;
    }

    // Where a point 5 ahead of the chest, along the character's forward at facing 0, lies once posed.
    void Ahead(float *out) {
        float forward[4] = {0.0f, 0.0f, 5.0f, 1.0f};
        chest.GetWorldPosition(out, forward);
    }
};

} // namespace

TEST(LookPitch, TiltsUpAndDownAboutTheSide) {
    Joint joint;
    float upright[4];
    joint.Ahead(upright);
    LookPitch(&joint.chest, 0.0f, 0.3f);
    float up[4];
    joint.Ahead(up);
    EXPECT_GT(up[1], upright[1] + 1.0f) << "a target above: the chest tilts up";
    EXPECT_NEAR(up[0], upright[0], 1e-4f) << "no turn sideways";
    LookPitch(&joint.chest, 0.0f, -0.3f);
    float down[4];
    joint.Ahead(down);
    EXPECT_LT(down[1], upright[1] - 1.0f) << "below: down";
    EXPECT_NEAR(down[1] - upright[1], -(up[1] - upright[1]), 1e-3f) << "as far either way";
}

TEST(LookPitch, NeverBuildsOnItselfAndKeepsItsPlace) {
    Joint joint;
    LookPitch(&joint.chest, 0.0f, 0.3f);
    float once[4];
    joint.Ahead(once);
    // The pose not set again (a motion without keys for the joint, or the pose run twice in a tick): the same tilt, not twice it.
    LookPitch(&joint.chest, 0.0f, 0.3f);
    float twice[4];
    joint.Ahead(twice);
    EXPECT_NEAR(twice[1], once[1], 1e-5f);
    EXPECT_NEAR(twice[2], once[2], 1e-5f);
    EXPECT_EQ(joint.chest.local[3][1], 10.0f) << "the joint stays where its pose put it";
    // Nothing: the pose back upright.
    LookPitch(&joint.chest, 0.0f, 0.0f);
    float back[4];
    joint.Ahead(back);
    EXPECT_NEAR(back[1], 10.0f, 1e-5f);
    // A new pose from the motion is tilted from itself.
    joint.chest.local[3][1] = 12.0f;
    LookPitch(&joint.chest, 0.0f, 0.3f);
    EXPECT_EQ(joint.chest.local[3][1], 12.0f);
}

} // namespace dc::test
