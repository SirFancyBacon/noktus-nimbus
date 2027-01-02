#pragma once

#include <optional>
#include <string>
#include <string_view>

/**
 * @file
 * What packs' scripts ask of the random floors built from now on (docs/SCRIPTING.md, "dungeons.set_layout" and "set_modifiers"): a layout
 * (how many rooms, the square they're placed in, their sizes) and modifiers (percentages more rooms, monsters and treasure boxes), within
 * the game's own tables: its 20 by 20 grid, 16 rooms, 24 box slots and 15 of its 16 monster places. Not saved: a pack's last the session
 * (through the title and saves loaded) until its scripts are suspended. The floor builder asks it
 * (CDungeonMap::buildRandomMap, buildEventData; CMonstorUnit::ArrangementPos's callers); with nothing asked, every number is the game's,
 * so the floors it builds are retail's to the draw. This header includes no PS2 headers.
 */
namespace dc::dungeon {

/** The game's own: a floor's rooms, the square they're placed in (from the grid's top-left), and a room's sides, 3 or 4. */
inline constexpr int kGameRooms = 6;
inline constexpr int kGameArea = 16;
inline constexpr int kGameLeastSide = 3;
inline constexpr int kGameMostSide = 4;

/** The bounds a layout keeps to: the game's tables (a floor's 16 rooms) and grid (20 squares, the last rows the back floor's way). */
inline constexpr int kLeastRooms = 2;
inline constexpr int kMostRooms = 16;
inline constexpr int kLeastArea = 8;
inline constexpr int kMostArea = kGameArea;
inline constexpr int kLeastSide = 3; /**< A wall of 2 has no middle square for a door. */
inline constexpr int kMostSide = 6;
inline constexpr int kGrid = 20;

/** A floor's treasure boxes at most (CDungeonMap::boxes), and its monsters: 15 of its 16 places, one left free as the game leaves it,
    for a monster a floor's program places itself. */
inline constexpr int kMostBoxes = 24;
inline constexpr int kMostMonsters = 15;

/** A layout a pack's script asks for (game.dungeons.set_layout), checked by the caller against the bounds above. */
struct Layout {
    int rooms = kGameRooms;
    int area = kGameArea;
    int least_side = kGameLeastSide;
    int most_side = kGameMostSide;
};

/** A pack's modifiers (game.dungeons.set_modifiers): percentages, rooms and monsters 0 to 300, boxes -100 to 300. */
struct Modifiers {
    int rooms = 0;
    int monsters = 0;
    int boxes = 0;
};

/** Sets owner's layout, the latest asked winning over the others'; nothing takes owner's away. */
void SetLayout(const std::string &owner, std::optional<Layout> layout);

/** The layout in force: the latest a pack asked for that it hasn't taken away, or nothing for the game's own. */
std::optional<Layout> CurrentLayout();

/** Sets owner's modifiers, replacing its last; all zero takes them away. */
void SetModifiers(const std::string &owner, Modifiers modifiers);

/** Every pack's modifiers added together, each total kept to its bounds (rooms and monsters 0 to 300, boxes -100 to 300). */
Modifiers TotalModifiers();

/** A pack's layout and modifiers taken away (its scripts suspended). */
void ForgetRequestsOf(std::string_view owner);

/** Every pack's requests taken away (tests: a pack's last the session, until its scripts are suspended). */
void ForgetAllRequests();

/** What the floor builder draws a floor's rooms with. */
struct FloorShape {
    int rooms = kGameRooms;
    int area = kGameArea;
    int least_side = kGameLeastSide;
    int side_span = kGameMostSide - kGameLeastSide + 1; /**< How many sides a room's may be: the game draws 0 or 1 more than the least. */
};

/** The shape of the floor the game builds with game_rooms rooms: the layout's in force, then the rooms modifier, to the 16 rooms at most. */
FloorShape ShapeForFloor(int game_rooms);

/** The monsters placed where the game places game_count: the monsters modifier's more, to 15 (kMostMonsters). */
int MonstersForFloor(int game_count);

/** The treasure boxes set where the game sets game_count: the boxes modifier's more or fewer, to room (the floor's 24 slots less the boxes
    already set, its key's), and at least the Map's and the Magical Crystal's two where keep_two (a front floor). A mimic takes a slot too,
    so a floor whose slots are all taken places no mimic (CMonstorUnit::ArrangementPos). */
int BoxesForFloor(int game_count, bool keep_two, int room = kMostBoxes);

} // namespace dc::dungeon
