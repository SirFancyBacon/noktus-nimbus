#pragma once

#include <cstddef>
#include <deque>
#include <string>
#include <string_view>

/**
 * Notices a pack's script shows the player (game.ui.notify; docs/SCRIPTING.md, "Calls"), in the game's own message windows: in a
 * dungeon the message window at the bottom right, where its floor's hints and warnings show (DngMes1); in a town the system message
 * window at the bottom, where "Got the Bread" shows. One at a time, each while the player walks freely and the game's own message
 * doesn't have the window, counting down only while shown.
 */
namespace dc::ui::notices {

/** A notice's text: 1 to kMostBytes bytes of UTF-8. */
inline constexpr std::size_t kMostBytes = 200;
/** How long a notice asks to be shown, in the game's frames, and the least it is: long enough to read. */
inline constexpr int kDefaultFrames = 240;
inline constexpr int kMostFrames = 3600;
inline constexpr int kLeastShown = 180;
/** The most notices held at once, the one showing among them. */
inline constexpr std::size_t kMostHeld = 4;

struct Notice {
    std::string text;
    int         frames = 0; /**< How long it's shown, at least kLeastShown. */
    int         left = 0;   /**< Frames of it still to show. */
};

/**
 * The notices waiting, in order, the first the one showing.
 */
class Queue {
public:
    enum class Queued : unsigned char {
        Added,
        Replaced,
        Full
    };

    /**
     * Adds a notice shown for frames (at least kLeastShown). A notice of the same text already held is replaced in its place: one
     * waiting takes the new time, the one showing keeps its own. Full, adding nothing, where kMostHeld are held.
     */
    Queued Push(std::string text, int frames);

    /**
     * One frame: where shown, the first notice counts down, and the one to show is given (null where none, or shown is false). A
     * notice whose time is up goes before the next is given.
     */
    const Notice *Tick(bool shown);

    [[nodiscard]] std::size_t Size() const { return held.size(); }

    [[nodiscard]] const std::deque<Notice> &Held() const { return held; }

    void Clear() { held.clear(); }

private:
    std::deque<Notice> held;
};

/** The game's notices. */
Queue &Notices();

/**
 * The notice's text laid out for a window: braces written as themselves, word-wrapped in the game's message font to width pixels,
 * at most rows rows, a longer text's last row ending in "...".
 */
std::string Layout(std::string_view text, float width, int rows);

/**
 * In the dungeon's frame drawing, after its message window: shows the next notice in that window where free (the player walks
 * freely and the game's own message doesn't have it).
 */
void DrawDungeon(bool free);

/**
 * In a town's frame drawing, after its system message: shows the next notice in that window where free.
 */
void DrawTown(bool free);

} // namespace dc::ui::notices
