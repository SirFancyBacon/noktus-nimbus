#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

/**
 * A path's map (noktus::MeshDraw::path_map, docs/GRASS.md "Paths"), worked out from its picture as it loads: how high its ground stands and
 * how far inside its edge each texel is, so Noktus draws the dirt with depth and a soft edge.
 */
namespace dc::render {

/** A path map's levels, the first at its picture's size, each half the one before, down to a texel: RGBA, one byte each. */
struct PathMap {
    std::uint32_t                          width = 0;
    std::uint32_t                          height = 0;
    std::vector<std::vector<std::uint8_t>> levels;
};

/** How far into the picture, as a share of its longer side, its edge's distance reaches 1 (green 255); out from it as far, 0. */
inline constexpr float kPathEdgeReach = 0.1f;
/** How far in from its edge, as a share of the picture's longer side, its bank rises from its foot to its top. */
inline constexpr float kPathFall = 0.04f;
/** How high its bank's foot stands, at its edge, of its top (1); 0 the deepest the map can say (MeshDraw::path_map's red). */
inline constexpr float kPathFloor = 0.45f;

/**
 * The map of a picture (RGBA, one byte each, width by height): where its alpha is at least half, the dirt, as a layer of earth. Red: its bank's
 * foot (kPathFloor) at its edge and outside it, rising over kPathFall to its top (1) inside, its stones and ruts (the picture's brightness, less a
 * wide blur of it) raising and lowering the top.
 * Green: 0.5 on the edge, 1 kPathEdgeReach inside, 0 as far out. Empty for an empty picture.
 */
PathMap MakePathMap(std::span<const std::uint8_t> rgba, std::uint32_t width, std::uint32_t height);

/**
 * The pictures that are paths' ground (world::grass's document), by their first level's path without its extension
 * ("textures/gedit/e01/e01b01_img-a8548cbda15461d4_23"), as packs name pictures. Replaces those given before.
 */
void SetPathPictures(std::vector<std::string> pictures);

/** Whether a picture, named so, is a path's ground. */
bool IsPathPicture(std::string_view picture);

/**
 * Around the draw of a band where one ground's picture reaches over its neighbour's (Wise Owl Forest's grass and its paths' dirt, the game's
 * visualvu1 transitions): its line wanders with a noise in the world rather than fading (Noktus's MeshDraw::edge_noise), side 1 or -1, the two
 * bands across one edge taking opposite sides. Restored after.
 */
class GroundEdgeScope {
public:
    explicit GroundEdgeScope(float side);
    ~GroundEdgeScope();
    GroundEdgeScope(const GroundEdgeScope &) = delete;
    GroundEdgeScope &operator=(const GroundEdgeScope &) = delete;

private:
    float previous;
};

/** The side of the ground's band being drawn (GroundEdgeScope); 0 outside one. */
float GroundEdgeSide();

} // namespace dc::render
