#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

/**
 * The bosses' name captions (DIVINE BEAST / DRAN): the card a boss's event shows as its fight begins, drawn on the UI framework
 * (game:boss_caption) in the bosses' name font in place of the disc's picture of it (boss_1 to boss_7, a 256 by 128 card).
 */
namespace dc::ui::boss_caption {

/** The captions' translation keys (boss.caption.<boss>.top, .name) and their English. */
std::vector<std::pair<std::string, std::string>> Strings();

/** The boss a picture's name is the caption of (boss_1 to boss_7: 1 to 7), or 0 for another picture. */
int BossOfPicture(std::string_view name);

/**
 * Draws boss's caption (1 to 7) in the card at x, y (the logical screen's, as the event's sprites are placed) at alpha (0 to 128, as
 * retail's sprites), in the language being played, its shadow at Options' Boss Name Shadow. False for another boss or with the font
 * missing, where the caller draws the disc's picture.
 */
bool Draw(int boss, float x, float y, int alpha);

/** A pack's boss card (game.ui.boss_card): its lines as the caption's, and how many ticks it shows. */
struct ScriptCard {
    std::string pack;
    std::string kicker;  /**< The smaller line above the name; empty for none. */
    std::string name;    /**< The name: the large line. */
    std::string epithet; /**< A smaller line under the name; empty for none. */
    int         frames = 180;
};

inline constexpr std::size_t kMostName = 40;
inline constexpr std::size_t kMostKicker = 48;
inline constexpr std::size_t kMostEpithet = 64;
inline constexpr int         kLeastFrames = 30;
inline constexpr int         kMostFrames = 600;
inline constexpr int         kDefaultFrames = 180;

/**
 * Queues a pack's card, to show once the player can act freely in a dungeon, play held while it shows; false where one is waiting or
 * showing already.
 */
bool Ask(ScriptCard card);

/** A dungeon's tick of free play: true where a card waiting starts now, the dungeon to hold play for it (movechara.cpp). */
bool BeginDungeon();

/** One tick of the card showing: false once it has ended, play to go on. */
bool StepDungeon();

/** Whether a card is waiting or showing. */
bool Busy();

/** Draws the card showing, easing in and out, where the dungeon's windows are drawn. */
void DrawScript();

/** Forgets a pack's card, as its scripts stop: one showing ends. */
void RemovePack(std::string_view pack);

/** Forgets the card (as the scripts start again, as a save loads, and between tests). */
void ClearScript();

/**
 * A mode of the game starting (app/gameloop.cpp): any but a dungeon forgets the card, which shows in a dungeon only (the one it was asked
 * in, left); a dungeon starting again keeps one waiting, to show once the player walks freely, and one showing waits again.
 */
void ModeStarts(bool dungeon);

} // namespace dc::ui::boss_caption
