#include "render/path_map.hpp"

#include <algorithm>
#include <cmath>
#include <mutex>
#include <set>

namespace dc::render {

namespace {

constexpr float kDiagonal = 1.41421356f;

// Each texel's distance, in texels, to the nearest texel on the other side of the edge (two chamfer passes): for those where mask holds.
std::vector<float> DistanceAcross(const std::vector<bool> &mask, std::uint32_t width, std::uint32_t height) {
    const float        far = static_cast<float>(width + height);
    std::vector<float> distance(mask.size());
    for (std::size_t i = 0; i < mask.size(); i++) {
        distance[i] = mask[i] ? far : 0.0f;
    }
    const auto at = [&](std::int64_t x, std::int64_t y) -> float & { return distance[static_cast<std::size_t>(y) * width + static_cast<std::size_t>(x)]; };
    const std::int64_t w = width;
    const std::int64_t h = height;
    for (std::int64_t y = 0; y < h; y++) {
        for (std::int64_t x = 0; x < w; x++) {
            float &here = at(x, y);
            if (x > 0) {
                here = std::min(here, at(x - 1, y) + 1.0f);
            }
            if (y > 0) {
                here = std::min(here, at(x, y - 1) + 1.0f);
                if (x > 0) {
                    here = std::min(here, at(x - 1, y - 1) + kDiagonal);
                }
                if (x + 1 < w) {
                    here = std::min(here, at(x + 1, y - 1) + kDiagonal);
                }
            }
        }
    }
    for (std::int64_t y = h - 1; y >= 0; y--) {
        for (std::int64_t x = w - 1; x >= 0; x--) {
            float &here = at(x, y);
            if (x + 1 < w) {
                here = std::min(here, at(x + 1, y) + 1.0f);
            }
            if (y + 1 < h) {
                here = std::min(here, at(x, y + 1) + 1.0f);
                if (x + 1 < w) {
                    here = std::min(here, at(x + 1, y + 1) + kDiagonal);
                }
                if (x > 0) {
                    here = std::min(here, at(x - 1, y + 1) + kDiagonal);
                }
            }
        }
    }
    return distance;
}

// A Gaussian blur, its edges clamped.
std::vector<float> Blur(const std::vector<float> &values, std::uint32_t width, std::uint32_t height, float sigma) {
    const int          radius = std::max(1, static_cast<int>(std::ceil(sigma * 3.0f)));
    std::vector<float> weights(static_cast<std::size_t>(radius) * 2 + 1);
    float              total = 0.0f;
    for (int i = -radius; i <= radius; i++) {
        weights[static_cast<std::size_t>(i + radius)] = std::exp(-0.5f * static_cast<float>(i * i) / (sigma * sigma));
        total += weights[static_cast<std::size_t>(i + radius)];
    }
    for (float &weight : weights) {
        weight /= total;
    }
    const int          w = static_cast<int>(width);
    const int          h = static_cast<int>(height);
    std::vector<float> across(values.size());
    std::vector<float> out(values.size());
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            float sum = 0.0f;
            for (int i = -radius; i <= radius; i++) {
                sum += weights[static_cast<std::size_t>(i + radius)] * values[static_cast<std::size_t>(y * w + std::clamp(x + i, 0, w - 1))];
            }
            across[static_cast<std::size_t>(y * w + x)] = sum;
        }
    }
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            float sum = 0.0f;
            for (int i = -radius; i <= radius; i++) {
                sum += weights[static_cast<std::size_t>(i + radius)] * across[static_cast<std::size_t>(std::clamp(y + i, 0, h - 1) * w + x)];
            }
            out[static_cast<std::size_t>(y * w + x)] = sum;
        }
    }
    return out;
}

