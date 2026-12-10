#pragma once

// Handing the keyboard and controllers to the game the launcher starts.
//
// Windows lets a new window take the foreground only while the process that started it is the foreground one. A launcher that quits
// as soon as it has started the game is gone before the game's window appears, so the game opens behind whatever had focus, and SDL
// ignores the controllers until the player clicks into it. So on Windows the launcher waits for the game's window before quitting, and
// allows the game the foreground as well. It still won't come in front if the player switches windows meanwhile, or something has
// locked the foreground. Elsewhere the desktop gives a new window focus of itself, and these do nothing.

#include <SDL3/SDL.h>

namespace noktus::launcher {

// Lets the started process take the foreground (Windows' AllowSetForegroundWindow). Nothing elsewhere.
void AllowForeground(SDL_Process *process);

// Whether the started process shows a window of its own yet, not counting the console window Windows gives the game (a console
// program). Windows only: elsewhere true at once, as nothing waits for it.
bool ShowsWindow(SDL_Process *process);

} // namespace noktus::launcher
