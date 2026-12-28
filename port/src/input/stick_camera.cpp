#include "input/stick_camera.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

#include "platform/clock.hpp"
#include "platform/config.hpp"
#include "platform/input.hpp"

namespace dc::input {

using namespace dc::platform;

namespace {

constexpr float kDegree = std::numbers::pi_v<float> / 180.0f;
// The curve's linear share: the rest is the tilt cubed (fine aim near the centre). Kept mild, as the gyro reaches the camera as the stick.
constexpr float kLinear = 0.45f;
// How long the speed takes to follow the stick: about two thirds of the way in this time, so the camera starts and stops softly without
// trailing the hand.
constexpr float kEaseSeconds = 0.05f;
// Speeds under this, in radians a tick, are a stop.
constexpr float kStopped = 1e-5f;

struct Axis {
    std::uint64_t read = 0;
    float         speed = 0.0f; // radians a second
    float         step = 0.0f;  // the read's turn, radians
};

Axis g_yaw;
Axis g_pitch;

float Step(Axis &axis, float stick, float top) {
    if (!ModernCamera()) {
        axis = {};
        return 0.0f;
    }
    const std::uint64_t read = InputGetMouseLook().read;
    if (read == axis.read && read != 0) {
        return axis.step;
    }
    // A camera not asked for since an earlier read (a menu, a cutscene) starts again from rest.
    if (axis.read == 0 || read != axis.read + 1) {
        axis.speed = 0.0f;
    }
    const double rate = ClockTickRate();
    const float  dt = rate > 0.0 ? static_cast<float>(1.0 / rate) : 1.0f / 60.0f;
    axis.speed = StickCameraEase(axis.speed, StickCameraCurve(stick) * top, dt);
    axis.step = axis.speed * dt;
    axis.read = read;
    return axis.step;
}

} // namespace

bool ModernCamera() {
    return ConfigGet().camera_modern;
}

bool CameraAutoTurn() {
    return !ConfigGet().camera_modern || ConfigGet().camera_auto_turn;
}

float StickCameraCurve(float tilt) {
    const float t = std::clamp(tilt, -1.0f, 1.0f);
    return kLinear * t + (1.0f - kLinear) * t * t * t;
}

// 90 to 360 degrees a second; 5 is 210, about a modern action game's default.
float StickCameraTurnSpeed(int speed) {
    return (60.0f + 30.0f * static_cast<float>(std::clamp(speed, 1, 10))) * kDegree;
}

// 56 to 200 degrees a second; 5 is 120.
float StickCameraTiltSpeed(int speed) {
    return (40.0f + 16.0f * static_cast<float>(std::clamp(speed, 1, 10))) * kDegree;
}

float StickCameraEase(float speed, float target, float dt) {
    const float eased = speed + (target - speed) * (1.0f - std::exp(-dt / kEaseSeconds));
    return target == 0.0f && std::abs(eased) * dt < kStopped ? 0.0f : eased;
}

float StickCameraYaw(float stick) {
    return Step(g_yaw, stick, StickCameraTurnSpeed(ConfigGet().camera_speed_x));
}

float StickCameraPitch(float stick) {
    // The stick's Y grows downward: up (negative) looks up.
    return Step(g_pitch, -stick, StickCameraTiltSpeed(ConfigGet().camera_speed_y));
}

} // namespace dc::input
