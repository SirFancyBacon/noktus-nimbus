#pragma once

// A map moving over a surface with time: where it lies on the surface's uvs (glTF's KHR_texture_transform) and what it's multiplied by, each
// at rest or moved by keys (glTF's animations of a material, KHR_animation_pointer). Light of its own swirling inside a gem, a sign's glow pulsing.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace noktus {

struct MapMotion {
    /** What a track moves. */
    enum class Moves : std::uint8_t {
        Offset,   /**< Where the map starts on the uvs: two values a key. */
        Rotation, /**< How far it's turned, radians: one. */
        Scale,    /**< How many times it repeats along each: two. */
        Colour,   /**< What it's multiplied by, linear, before its strength: three. */
        Strength, /**< And by this: one. */
    };
    /** How a track goes from one key to the next, as glTF's samplers say. */
    enum class Between : std::uint8_t {
        Linear,
        Step,
        CubicSpline, /**< Each key an in-tangent, its value and an out-tangent, each of its size. */
    };
    struct Track {
        Moves              moves = Moves::Offset;
        Between            between = Between::Linear;
        std::vector<float> times;  /**< Seconds, rising. */
        std::vector<float> values; /**< Each key's, of the size `moves` takes (three times that for CubicSpline). */
        /** Seconds before it starts again: its animation's length, the last key of all its tracks. 0: it stays at its last key. */
        float              length = 0.0f;
    };

    std::array<float, 2> offset{0.0f, 0.0f};
    float                rotation = 0.0f;
    std::array<float, 2> scale{1.0f, 1.0f};
    std::array<float, 3> colour{1.0f, 1.0f, 1.0f};
    float                strength = 1.0f;
    std::vector<Track>   tracks;

    /** Where it lies and what it's multiplied by at one time. */
    struct Now {
        /** The uvs it's read at, from the surface's: u' = uv[0] u + uv[1] v + uv[2], v' = uv[3] u + uv[4] v + uv[5]. */
        std::array<float, 6> uv{1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f};
        std::array<float, 3> colour{1.0f, 1.0f, 1.0f}; /**< Its colour times its strength. */
    };

    static constexpr std::size_t SizeOf(Moves moves) {
        return moves == Moves::Offset || moves == Moves::Scale ? 2 : moves == Moves::Colour ? 3 : 1;
    }

    /** A track's values at `seconds` into `out`, its size: true if it has keys enough to say. */
    static bool Sample(const Track &track, double seconds, float *out) {
        const std::size_t size = SizeOf(track.moves);
        const std::size_t keys = track.times.size();
        const std::size_t per_key = track.between == Between::CubicSpline ? size * 3 : size;
        if (keys == 0 || track.values.size() < keys * per_key) {
            return false;
        }
        double t = seconds;
        if (track.length > 0.0f && std::isfinite(t)) {
            t = std::fmod(t, static_cast<double>(track.length));
            if (t < 0.0) {
                t += track.length;
            }
        }
        const auto value = [&](std::size_t key, std::size_t c) {
            return track.values[key * per_key + (track.between == Between::CubicSpline ? size : 0) + c];
        };
        const float time = static_cast<float>(t);
        if (keys == 1 || !(time > track.times.front())) {
            for (std::size_t c = 0; c < size; c++) {
                out[c] = value(0, c);
            }
            return true;
        }
        if (time >= track.times.back()) {
            for (std::size_t c = 0; c < size; c++) {
                out[c] = value(keys - 1, c);
            }
            return true;
        }
        const std::size_t next = static_cast<std::size_t>(std::upper_bound(track.times.begin(), track.times.end(), time) - track.times.begin());
        const std::size_t key = next - 1;
        const float       span = track.times[next] - track.times[key];
        const float       s = span > 0.0f ? (time - track.times[key]) / span : 0.0f;
        for (std::size_t c = 0; c < size; c++) {
            const float a = value(key, c);
            const float b = value(next, c);
            switch (track.between) {
            case Between::Step:
                out[c] = a;
                break;
            case Between::Linear:
                out[c] = a + (b - a) * s;
                break;
            case Between::CubicSpline: {
                // glTF's Hermite spline: the out-tangent of the key before and the in-tangent of the next, over the time between them.
                const float leaving = track.values[key * per_key + size * 2 + c] * span;
                const float arriving = track.values[next * per_key + c] * span;
                const float s2 = s * s;
                const float s3 = s2 * s;
                out[c] = (2.0f * s3 - 3.0f * s2 + 1.0f) * a + (s3 - 2.0f * s2 + s) * leaving + (-2.0f * s3 + 3.0f * s2) * b + (s3 - s2) * arriving;
                break;
            }
            }
        }
        return true;
    }

    /** Where it lies and what it's multiplied by, `seconds` in: each track over its value at rest, the later of two moving one thing. */
    Now At(double seconds) const {
        std::array<float, 2> at_offset = offset;
        float                at_rotation = rotation;
        std::array<float, 2> at_scale = scale;
        std::array<float, 3> at_colour = colour;
        float                at_strength = strength;
        for (const Track &track : tracks) {
            float value[3] = {};
            if (!Sample(track, seconds, value)) {
                continue;
            }
            switch (track.moves) {
            case Moves::Offset:
                at_offset = {value[0], value[1]};
                break;
            case Moves::Rotation:
                at_rotation = value[0];
                break;
            case Moves::Scale:
                at_scale = {value[0], value[1]};
                break;
            case Moves::Colour:
                at_colour = {value[0], value[1], value[2]};
                break;
            case Moves::Strength:
                at_strength = value[0];
                break;
            }
        }
        // KHR_texture_transform's translation * rotation * scale, its rotation mat3(cos, sin, 0, -sin, cos, 0, 0, 0, 1) as its README writes it.
        const float c = std::cos(at_rotation);
        const float s = std::sin(at_rotation);
        Now         now;
        now.uv = {c * at_scale[0], -s * at_scale[1], at_offset[0], s * at_scale[0], c * at_scale[1], at_offset[1]};
        for (std::size_t i = 0; i < 3; i++) {
            now.colour[i] = std::max(at_colour[i] * at_strength, 0.0f);
        }
        return now;
    }

    /** True if it changes with time. */
    bool Moving() const { return !tracks.empty(); }
};

} // namespace noktus
