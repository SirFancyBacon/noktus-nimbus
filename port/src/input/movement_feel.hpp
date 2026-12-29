#pragma once

// The Modern camera's movement feel (Options, Controls, Camera: Modern; Original keeps the PS2's): a walking character turns towards
// where the stick points with an ease out rather than the PS2's even steps and snap, and walks or runs by how far the stick is pushed in
// any direction. Speeds, collision, attacks' turns, lock-on's facing and dodges are the PS2's. And the lock-on's camera eases round behind
// the player towards the target rather than turning in eighths of a half turn.

namespace dc::input {

/** Whether the movement feel is the Modern camera's (it follows the Camera row). */
bool ModernMovement();

/** A walking turn this tick: `current` towards `heading` (radians), the new facing: 45 degrees in 4 ticks, 90 in 6, half a turn in 11. */
float TurnStep(float current, float heading);

/** Whether a stick pushed this far (each axis -1 to 1) runs rather than walks: by its distance from the centre, as the town's walk. */
bool StickRuns(float x, float y);

/** How far the stick is pushed, for the walk's speed: its distance from the centre (the PS2's dungeon took the larger axis). */
float StickTilt(float x, float y);

/**
 * The lock-on camera's angle this tick: `angle` towards `want` (radians), a tenth of the way to the edge of the turn it leaves alone (the
 * PS2's `range`, at most 20 degrees) a tick. The caller turns the camera by it at once (MouseLookTurnOrbit), as the follow camera's own
 * easing would slow it again.
 */
float LockOnFraming(float angle, float want, float range);

} // namespace dc::input
