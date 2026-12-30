#pragma once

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

} // namespace dc::ui::boss_caption
