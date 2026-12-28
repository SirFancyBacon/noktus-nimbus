#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace dc::game {
class CCharacter;
} // namespace dc::game

/**
 * A pack's script's question (docs/SCRIPTING.md, `ui.choice_open`): asked as the game asks its own, through the dialog framework
 * (dialog::OpenQuestion) in a window set up as retail's (a town's choice prompt, a dungeon event's window), its title over the options,
 * the hand on one of them; the option's subtitle and lines in the help window under it. One at a time: it waits until the player walks
 * freely in a town, an interior or a dungeon, and holds play while it's up as the game's own questions hold it. The pick, or backing out,
 * is game.ui.choice_made.
 */
namespace dc::dialog::script_choice {

inline constexpr std::size_t kMostOptions = 6;
inline constexpr std::size_t kMostLines = 10;
/** Its texts, in bytes, as Jeffie's API has them. */
inline constexpr std::size_t kMostId = 48;
inline constexpr std::size_t kMostTitle = 64;
inline constexpr std::size_t kMostSubtitle = 96;
inline constexpr std::size_t kMostOptionTitle = 48;
inline constexpr std::size_t kMostOptionSubtitle = 64;
inline constexpr std::size_t kMostLine = 96;

/** How a line of an option's help is lettered: the game's text colours (good green, bad yellow, dim grey, gold gold). */
enum class Tone : std::uint8_t {
    Plain,
    Good,
    Bad,
    Dim,
    Gold
};

struct Line {
    std::string text;
    Tone        tone = Tone::Plain;
};

struct Option {
    std::string       title;
    std::string       subtitle;
    std::vector<Line> lines;
};

struct Request {
    std::string         id; /**< pack:local */
    std::string         pack;
    std::string         title;
    std::string         subtitle;
    std::vector<Option> options;
    bool                cancel = false; /**< Whether Circle backs out. */
    int                 cursor = 0;     /**< The option the hand starts on, from 0. */
};

/** Queues a question, to show once the player walks freely; false where one is waiting or showing already (one taken back and not yet
 * ended aside: this one follows it). */
bool Open(Request request);

/** Takes back a pack's question, waiting or showing, with no game.ui.choice_made; false where it has none. */
bool Close(std::string_view pack);

/** The question waiting or showing; null for none. */
const Request *Current();

/** Whether it's showing, play held for it. */
bool Showing();

/**
 * One tick of a town's or an interior's walk (editloop.cpp, edit_in.cpp): free is whether the player walks freely, the question aside;
 * walking whether the game is in its walk at all. A question waiting starts there, over the player as retail's choice prompts are, read
 * from the next tick on; one showing reads the pad (and waits, unseen, while the game isn't walking); it ends once picked or backed out
 * of, game.ui.choice_made said. The play time waits meanwhile, and the town's clock while Showing().
 */
void StepWalk(game::CCharacter *player, bool free, bool walking);

/** A dungeon's tick of free play: true where a question waiting starts now, the dungeon to hold play for it (movechara.cpp). */
bool BeginDungeon();

/** One tick of a dungeon's question: false once it has ended, play to go on. */
bool StepDungeon();

/** Draws the question showing, its window and its help, where the town's, an interior's or the dungeon's windows are drawn. */
void Draw();

/** Whether the mouse works the question, for MenuMouseUpdate (menu_mouse.cpp) ahead of the game's read of the pad. */
bool MouseOpen();

/** The mouse as it works a villager's conversation: hovering an option puts the hand on it; a click presses the pad's button. */
void MouseUpdate();

/** The question gone: its mouse given back. */
void MouseRelease();

/** Forgets a pack's question, as its scripts stop: one showing closes as taken back. */
void RemovePack(std::string_view pack);

/** Forgets the question (between tests). */
void Clear();

} // namespace dc::dialog::script_choice
