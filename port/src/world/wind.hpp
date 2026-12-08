#pragma once

#include <array>

/**
 * The wind that moves what's only for show (docs/WIND.md): Enhanced cloth now, plants and grass later. It is the game's own wind where the game
 * blows one (each town map's, an event's, as the town loop gives it each tick), tuned for the place by gameplay/visuals/wind.json, and in the
 * dungeons, where the game blows none, the document's; then lessened where the map covers the place (the renderer's shelter map). The game's own
 * wind is only read, never stepped, so its random numbers and Original cloth stay retail's.
 */
namespace dc::world::wind {

/** A place's wind, as the document tunes it. */
struct Tuning {
    float                strength = 1.0f;                   /**< A town's: times the game's wind. */
    float                speed = 0.0f;                      /**< A dungeon's: the wind's speed, as a town map's (the game's default 0.4); 0 none. */
    std::array<float, 3> direction = {0.3f, 0.0f, 0.1f};    /**< A dungeon's: the way it blows, as a town map's (the game's default). */
    float                gusts = 1.0f;                      /**< How deep its gusts go: 1 the game's, from still to full; 0 steady at full. */
};

/** The least share of the wind that reaches a place under cover: the air still moves under a roof. */
inline constexpr float kLeastShare = 0.1f;

/** Reads the document; without one, every town as the game blows it and no wind in the dungeons. */
void Load();

/** A town's tuning, by the Georama's number; the game's for one the document leaves out. */
const Tuning &Town(int town);

/** A dungeon's tuning, by selectMapNo's number; none (speed 0) for one the document leaves out. */
const Tuning &Dungeon(int dungeon);

/**
 * The push of a wind blowing along direction (any length) at speed, its gust at gust (0 to 1), tuned by gusts and strength, at a place this open
 * (shelter, 1 the open sky, 0 under cover): with every tuning 1 and the open sky, the game's own (CWind::GetWindNoise).
 */
std::array<float, 3> Push(const std::array<float, 3> &direction, float speed, float gust, float gusts, float strength, float shelter);

/**
 * Enhanced cloth's wind this tick, for a cloth given game_wind (CCloth::wind) whose anchor hangs at anchor, in the world: out's first three the
 * push, before the cloth's own wind_effect, the fourth 0. The town loop's wind tuned for the town and the shelter; another the game gives (the
 * title's, the opening's) as the game blows it; none in a dungeon whose document gives none, or anywhere the game gives none.
 */
void ClothPush(const void *game_wind, const float *anchor, float *out);

/** The scene's wind for Noktus: its mean, along the way it blows, and how gusty it is (the tuning's gusts, 0 to 1). */
struct SceneBlow {
    std::array<float, 3> mean{};
    float                gustiness = 1.0f;
};

/**
 * The scene's wind this tick, for what Noktus moves (ground grass): a town's own mean, tuned, along the map's or the event's direction (not turned
 * by the stick); a dungeon's from the document; still elsewhere. Its gusts and shelter are left to Noktus, which works them out where each thing
 * stands.
 */
SceneBlow SceneWind();

/**
 * Whether the game is paused, its world standing still: a town's pause and its menus, a dungeon's pause and its battle menu. Noktus holds its
 * wind's gusts then (Publish), so the grass and plants hold where they are and go on from there.
 */
bool Held();

/** Gives Noktus the scene's wind for the tick being described: once a tick, before it ends. */
void Publish();

} // namespace dc::world::wind
