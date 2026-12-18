#include <cmath>
#include <cstdio>
#include <numbers>

#include "noktus/map_motion.hpp"

// A map's place on the uvs and its colour over time (MapMotion): glTF's texture transform and its keys.
namespace {

using noktus::MapMotion;

int g_failures = 0;

void Check(const char *what, bool passed) {
    if (!passed) {
        std::printf("FAILED: %s\n", what);
        g_failures++;
    }
}

bool Near(float a, float b) { return std::fabs(a - b) < 1e-4f; }

// Where the uvs (u, v) are read from.
std::array<float, 2> Read(const MapMotion::Now &now, float u, float v) {
    return {now.uv[0] * u + now.uv[1] * v + now.uv[2], now.uv[3] * u + now.uv[4] * v + now.uv[5]};
}

void AtRest() {
    const MapMotion still;
    const MapMotion::Now now = still.At(12.5);
    const auto           read = Read(now, 0.25f, 0.75f);
    Check("still: read where it lies", Near(read[0], 0.25f) && Near(read[1], 0.75f));
    Check("still: white", Near(now.colour[0], 1.0f) && Near(now.colour[2], 1.0f));
    Check("still: not moving", !still.Moving());
}

// KHR_texture_transform's order (scaled, turned, moved), against the matrices its README's GLSL builds: rotation = mat3(cos, sin, 0, -sin,
// cos, 0, 0, 0, 1), by columns, so a quarter turn takes (1, 0) to (0, 1) and (0, 1) to (-1, 0).
void Transform() {
    MapMotion motion;
    motion.offset = {0.5f, 0.25f};
    motion.rotation = std::numbers::pi_v<float> / 2.0f;
    motion.scale = {2.0f, 3.0f};
    const auto read = Read(motion.At(0.0), 1.0f, 0.0f);
    // (1, 0) scaled to (2, 0), turned to (0, 2), moved.
    Check("transform: u axis", Near(read[0], 0.5f) && Near(read[1], 0.25f + 2.0f));
    const auto up = Read(motion.At(0.0), 0.0f, 1.0f);
    // (0, 1) scaled to (0, 3), turned to (-3, 0), moved.
    Check("transform: v axis", Near(up[0], 0.5f - 3.0f) && Near(up[1], 0.25f));
}

void Linear() {
    MapMotion motion;
    motion.tracks.push_back({.moves = MapMotion::Moves::Offset, .times = {0.0f, 2.0f}, .values = {0.0f, 0.0f, 1.0f, 0.5f}, .length = 2.0f});
    Check("linear: moving", motion.Moving());
    const auto half = Read(motion.At(1.0), 0.0f, 0.0f);
    Check("linear: halfway", Near(half[0], 0.5f) && Near(half[1], 0.25f));
    // Starts again after its length.
    const auto again = Read(motion.At(2.5), 0.0f, 0.0f);
    Check("linear: loops", Near(again[0], 0.25f) && Near(again[1], 0.125f));
    // Before the ticks began, as a time below 0 can be between ticks: from its end.
    const auto before = Read(motion.At(-0.5), 0.0f, 0.0f);
    Check("linear: before 0", Near(before[0], 0.75f));
}

void HoldsAtEnds() {
    MapMotion motion;
    motion.tracks.push_back({.moves = MapMotion::Moves::Rotation, .times = {1.0f, 2.0f}, .values = {0.0f, 1.0f}});
    Check("hold: before its first key", Near(motion.At(0.5).uv[0], 1.0f));
    Check("hold: after its last, no length", Near(motion.At(9.0).uv[0], std::cos(1.0f)));
}

void Step() {
    MapMotion motion;
    motion.tracks.push_back(
        {.moves = MapMotion::Moves::Strength, .between = MapMotion::Between::Step, .times = {0.0f, 1.0f}, .values = {2.0f, 4.0f}, .length = 2.0f});
    Check("step: keeps the key before", Near(motion.At(0.9).colour[0], 2.0f));
    Check("step: takes the next at it", Near(motion.At(1.1).colour[0], 4.0f));
}

void Cubic() {
    MapMotion motion;
    // In-tangent, value, out-tangent: flat tangents ease in and out, halfway at half the time.
    motion.tracks.push_back({.moves = MapMotion::Moves::Strength,
                             .between = MapMotion::Between::CubicSpline,
                             .times = {0.0f, 1.0f},
                             .values = {0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f}});
    Check("cubic: halfway", Near(motion.At(0.5).colour[0], 0.5f));
    Check("cubic: eased", motion.At(0.1).colour[0] < 0.1f);
    // A slope of 1 a second leaving and arriving draws a line.
    motion.tracks.back().values = {1.0f, 0.0f, 1.0f, 1.0f, 1.0f, 1.0f};
    Check("cubic: a line", Near(motion.At(0.25).colour[0], 0.25f));
}

void Colour() {
    MapMotion motion;
    motion.colour = {1.0f, 0.5f, 0.25f};
    motion.strength = 2.0f;
    motion.tracks.push_back({.moves = MapMotion::Moves::Colour, .times = {0.0f, 1.0f}, .values = {0, 0, 0, 1, 1, 1}, .length = 1.0f});
    const MapMotion::Now now = motion.At(0.5);
    Check("colour: keys times its strength", Near(now.colour[0], 1.0f) && Near(now.colour[1], 1.0f));
}

void Short() {
    MapMotion motion;
    // Fewer values than its keys need: left at rest.
    motion.tracks.push_back({.moves = MapMotion::Moves::Offset, .times = {0.0f, 1.0f}, .values = {1.0f, 1.0f}});
    Check("short: at rest", Near(Read(motion.At(0.5), 0.0f, 0.0f)[0], 0.0f));
}

} // namespace

int main() {
    AtRest();
    Transform();
    Linear();
    HoldsAtEnds();
    Step();
    Cubic();
    Colour();
    Short();
    if (g_failures == 0) {
        std::printf("map motion: all passed\n");
    }
    return g_failures == 0 ? 0 : 1;
}
