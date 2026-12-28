#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

/**
 * What packs' scripts put on the HUD (docs/SCRIPTING.md, "Calls"): bars and lines of text (game.render.bar_register, layer_register), drawn
 * by the game's scenes `game:script_hud` and `game:boss_bar` in a column under the dungeon's status at the top left (the same column at
 * the top left in a town) and, for a boss bar, wide at the bottom centre; and the named values a pack's own HUD scene shows
 * (game.ui.hud_set, a scene's `script_value`). Held for the session, not a save's, as the scripts are.
 */
namespace dc::ui::script_hud {

/** Bars and lines on the HUD, every pack's together, as Jeffie's API allows. */
inline constexpr std::size_t kMostEntries = 12;
/** A bar's label and a line, in characters (Unicode code points). */
inline constexpr std::size_t kMostLabel = 24;
inline constexpr std::size_t kMostText = 48;
/** A pack's named values, a name's characters and a text value's. */
inline constexpr std::size_t kMostValues = 32;
inline constexpr std::size_t kMostName = 32;
inline constexpr std::size_t kMostValueText = 48;

/** Where an entry shows: a town (or an interior), a dungeon, or both. */
enum class Where : std::uint8_t {
    Town = 1,
    Dungeon = 2,
    Both = 3
};

struct Rgb {
    std::uint8_t r = 0;
    std::uint8_t g = 0;
    std::uint8_t b = 0;
};

struct Bar {
    std::string        label;
    double             current = 0.0;
    double             max = 1.0;
    bool               boss = false;
    std::optional<Rgb> color; /**< Its fill; none: the weapon gauge's. */
    Where              where = Where::Both;
};

struct Line {
    std::string text;
    Where       where = Where::Both;
};

struct Entry {
    std::string             id; /**< pack:local */
    std::variant<Bar, Line> what;
};

enum class Placed : std::uint8_t {
    Added,
    Updated,
    Full,      /**< kMostEntries are on the HUD already. */
    OtherKind, /**< The ID is a bar's and a line was asked for, or the other way. */
    BossShown, /**< Another bar is the boss bar. */
};

/** A bar by its ID: added after the others, or changed in its place. */
Placed SetBar(const std::string &id, Bar bar);

/** A line by its ID, as SetBar. */
Placed SetLine(const std::string &id, Line line);

/** Takes a bar or a line away; false where there's none of that kind by the ID. */
bool RemoveBar(std::string_view id);
bool RemoveLine(std::string_view id);

/** Every entry, in the order they were added. */
const std::vector<Entry> &Entries();

/** The boss bar's ID; empty with none. */
std::string_view BossBar();

/** How full a bar is, a rounded percentage, 0 to 100. */
int Percent(const Bar &bar);

/** A value a pack's script set for its HUD scenes. */
using Value = std::variant<double, bool, std::string>;

/** Sets one of a pack's values, by its qualified name (pack:name); false where the pack holds kMostValues others already. */
bool SetValue(std::string_view pack, const std::string &name, Value value);

/** How many values a pack holds. */
std::size_t ValueCount(std::string_view pack);

/** A value by its qualified name; null for one never set. */
const Value *FindValue(std::string_view name);

/** A value as a text shows it: a whole number without decimals, others with up to two; true or false; text as it is. Empty for none. */
std::string ValueText(const Value *value);

/** A value as a bar takes it: a number, a boolean as 1 or 0, text that is a number; 0 for anything else. */
double ValueNumber(const Value *value);

/** Takes away every entry and value of a pack's, as its scripts are stopped or suspended. */
void RemovePack(std::string_view pack);

/** Forgets every entry and value (between tests). */
void Clear();

/** Draws the column, and the boss bar, in a town (walking, over the town's HUD). */
void DrawTown();

/**
 * Draws them in a dungeon, the column moved down as the status block is (top: where the block's top is, as it slides and shakes), and
 * both as faded as the block is out of sight (shown: 0 with it hidden above the screen, 1 with it in place).
 */
void DrawDungeon(float top, float shown);

} // namespace dc::ui::script_hud
