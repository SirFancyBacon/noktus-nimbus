#pragma once

/**
 * Ground grass's document (docs/GRASS.md): how tall the grass grows in each town, gameplay/visuals/grass.json. Noktus grows it where the
 * ground's colour is grass's; this says how tall, or none. And the pictures that are paths' ground over it (render::SetPathPictures).
 */
namespace dc::world::grass {

/** The height a town left out of the document grows, in metres. */
inline constexpr float kDefaultHeight = 0.25f;
/** The most a document may ask for. */
inline constexpr float kMostHeight = 1.5f;

/** Reads the document; without one, every town grows grass kDefaultHeight tall. */
void Load();

/** A town's grass height in metres, by the Georama's number; 0 for none. */
float TownHeight(int town);

/** The grass height where the game is now, in metres: a town's, or 0 (Georama's view, dungeons and interiors grow none yet). */
float HeightHere();

} // namespace dc::world::grass
