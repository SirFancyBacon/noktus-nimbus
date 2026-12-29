#include <gtest/gtest.h>

#include <filesystem>
#include <string>

#include "options/controller_layout.hpp"

namespace dc::test {

using namespace dc::options;

namespace {

// The pictures' index as the repository has it (port/lang/textures/controllers), whatever was built or set up beside the tests.
struct RepoPictures {
    RepoPictures() {
        ControllerLayoutUseFolder(std::filesystem::path(__FILE__).parent_path().parent_path().parent_path() / "lang/textures/controllers");
    }

    ~RepoPictures() { ControllerLayoutUseFolder({}); }
};

} // namespace

// Every pad the button symbols name has a picture (lang/textures/controllers), and every button either layout draws a line to is on it.
TEST(ControllerLayout, EveryPadHasEveryButtonTheLayoutsPointAt) {
    const RepoPictures pictures;
    for (const char *style : {"ps3", "ps4", "ps5", "ps5color", "xbox", "switch", "steamdeck", "steamcontroller"}) {
        const std::string family = LayoutFamily(style);
        ASSERT_FALSE(family.empty()) << style;
        for (const bool type_b : {false, true}) {
            for (const Callout &callout : LayoutCallouts(type_b)) {
                float x = -1.0f;
                float y = -1.0f;
                ASSERT_TRUE(LayoutAnchor(family, callout.anchor, x, y)) << style << " " << callout.anchor;
                EXPECT_GE(x, 0.0f);
                EXPECT_LE(x, 1.0f);
                EXPECT_GE(y, 0.0f);
                EXPECT_LE(y, 1.0f);
            }
        }
    }
}

// The keyboard's keys are a list, not a pad.
TEST(ControllerLayout, TheKeyboardHasNoPicture) {
    const RepoPictures pictures;
    ASSERT_FALSE(LayoutFamily("xbox").empty());
    EXPECT_TRUE(LayoutFamily("keyboard").empty());
    EXPECT_TRUE(LayoutFamily("").empty());
}

// Each layout says what every field button does, once.
TEST(ControllerLayout, EachLayoutNamesEachButtonOnce) {
    for (const bool type_b : {false, true}) {
        const auto callouts = LayoutCallouts(type_b);
        EXPECT_GE(callouts.size(), 12U);
        for (std::size_t i = 0; i < callouts.size(); ++i) {
            for (std::size_t j = i + 1; j < callouts.size(); ++j) {
                EXPECT_NE(callouts[i].button, callouts[j].button) << callouts[i].anchor;
            }
        }
    }
    // Type B attacks with R1 and Type A with Cross, as input/controls has them.
    EXPECT_EQ(LayoutCallouts(false).front().button, glyphs::Button::Cross);
    EXPECT_EQ(LayoutCallouts(true).front().button, glyphs::Button::R1);
}

} // namespace dc::test
