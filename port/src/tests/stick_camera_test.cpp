#include <gtest/gtest.h>

#include <cmath>
#include <numbers>

#include "input/stick_camera.hpp"

namespace dc::test {

using namespace dc::input;

namespace {

constexpr float kDegree = std::numbers::pi_v<float> / 180.0f;

} // namespace

TEST(StickCamera, TheCurveIsFineNearTheCentreAndWholeAtTheEdge) {
    EXPECT_FLOAT_EQ(StickCameraCurve(0.0f), 0.0f);
    EXPECT_FLOAT_EQ(StickCameraCurve(1.0f), 1.0f);
    EXPECT_FLOAT_EQ(StickCameraCurve(-1.0f), -1.0f);
    EXPECT_FLOAT_EQ(StickCameraCurve(2.0f), 1.0f); // past full tilt is full tilt
    EXPECT_LT(StickCameraCurve(0.5f), 0.5f);       // slower than the tilt in the middle
    EXPECT_GT(StickCameraCurve(0.5f), 0.0f);
    EXPECT_FLOAT_EQ(StickCameraCurve(-0.3f), -StickCameraCurve(0.3f));
    float last = 0.0f;
    for (int i = 1; i <= 100; i++) {
        const float now = StickCameraCurve(static_cast<float>(i) / 100.0f);
        EXPECT_GT(now, last);
        last = now;
    }
}

TEST(StickCamera, SpeedsRiseWithTheSettingWithinTheirRange) {
    EXPECT_NEAR(StickCameraTurnSpeed(5), 210.0f * kDegree, 1e-4f);
    EXPECT_NEAR(StickCameraTurnSpeed(1), 90.0f * kDegree, 1e-4f);
    EXPECT_NEAR(StickCameraTurnSpeed(10), 360.0f * kDegree, 1e-4f);
    EXPECT_NEAR(StickCameraTiltSpeed(5), 120.0f * kDegree, 1e-4f);
    EXPECT_FLOAT_EQ(StickCameraTurnSpeed(0), StickCameraTurnSpeed(1));
    EXPECT_FLOAT_EQ(StickCameraTurnSpeed(11), StickCameraTurnSpeed(10));
    for (int speed = 2; speed <= 10; speed++) {
        EXPECT_GT(StickCameraTurnSpeed(speed), StickCameraTurnSpeed(speed - 1));
        EXPECT_GT(StickCameraTiltSpeed(speed), StickCameraTiltSpeed(speed - 1));
    }
}

TEST(StickCamera, TheSpeedFollowsTheStickSoonAndStops) {
    const float dt = 1.0f / 60.0f;
    float       speed = 0.0f;
    // Most of the way within a tenth of a second, never past the target.
    for (int tick = 0; tick < 6; tick++) {
        speed = StickCameraEase(speed, 3.0f, dt);
        EXPECT_LE(speed, 3.0f);
    }
    EXPECT_GT(speed, 2.5f);
    // Let go: it comes to a full stop, not a creep.
    for (int tick = 0; tick < 60; tick++) {
        speed = StickCameraEase(speed, 0.0f, dt);
    }
    EXPECT_EQ(speed, 0.0f);
}

} // namespace dc::test
