#pragma once

#include <cstdint>

// The Modern camera (Options, Controls, Camera): the right stick turns and tilts the third-person cameras at a speed, as a modern action
// game's does, rather than by the PS2's steps. Its turn and tilt each pad read join the mouse's (input/mouse_look.hpp), so they take the
// mouse's path: the turn at once, the town's checked against its walls, the tilt an angle of the view the follow camera's height is
// worked out from, the game's own height easing held while the player tilts. With the Original camera the stick is the PS2's.

namespace dc::input {

/** Whether the Modern camera is on. */
bool ModernCamera();

/** Whether the camera swings behind a walking character as the PS2's does: always with the Original camera, with Camera Auto-Turn on in Modern. */
bool CameraAutoTurn();

/** The response curve: a stick's tilt (-1 to 1, past the dead zone) to the share of the camera's top speed, fine near the centre, whole at the edge. */
float StickCameraCurve(float tilt);

/** The top speeds of the camera's turn and tilt at a Camera Speed (1 to 10), in radians a second. */
float StickCameraTurnSpeed(int speed);
float StickCameraTiltSpeed(int speed);

/**
 * The Modern camera's turn this pad read from the right stick's X (GetRXf), in radians, positive turning right as the mouse's yaw does; its
 * speed eased over a few ticks. The first call of a pad read moves it on; others in the same read give the same. 0 with the Original camera.
 */
float StickCameraYaw(float stick);

/** As StickCameraYaw, the tilt from the right stick's Y (GetRYf), positive looking up as the mouse's pitch does: the stick up looks up. */
float StickCameraPitch(float stick);

/** One axis's eased speed, for tests: `speed` (radians a second) moved toward `target` over `dt` seconds. */
float StickCameraEase(float speed, float target, float dt);

} // namespace dc::input
