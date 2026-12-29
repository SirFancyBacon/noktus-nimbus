#include <gtest/gtest.h>

#include <filesystem>
#include <string>
#include <system_error>

#include "dun/gameloop.hpp"
#include "gamepad.hpp"
#include "input/controls.hpp"
#include "platform/config.hpp"
#include "platform/paths.hpp"
#include "platform_fixture.hpp"

namespace dc::test {

using namespace dc::game;
using namespace dc::input;
using namespace dc::platform;

namespace {

// A button layout for the length of a test, the settings and the save folder put back after.
struct LayoutScope {
    std::filesystem::path before = PathsSaveRoot();
    s32                   ok = PadInput_OK;
    s32                   no = PadInput_NO;
    std::filesystem::path root =
        std::filesystem::temp_directory_path() / ("chronicle-controls-test-" + std::to_string(dc::test::ProcessId()));

    explicit LayoutScope(bool type_b, bool modern_camera = true) {
        PathsSetSaveRoot(root);
        Config config;
        config.control_type_b = type_b;
        config.camera_modern = modern_camera;
        EXPECT_TRUE(ConfigChange(config));
        PadInput_OK = PAD_CROSS; // as the dungeon sets them for every language but Japanese
        PadInput_NO = PAD_CIRCLE;
    }

    ~LayoutScope() {
        ConfigChange(Config{});
        PathsSetSaveRoot(before);
        PadInput_OK = ok;
        PadInput_NO = no;
        std::error_code error;
        std::filesystem::remove_all(root, error);
    }
};

using controls::Action;

} // namespace

TEST(Controls, TypeAIsThePs2sButtons) {
    const LayoutScope a(false);
    EXPECT_FALSE(controls::TypeB());
    EXPECT_EQ(controls::Button(Action::Attack), PAD_CROSS);
    EXPECT_EQ(controls::Button(Action::Interact), PAD_CROSS);
    EXPECT_EQ(controls::Button(Action::Guard), PAD_R1);
    EXPECT_EQ(controls::Button(Action::LockOn), PAD_CIRCLE);
    EXPECT_EQ(controls::Button(Action::NextTarget), PAD_L1);
    EXPECT_EQ(controls::Button(Action::FirstPerson), PAD_R2);
    EXPECT_EQ(controls::Button(Action::CameraBehind), PAD_L2);
    EXPECT_EQ(controls::Button(Action::TownCameraBehind), PAD_CIRCLE);
    EXPECT_EQ(controls::Button(Action::CameraTurnLeft), PAD_L1);
    EXPECT_EQ(controls::Button(Action::CameraTurnRight), PAD_R1);
}

TEST(Controls, TheModernCameraLeavesTheLockOnToTheFraming) {
    const LayoutScope a(false);
    EXPECT_EQ(controls::CameraStickX(0.8f, true), 0.0f);
    EXPECT_EQ(controls::CameraStickX(0.8f, false), 0.8f);
}

TEST(Controls, TypeAWithTheOriginalCameraTurnsByTheStickWhileLockedOn) {
    const LayoutScope a(false, false);
    EXPECT_EQ(controls::CameraStickX(0.8f, true), 0.8f);
}

TEST(Controls, TypeBIsAModernLayout) {
    const LayoutScope b(true);
    EXPECT_TRUE(controls::TypeB());
    EXPECT_EQ(controls::Button(Action::Attack), PAD_R1);
    EXPECT_EQ(controls::Button(Action::Interact), PAD_CROSS);
    EXPECT_EQ(controls::Button(Action::Guard), PAD_L1);
    EXPECT_EQ(controls::Button(Action::FirstPerson), PAD_L2);
    EXPECT_EQ(controls::Button(Action::TownCameraBehind), PAD_R3);
    // Lock-on and the next target aren't one button's Down: R3's press and the right stick's flick.
    EXPECT_EQ(controls::Button(Action::LockOn), 0);
    EXPECT_EQ(controls::Button(Action::NextTarget), 0);
    // R1 and L1 attack and guard, so they don't turn the camera, nor does L2 swing it behind.
    EXPECT_EQ(controls::Button(Action::CameraTurnLeft), 0);
    EXPECT_EQ(controls::Button(Action::CameraTurnRight), 0);
    EXPECT_EQ(controls::Button(Action::CameraBehind), 0);
    // Locked on, the right stick picks the target, not the camera.
    EXPECT_EQ(controls::CameraStickX(0.8f, true), 0.0f);
    EXPECT_EQ(controls::CameraStickX(0.8f, false), 0.8f);
}

TEST(Controls, AFlickIsOnePressUntilTheStickRests) {
    bool armed = true;
    EXPECT_FALSE(controls::Flick(0.0f, armed));
    EXPECT_FALSE(controls::Flick(0.5f, armed)); // not far enough
    EXPECT_TRUE(controls::Flick(0.9f, armed));  // past the flick: one press
    EXPECT_FALSE(controls::Flick(1.0f, armed)); // held: no more
    EXPECT_FALSE(controls::Flick(0.5f, armed)); // easing back but not at rest
    EXPECT_FALSE(controls::Flick(0.8f, armed)); // so pushing again isn't a second flick
    EXPECT_FALSE(controls::Flick(0.1f, armed)); // at rest: armed again
    EXPECT_TRUE(controls::Flick(-0.9f, armed)); // either way
}

TEST(Controls, TheLayoutSettingRoundTrips) {
    EXPECT_FALSE(ConfigParse("").control_type_b);
    const Config b = ConfigParse(R"({"input":{"controls":"type_b","camera":"modern"}})");
    EXPECT_TRUE(b.control_type_b);
    EXPECT_EQ(ConfigParse(ConfigSerialize(b)), b);
    EXPECT_FALSE(ConfigParse(R"({"input":{"controls":"elden"}})").control_type_b);
    EXPECT_FALSE(ConfigAppliesOnRestart("input.controls"));
}

} // namespace dc::test