float Smoothstep(float edge0, float edge1, float x) {
    const float t = std::clamp((x - edge0) / (edge1 - edge0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

std::uint8_t Byte(float value) { return static_cast<std::uint8_t>(std::lround(std::clamp(value, 0.0f, 1.0f) * 255.0f)); }

std::mutex            g_lock;
std::set<std::string> g_pictures; // under g_lock: textures load on more than one thread

} // namespace

PathMap MakePathMap(std::span<const std::uint8_t> rgba, std::uint32_t width, std::uint32_t height) {
    const std::size_t count = static_cast<std::size_t>(width) * height;
    if (count == 0 || rgba.size() < count * 4) {
        return {};
    }
    std::vector<bool> dirt(count);
    for (std::size_t i = 0; i < count; i++) {
        dirt[i] = rgba[i * 4 + 3] >= 128;
    }
    const std::vector<float> inside = DistanceAcross(dirt, width, height);
    std::vector<bool>        grass(count);
    for (std::size_t i = 0; i < count; i++) {
        grass[i] = !dirt[i];
    }
    const std::vector<float> outside = DistanceAcross(grass, width, height);
    const float              side = static_cast<float>(std::max(width, height));
    const float              reach = kPathEdgeReach * side;
    const float              fall = kPathFall * side;

    // The relief: brightness less its wide blur (the painted light and shadow), as surface detail's height; the clear texels take the dirt's mean.
    std::vector<float> brightness(count);
    double             sum = 0.0;
    std::size_t        dirt_texels = 0;
    for (std::size_t i = 0; i < count; i++) {
        brightness[i] = (0.299f * rgba[i * 4] + 0.587f * rgba[i * 4 + 1] + 0.114f * rgba[i * 4 + 2]) / 255.0f;
        if (dirt[i]) {
            sum += brightness[i];
            dirt_texels++;
        }
    }
    const float mean = dirt_texels > 0 ? static_cast<float>(sum / static_cast<double>(dirt_texels)) : 0.5f;
    for (std::size_t i = 0; i < count; i++) {
        brightness[i] = dirt[i] ? brightness[i] : mean;
    }
    const std::vector<float> wide = Blur(brightness, width, height, std::max(2.0f, side / 48.0f));
    std::vector<float>       relief(count);
    double                   squares = 0.0;
    for (std::size_t i = 0; i < count; i++) {
        relief[i] = brightness[i] - wide[i];
        squares += static_cast<double>(relief[i]) * relief[i];
    }
    const float spread = std::max(static_cast<float>(std::sqrt(squares / static_cast<double>(count))), 1e-4f);
    relief = Blur(relief, width, height, 0.6f);

    PathMap map{.width = width, .height = height};
    std::vector<std::uint8_t> first(count * 4);
    for (std::size_t i = 0; i < count; i++) {
        // Signed: past 0 inside, the edge between the last dirt texel and the first clear one.
        const float distance = dirt[i] ? inside[i] - 0.5f : 0.5f - outside[i];
        const float risen = dirt[i] ? Smoothstep(0.0f, fall, distance) : 0.0f;
        const float bumps = std::clamp(relief[i] / (3.0f * spread), -1.0f, 1.0f);
        const float ground = kPathFloor + risen * (1.0f - kPathFloor) + bumps * 0.25f * risen;
        first[i * 4] = Byte(ground);
        first[i * 4 + 1] = Byte(0.5f + distance / (2.0f * reach));
        first[i * 4 + 2] = 0;
        first[i * 4 + 3] = 255;
    }
    map.levels.push_back(std::move(first));
    // Each level the mean of the two by two above it.
    std::uint32_t w = width;
    std::uint32_t h = height;
    while (w > 1 || h > 1) {
        const std::uint32_t      next_w = std::max(w / 2, 1u);
        const std::uint32_t      next_h = std::max(h / 2, 1u);
        const auto              &above = map.levels.back();
        std::vector<std::uint8_t> level(static_cast<std::size_t>(next_w) * next_h * 4);
        for (std::uint32_t y = 0; y < next_h; y++) {
            for (std::uint32_t x = 0; x < next_w; x++) {
                for (std::uint32_t channel = 0; channel < 4; channel++) {
                    unsigned total = 0;
                    for (std::uint32_t dy = 0; dy < 2; dy++) {
                        for (std::uint32_t dx = 0; dx < 2; dx++) {
                            const std::uint32_t sx = std::min(x * 2 + dx, w - 1);
                            const std::uint32_t sy = std::min(y * 2 + dy, h - 1);
                            total += above[(static_cast<std::size_t>(sy) * w + sx) * 4 + channel];
                        }
                    }
                    level[(static_cast<std::size_t>(y) * next_w + x) * 4 + channel] = static_cast<std::uint8_t>((total + 2) / 4);
                }
            }
        }
        map.levels.push_back(std::move(level));
        w = next_w;
        h = next_h;
    }
    return map;
}

void SetPathPictures(std::vector<std::string> pictures) {
    const std::scoped_lock lock(g_lock);
    g_pictures = std::set<std::string>(std::make_move_iterator(pictures.begin()), std::make_move_iterator(pictures.end()));
}

namespace {
float g_ground_edge = 0.0f; // the game's thread, as it draws
} // namespace

GroundEdgeScope::GroundEdgeScope(float side) : previous(g_ground_edge) {
    g_ground_edge = side;
}

GroundEdgeScope::~GroundEdgeScope() {
    g_ground_edge = previous;
}

float GroundEdgeSide() {
    return g_ground_edge;
}

bool IsPathPicture(std::string_view picture) {
    const std::scoped_lock lock(g_lock);
    return g_pictures.contains(std::string(picture));
}

} // namespace dc::render
