#include "input/controls.hpp"

#include <cmath>

#include "dun/gameloop.hpp"
#include "gamepad.hpp"
#include "input/stick_camera.hpp"
#include "platform/config.hpp"
#include "platform/input.hpp"

namespace dc::input::controls {

using namespace dc::game;
using namespace dc::platform;

namespace {

// This read's edges that aren't one button's GamePad.Down: Type B's R3 (Down never reports the stick presses outside the developer's
// menu) and the right stick's flick.
struct Edges {
    bool r3_held = false;
    bool r3_pressed = false;
    bool flick_armed = true;
    bool flicked = false;
};

Edges g_edges;

} // namespace

bool TypeB() {
    return ConfigGet().control_type_b;
}

int Button(Action action) {
    const bool b = TypeB();
    switch (action) {
        case Action::Attack:
            return b ? PAD_R1 : PadInput_OK;
        case Action::Interact:
            return PadInput_OK;
        case Action::Guard:
            return b ? PAD_L1 : PAD_R1;
        case Action::LockOn:
            return b ? 0 : PadInput_NO;
        case Action::NextTarget:
            return b ? 0 : PAD_L1;
        case Action::FirstPerson:
            return b ? PAD_L2 : PAD_R2;
        case Action::CameraBehind:
            return b ? 0 : PAD_L2;
        case Action::TownCameraBehind:
            return b ? PAD_R3 : PAD_CIRCLE;
        case Action::CameraTurnLeft:
            return b ? 0 : PAD_L1;
        case Action::CameraTurnRight:
            return b ? 0 : PAD_R1;
    }
    return 0;
}

bool Pressed(Action action) {
    if (TypeB()) {
        if (action == Action::LockOn) {
            return g_edges.r3_pressed;
        }
        if (action == Action::NextTarget) {
            return g_edges.flicked;
        }
    }
    const int button = Button(action);
    return button != 0 && GamePad.Down(button) != 0;
}

bool Held(Action action) {
    const int button = Button(action);
    return button != 0 && GamePad.On(button) != 0;
}

float CameraStickX(float stick, bool locked_on) {
    // Locked on, the lock-on frames the camera (Type B's stick picks the target; the Modern camera's lets the framing be).
    return locked_on && (TypeB() || ModernCamera()) ? 0.0f : stick;
}

bool Flick(float x, bool &armed) {
    if (std::abs(x) < kRest) {
        armed = true;
        return false;
    }
    if (armed && std::abs(x) >= kFlick) {
        armed = false;
        return true;
    }
    return false;
}

void Tick() {
    // The middle mouse button presses R3 and resets the zoom (input.bindings.zoom_reset): a press that resets the zoom isn't a lock-on.
    const bool r3 = GamePad.On(PAD_R3) != 0;
    g_edges.r3_pressed = r3 && !g_edges.r3_held && !InputGetMouseLook().zoom_reset;
    g_edges.r3_held = r3;
    g_edges.flicked = Flick(GamePad.GetRXf(), g_edges.flick_armed);
}

} // namespace dc::input::controls
