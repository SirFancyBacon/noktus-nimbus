#pragma once

/**
 * What presses the ground grass aside (roadmap GENERATED_VEGETATION, slice 2; noktus::Push): each tick, every body standing in the scene and
 * every swing that's live, as capsules in the world. Read from the game, never changing it: the grass is only for show.
 */
namespace dc::world::bending {

/** Gives Noktus the tick's pushes: once a tick, before it ends. */
void Publish();

} // namespace dc::world::bending
