#include "input/movement_feel.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

#include "input/stick_camera.hpp"

namespace dc::input {

namespace {

constexpr float kPi = std::numbers::pi_v<float>;
constexpr float kDegree = kPi / 180.0f;
// A walking turn takes this share of what's left each tick, at most this much, slowing into the facing, and takes the last few degrees at
// once: a 45-degree turn in 4 ticks, 90 in 6 and a half turn in 11 (the PS2's 3, 6 and 12), so an attack straight after one goes where
// it would have.
constexpr float kTurnShare = 0.5f;
constexpr float kTurnMost = 20.0f * kDegree;
constexpr float kTurnSnap = 8.0f * kDegree;
// The most of a turn the Modern lock-on leaves alone, so the camera stays nearly behind the player (the stick leaves it to the lock-on).
constexpr float kFramingRange = 20.0f * kDegree;
// The lock-on camera closes this share of the gap a tick, outside the turn it leaves alone.
constexpr float kFramingShare = 0.10f;
constexpr float kRun = 0.85f;

float Wrap(float angle) {
    return std::remainder(angle, 2.0f * kPi);
}

} // namespace

bool ModernMovement() {
    return ModernCamera();
}

float TurnStep(float current, float heading) {
    const float delta = Wrap(heading - current);
    const float size = std::abs(delta);
    if (size <= kTurnSnap) {
        return Wrap(heading);
    }
    const float step = std::min(size * kTurnShare, kTurnMost);
    return Wrap(current + std::copysign(step, delta));
}

bool StickRuns(float x, float y) {
    return std::hypot(x, y) >= kRun;
}

float StickTilt(float x, float y) {
    return std::min(std::hypot(x, y), 1.0f);
}

float LockOnFraming(float angle, float want, float range) {
    range = std::min(range, kFramingRange);
    const float delta = Wrap(want - angle);
    if (std::abs(delta) <= range) {
        return angle;
    }
    // Closing on the edge of the turn it leaves alone, not on behind the player: the camera stops easing where the PS2's stopped turning.
    const float edge = delta - std::copysign(range, delta);
    const float step = std::min(std::abs(edge), std::abs(edge) * kFramingShare + 0.2f * kDegree);
    return Wrap(angle + std::copysign(step, edge));
}

} // namespace dc::input
