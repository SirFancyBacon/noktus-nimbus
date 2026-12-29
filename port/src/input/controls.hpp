#pragma once

// The field's controls (Options, Controls, Button Layout): the dungeon's and the town's walk ask for game actions, and the layout gives
// each its button. Type A is the PS2's layout, every action read as the game always read it; Type B is a modern action game's: R1
// attacks, L1 guards, Cross interacts, R3 locks on (or swings the camera behind with nothing to lock on to), a flick of the right stick
// changes target, L2 looks in first person, and R1 and L1 no longer turn the camera. Menus and messages read the PS2's buttons in
// both: confirm is Cross and cancel Circle. Read in the same tick as the pad: nothing waits a frame.

namespace dc::input::controls {

enum class Action {
    Attack,           // starts and holds an attack (charges, combos)
    Interact,         // opens, talks, a door's or an event's button
    Guard,            // held while locked on
    LockOn,           // locks on, lets go, or with nothing near swings the camera behind
    NextTarget,       // the next target while locked on
    FirstPerson,      // into and out of the first-person view
    CameraBehind,     // held: the dungeon's camera behind the character
    TownCameraBehind, // the town's: swings the camera behind over thirty frames
    CameraTurnLeft,   // held: turns the camera left (R1 and L1 unlocked, Type A only)
    CameraTurnRight,
};

/** Whether Type B is chosen. */
bool TypeB();

/**
 * The PS2 button (PAD_*) the layout gives an action, for the town's readers, which gate them themselves (PadOn, PadDown, EdPadOn); 0
 * where it has none. NextTarget's and Type B's LockOn are not one button: ask Pressed.
 */
int Button(Action action);

/** Whether the action's button went down this read (GamePad.Down for the dungeon; Type B's R3 and the right stick's flick, its own). */
bool Pressed(Action action);

/** Whether the action's button is held (GamePad.On). */
bool Held(Action action);

/** The right stick's X for the camera: locked on, Type B and the Modern camera leave the camera to the lock-on (Type B's stick choosing the target). */
float CameraStickX(float stick, bool locked_on);

/** Once a pad read, from CGamePad::UpDate: R3's press and the right stick's flick, found on the read itself. */
void Tick();

/**
 * One read of the flick: a stick's X past `kFlick` from rest, armed again once it's back under `kRest`. For tests and Tick: `armed` is
 * kept between reads.
 */
bool            Flick(float x, bool &armed);
constexpr float kFlick = 0.75f;
constexpr float kRest = 0.35f;

} // namespace dc::input::controls
