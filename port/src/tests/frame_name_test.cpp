#include <gtest/gtest.h>

#include "dataset.hpp"

// What frames' names say about their light: lights (self-lit and unfogged, not skies), and faces and eyes, lit with modern light with a floor.
namespace {

using dc::game::FrameNameIsFace;
using dc::game::FrameNameIsLight;
using dc::game::FrameNameIsShade;

TEST(FrameName, FacesAndEyes) {
    EXPECT_TRUE(FrameNameIsFace("face__c"));
    EXPECT_TRUE(FrameNameIsFace("eye__cba"));
    EXPECT_TRUE(FrameNameIsFace("eye__cba2"));
    EXPECT_TRUE(FrameNameIsFace("EYE__CBY"));
    EXPECT_TRUE(FrameNameIsFace("l_eye__cba"));
    EXPECT_TRUE(FrameNameIsFace("r_eye__cba3"));
    EXPECT_FALSE(FrameNameIsFace("l_arm__c"));
    EXPECT_FALSE(FrameNameIsFace("meki1__czapp")); // a glow, not an eye
    EXPECT_FALSE(FrameNameIsFace("eyelid__c"));
    EXPECT_FALSE(FrameNameIsFace("face"));
    EXPECT_FALSE(FrameNameIsFace("sky__c"));
}

TEST(FrameName, Shade) {
    EXPECT_TRUE(FrameNameIsShade("kage__A01z"));
    EXPECT_TRUE(FrameNameIsShade("e02h10kage__a01z"));
    EXPECT_TRUE(FrameNameIsShade("rou1kage__a01z"));
    EXPECT_TRUE(FrameNameIsShade("kage"));
    EXPECT_FALSE(FrameNameIsShade("face__c"));
    EXPECT_FALSE(FrameNameIsShade("ka__ge"));
    EXPECT_FALSE(FrameNameIsShade("tukikage__a7f")); // moonlight
    // The shade not named for it: whole names only.
    EXPECT_TRUE(FrameNameIsShade("02__A01z"));
    EXPECT_TRUE(FrameNameIsShade("to__A01z_5"));
    EXPECT_TRUE(FrameNameIsShade("yane__a01z"));
    EXPECT_FALSE(FrameNameIsShade("02__A01zN"));
    EXPECT_FALSE(FrameNameIsShade("kawa2__a01z")); // a river
    EXPECT_FALSE(FrameNameIsShade("to"));
    EXPECT_FALSE(FrameNameIsShade("02__A01z", false)); // a pack's model's frame
    EXPECT_TRUE(FrameNameIsShade("kage__A01z", false));
    EXPECT_TRUE(FrameNameIsShade("2Fkage__a01zn"));
}

TEST(FrameName, Lights) {
    EXPECT_TRUE(FrameNameIsLight("win1__cf"));
    EXPECT_FALSE(FrameNameIsLight("face__c")); // fogged: not a light
    EXPECT_FALSE(FrameNameIsLight("sky__CFS"));
    EXPECT_FALSE(FrameNameIsLight("tenkyu__CFS"));
}

} // namespace
