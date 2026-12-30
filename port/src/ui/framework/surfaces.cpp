#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <map>
#include <numbers>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include "data/data_read.hpp"
#include "dataread.hpp"
#include "localize/localize.hpp"
#include "menu_tree.hpp"
#include "platform/png_image.hpp"
#include "render/texture_registry.hpp"
#include "render/types.hpp"
#include "ui/framework/internal.hpp"
#include "ui/node/render_canvas.hpp"
#include "ui/node/retail.hpp"
#include "ui/node/root.hpp"

namespace dc::ui {

using namespace dc::game;
using namespace dc::localize;
using namespace dc::platform;
using namespace dc::render;

namespace {

/**
 * Material and noise synthesis parameters for a procedural window surface preset.
 */
struct SurfaceSpec {
    std::string_view plate_path;      /**< Optional PNG override path relative to lang/. */
    std::string_view tex_name;        /**< Internal texture identifier. */
    int              seed_offset;     /**< Base seed offset for procedural noise generation. */
    float            base_r;          /**< Base red channel value. */
    float            base_g;          /**< Base green channel value. */
    float            base_b;          /**< Base blue channel value. */
    float            scale_r;         /**< Red channel modulation scale. */
    float            scale_g;         /**< Green channel modulation scale. */
    float            scale_b;         /**< Blue channel modulation scale. */
    float            bevel_r;         /**< Red channel bevel highlight scale. */
    float            bevel_g;         /**< Green channel bevel highlight scale. */
    float            bevel_b;         /**< Blue channel bevel highlight scale. */
    float            rim_r;           /**< Outer rim red channel value. */
    float            rim_g;           /**< Outer rim green channel value. */
    float            rim_b;           /**< Outer rim blue channel value. */
    float            macro_weight;    /**< Low-frequency FBM noise weight. */
    float            med_weight;      /**< Medium-frequency FBM noise weight. */
    float            detail_weight;   /**< High-frequency FBM noise weight. */
    float            ridge_weight;    /**< Soft-ridged noise weight. */
    float            tooth_weight;    /**< Fine surface grain heightmap weight. */
    float            bump_strength;   /**< Directional bump shading multiplier. */
    float            dither_strength; /**< Ordered Bayer dither amplitude. */
    float            bevel_strength;  /**< Edge bevel lighting multiplier. */
};

/**
 * Cached 512x512 tileable base texture for a procedural window surface.
 */
struct BaseSurfaceData {
    std::vector<uint8_t> rgba;            /**< Tileable RGBA8 color buffer. */
    int                  size_mask = 511; /**< Coordinate wrap mask for power-of-two dimensions. */
};

/**
 * Cached VRAM texture handle and wrapper for a rendered window plate.
 */
struct CachedWindowTex {
    CTexture tex{};   /**< Engine texture descriptor. */
    unsigned tbp = 0; /**< Host texture key. */
};

/**
 * Surface specification for the blue-slate stone window preset.
 */
constexpr SurfaceSpec kBlueStoneSpec{
    .plate_path = "textures/plates/ui_stone.png",
    .tex_name = "ui_stone_win",
    .seed_offset = 0,
    .base_r = 78.0f,
    .base_g = 92.0f,
    .base_b = 116.0f,
    .scale_r = 0.88f,
    .scale_g = 1.00f,
    .scale_b = 1.14f,
    .bevel_r = 1.00f,
    .bevel_g = 1.05f,
    .bevel_b = 1.12f,
    .rim_r = 22.0f,
    .rim_g = 28.0f,
    .rim_b = 40.0f,
    .macro_weight = 34.0f,
    .med_weight = 22.0f,
    .detail_weight = 12.0f,
    .ridge_weight = 14.0f,
    .tooth_weight = 0.085f,
    .bump_strength = 32.0f,
    .dither_strength = 2.2f,
    .bevel_strength = 40.0f,
};

/**
 * Surface specification for the parchment paper window preset.
 */
constexpr SurfaceSpec kPaperSpec{
    .plate_path = "textures/plates/ui_paper.png",
    .tex_name = "ui_paper_win",
    .seed_offset = 1000,
    .base_r = 160.0f,
    .base_g = 128.0f,
    .base_b = 90.0f,
    .scale_r = 0.95f,
    .scale_g = 0.88f,
    .scale_b = 0.72f,
    .bevel_r = 1.05f,
    .bevel_g = 0.95f,
    .bevel_b = 0.80f,
    .rim_r = 58.0f,
    .rim_g = 44.0f,
    .rim_b = 28.0f,
    .macro_weight = 30.0f,
    .med_weight = 20.0f,
    .detail_weight = 22.0f,
    .ridge_weight = 12.0f,
    .tooth_weight = 0.075f,
    .bump_strength = 40.0f,
    .dither_strength = 4.0f,
    .bevel_strength = 64.0f,
};

/**
 * Returns the surface parameters for a window preset.
 */
const SurfaceSpec &GetSurfaceSpec(WindowPreset preset) {
    return (preset == WindowPreset::Paper) ? kPaperSpec : kBlueStoneSpec;
}

/**
 * Computes a deterministic 2D hash in [0, 1] for integer lattice coordinates.
 */
float Hash2D(int ix, int iy, int seed) {
    uint32_t hash = static_cast<uint32_t>(ix) * 374761393u +
                    static_cast<uint32_t>(iy) * 668265263u +
                    static_cast<uint32_t>(seed) * 1442695041u;
    hash = (hash ^ (hash >> 13)) * 1274126177u;
    hash = hash ^ (hash >> 16);
    return static_cast<float>(hash) / 4294967295.0f;
}

/**
 * Evaluates smooth periodic 2D value noise over a power-of-two domain.
 */
float SmoothNoisePow2(float x, float y, int px_mask, int py_mask, int seed) {
    const int   x0 = static_cast<int>(std::floor(x));
    const int   y0 = static_cast<int>(std::floor(y));
    const float fx = x - static_cast<float>(x0);
    const float fy = y - static_cast<float>(y0);
    const float ux = fx * fx * (3.0f - 2.0f * fx);
    const float uy = fy * fy * (3.0f - 2.0f * fy);

    const int ix0 = x0 & px_mask;
    const int ix1 = (x0 + 1) & px_mask;
    const int iy0 = y0 & py_mask;
    const int iy1 = (y0 + 1) & py_mask;

    const float v00 = Hash2D(ix0, iy0, seed);
    const float v10 = Hash2D(ix1, iy0, seed);
    const float v01 = Hash2D(ix0, iy1, seed);
    const float v11 = Hash2D(ix1, iy1, seed);

    const float top = v00 + (v10 - v00) * ux;
    const float bot = v01 + (v11 - v01) * ux;
    return top + (bot - top) * uy;
}

/**
 * Evaluates tileable fractional Brownian motion over a 512x512 domain.
 */
float FbmPeriodic512(float x, float y, int cell_size, int octaves, int seed) {
    float val = 0.0f;
    float amp = 0.5f;
    float inv_cell = 1.0f / static_cast<float>(cell_size);
    int   period = std::max(1, 512 / cell_size);

    for (int i = 0; i < octaves; ++i) {
        const int mask = period - 1;
        val += amp * SmoothNoisePow2(x * inv_cell, y * inv_cell, mask, mask, seed + i * 17);
        inv_cell *= 2.0f;
        period <<= 1;
        amp *= 0.5f;
    }
    return val;
}

/**
 * Evaluates tileable soft-ridged multifractal noise over a 512x512 domain.
 */
float SoftRidgedPeriodic512(float x, float y, int cell_size, int octaves, int seed) {
    float val = 0.0f;
    float amp = 0.5f;
    float inv_cell = 1.0f / static_cast<float>(cell_size);
    int   period = std::max(1, 512 / cell_size);

    for (int i = 0; i < octaves; ++i) {
        const int   mask = period - 1;
        const float n = SmoothNoisePow2(x * inv_cell, y * inv_cell, mask, mask, seed + i * 29);
        const float ridge = 1.0f - std::sqrt((n * 2.0f - 1.0f) * (n * 2.0f - 1.0f) + 0.08f);
        val += ridge * amp;
        inv_cell *= 2.0f;
        period <<= 1;
        amp *= 0.5f;
    }
    return val;
}

/**
 * Applies a separable 5-tap periodic Gaussian-like blur to a square float buffer.
 */
void BlurPeriodic512(std::vector<float> &field, int size, int passes) {
    const int          mask = size - 1;
    std::vector<float> tmp(field.size(), 0.0f);

    for (int pass = 0; pass < passes; ++pass) {
        for (int y = 0; y < size; ++y) {
            const size_t row = static_cast<size_t>(y) * size;
            for (int x = 0; x < size; ++x) {
                const float sum = field[row + ((x - 2) & mask)] * 1.0f +
                                  field[row + ((x - 1) & mask)] * 4.0f +
                                  field[row + (x & mask)] * 6.0f +
                                  field[row + ((x + 1) & mask)] * 4.0f +
                                  field[row + ((x + 2) & mask)] * 1.0f;
                tmp[row + x] = sum * (1.0f / 16.0f);
            }
        }
        for (int y = 0; y < size; ++y) {
            const size_t r_m2 = static_cast<size_t>((y - 2) & mask) * size;
            const size_t r_m1 = static_cast<size_t>((y - 1) & mask) * size;
            const size_t r_0 = static_cast<size_t>(y) * size;
            const size_t r_p1 = static_cast<size_t>((y + 1) & mask) * size;
            const size_t r_p2 = static_cast<size_t>((y + 2) & mask) * size;
            for (int x = 0; x < size; ++x) {
                const float sum = tmp[r_m2 + x] * 1.0f +
                                  tmp[r_m1 + x] * 4.0f +
                                  tmp[r_0 + x] * 6.0f +
                                  tmp[r_p1 + x] * 4.0f +
                                  tmp[r_p2 + x] * 1.0f;
                field[r_0 + x] = sum * (1.0f / 16.0f);
            }
        }
    }
}

/**
 * Computes the signed distance from a point to a rounded box centered at (cx, cy).
 */
float RoundedBoxSdf(float px, float py, float cx, float cy, float half_w, float half_h, float radius) {
    const float dx = std::fabs(px - cx) - (half_w - radius);
    const float dy = std::fabs(py - cy) - (half_h - radius);
    const float out_d = std::hypot(std::max(dx, 0.0f), std::max(dy, 0.0f));
    const float in_d = std::min(std::max(dx, dy), 0.0f);
    return out_d + in_d - radius;
}

/**
 * Builds or returns the cached 512x512 tileable base surface for a window preset.
 */
const BaseSurfaceData &GetBaseSurface(WindowPreset preset) {
    static std::array<BaseSurfaceData, 2> surfaces;
    const int                             idx = (preset == WindowPreset::Paper) ? 1 : 0;
    BaseSurfaceData                      &out = surfaces[idx];

    if (!out.rgba.empty()) {
        return out;
    }

    const SurfaceSpec    &spec = GetSurfaceSpec(preset);
    std::filesystem::path custom_png = LocalizeFindFile(spec.plate_path);
    int                   png_w = 0;
    int                   png_h = 0;
    std::vector<uint8_t>  loaded;
    if (!custom_png.empty() && PngLoadRgba(custom_png, png_w, png_h, loaded) &&
        png_w == png_h && (png_w == 256 || png_w == 512)) {
        out.size_mask = png_w - 1;
        out.rgba = std::move(loaded);
        return out;
    }

    constexpr int size = 512;
    constexpr int mask = size - 1;
    out.size_mask = mask;

    const int          seed = spec.seed_offset;
    std::vector<float> height_map(static_cast<size_t>(size) * size, 0.0f);
    std::vector<float> tone_map(static_cast<size_t>(size) * size, 0.0f);

    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            const auto fx = static_cast<float>(x);
            const auto fy = static_cast<float>(y);

            const float wx = (FbmPeriodic512(fx, fy, 64, 3, seed + 501) - 0.5f) * 14.0f;
            const float wy = (FbmPeriodic512(fx, fy, 64, 3, seed + 601) - 0.5f) * 14.0f;

            const float macro = FbmPeriodic512(fx + wx, fy + wy, 128, 4, seed + 101);
            const float med = FbmPeriodic512(fx - wy * 0.5f, fy + wx * 0.5f, 64, 4, seed + 303);
            const float detail = FbmPeriodic512(fx, fy, 32, 3, seed + 202);
            const float soft_r = SoftRidgedPeriodic512(fx + wx * 0.4f, fy - wy * 0.4f, 64, 2, seed + 404);

            const size_t i = static_cast<size_t>(y) * size + x;
            height_map[i] = macro * 0.35f + med * 0.38f + detail * 0.15f + soft_r * 0.12f;
            tone_map[i] = (macro - 0.48f) * spec.macro_weight +
                          (med - 0.48f) * spec.med_weight +
                          (detail - 0.47f) * spec.detail_weight +
                          (soft_r - 0.32f) * spec.ridge_weight;
        }
    }

    BlurPeriodic512(height_map, size, 2);
    BlurPeriodic512(tone_map, size, 1);

    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            const auto  fx = static_cast<float>(x);
            const auto  fy = static_cast<float>(y);
            const float tooth = SmoothNoisePow2(fx * 0.5f, fy * 0.5f, 255, 255, seed + 808) * 0.65f +
                                Hash2D(x, y, seed + 909) * 0.35f;
            height_map[static_cast<size_t>(y) * size + x] += tooth * spec.tooth_weight;
        }
    }

    static constexpr std::array<std::array<float, 4>, 4> kBayer4x4{
        {
         {-0.46875f, 0.03125f, -0.34375f, 0.15625f},
         {0.28125f, -0.21875f, 0.40625f, -0.09375f},
         {-0.28125f, 0.21875f, -0.40625f, 0.09375f},
         {0.46875f, -0.03125f, 0.34375f, -0.15625f},
         }
    };

    out.rgba.assign(static_cast<size_t>(size) * size * 4, 255);

    for (int y = 0; y < size; ++y) {
        const int ym1 = (y - 1) & mask;
        const int yp1 = (y + 1) & mask;
        for (int x = 0; x < size; ++x) {
            const int xm1 = (x - 1) & mask;
            const int xp1 = (x + 1) & mask;

            const size_t i = static_cast<size_t>(y) * size + x;
            const float  h_tl = height_map[static_cast<size_t>(ym1) * size + xm1];
            const float  h_br = height_map[static_cast<size_t>(yp1) * size + xp1];
            const float  h_t = height_map[static_cast<size_t>(ym1) * size + x];
            const float  h_b = height_map[static_cast<size_t>(yp1) * size + x];

            const float bump = ((h_tl - h_br) * 0.7f + (h_t - h_b) * 0.3f) * spec.bump_strength;
            const float dither = kBayer4x4[y & 3][x & 3] * spec.dither_strength;
            const float delta = tone_map[i] + bump + dither;

            const float r = spec.base_r + delta * spec.scale_r;
            const float g = spec.base_g + delta * spec.scale_g;
            const float b = spec.base_b + delta * spec.scale_b;

            const size_t out_idx = i * 4;
            out.rgba[out_idx + 0] = static_cast<uint8_t>(std::lround(std::clamp(r, 0.0f, 255.0f) / 3.0f) * 3);
            out.rgba[out_idx + 1] = static_cast<uint8_t>(std::lround(std::clamp(g, 0.0f, 255.0f) / 3.0f) * 3);
            out.rgba[out_idx + 2] = static_cast<uint8_t>(std::lround(std::clamp(b, 0.0f, 255.0f) / 3.0f) * 3);
            out.rgba[out_idx + 3] = 255;
        }
    }

    return out;
}

// A hash of a lattice point, 0 to 1: the same for the same point and seed on every machine.
float LatticeHash(int x, int y, int seed) {
    uint32_t h = static_cast<uint32_t>(x) * 374761393u + static_cast<uint32_t>(y) * 668265263u + static_cast<uint32_t>(seed) * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return static_cast<float>((h ^ (h >> 16)) & 0xFFFFFFu) / static_cast<float>(0xFFFFFF);
}

// Value noise at x, y (lattice units), smoothed between its points; and its octaves summed (fBm), 0 to 1.
float ValueNoise(float x, float y, int seed) {
    const float fx = std::floor(x);
    const float fy = std::floor(y);
    const int   ix = static_cast<int>(fx);
    const int   iy = static_cast<int>(fy);
    float       tx = x - fx;
    float       ty = y - fy;
    tx = tx * tx * (3.0f - 2.0f * tx);
    ty = ty * ty * (3.0f - 2.0f * ty);
    const float top = LatticeHash(ix, iy, seed) * (1.0f - tx) + LatticeHash(ix + 1, iy, seed) * tx;
    const float bottom = LatticeHash(ix, iy + 1, seed) * (1.0f - tx) + LatticeHash(ix + 1, iy + 1, seed) * tx;
    return top * (1.0f - ty) + bottom * ty;
}

float Fbm(float x, float y, int octaves, int seed) {
    float total = 0.0f;
    float amplitude = 1.0f;
    float norm = 0.0f;
    for (int octave = 0; octave < octaves; ++octave) {
        total += amplitude * ValueNoise(x, y, seed + octave);
        norm += amplitude;
        x *= 2.0f;
        y *= 2.0f;
        amplitude *= 0.5f;
    }
    return total / norm;
}

// How dark a chiselled stone's cracks and pits make its texel at x, y (1 untouched, below it darker, above it a lit lip): hairline
// cracks along a noise's mid line, only where a broader noise lets them run, and scattered pits.
float ChiselMarks(int x, int y) {
    const auto crack_at = [](float px, float py) {
        const float n = Fbm(px / 26.0f, py / 26.0f, 4, 7);
        const float gx = Fbm((px + 1.0f) / 26.0f, py / 26.0f, 4, 7) - n;
        const float gy = Fbm(px / 26.0f, (py + 1.0f) / 26.0f, 4, 7) - n;
        const float ridge = std::abs(n - 0.5f) / (std::hypot(gx, gy) + 1e-4f); // Texels from the mid line.
        const float runs = std::clamp((Fbm(px / 70.0f, py / 70.0f, 3, 19) - 0.6f) / 0.08f, 0.0f, 1.0f);
        return std::clamp(1.0f - ridge / 0.8f, 0.0f, 1.0f) * runs;
    };
    const float fx = static_cast<float>(x);
    const float fy = static_cast<float>(y);
    const float crack = crack_at(fx, fy);
    const float lip = crack_at(fx, fy - 1.0f) * (1.0f - crack);
    const bool  pit = LatticeHash(x, y, 5) > 0.992f;
    const bool  pit_lip = !pit && LatticeHash(x, y - 1, 5) > 0.992f;
    return (1.0f - 0.45f * crack + 0.15f * lip) * (pit ? 0.72f : 1.0f) * (pit_lip ? 1.1f : 1.0f);
}

/**
 * Generates or retrieves a cached beveled window texture of the requested dimensions; chiselled, its outline chipped, its bevel cut in two
 * flat facets, and cracks and pits in its stone.
 */
CTexture *GetProceduralWindowTex(int width_px, int height_px, WindowPreset preset, int bevel, bool chiselled) {
    using CacheKey = std::tuple<int, int, int, int, bool>;
    static std::map<CacheKey, CachedWindowTex> cache;

    const CacheKey key{width_px, height_px, static_cast<int>(preset), bevel, chiselled};
    auto           it = cache.find(key);
    if (it != cache.end() && it->second.tbp != 0 && PortKeyLive(it->second.tbp)) {
        return &it->second.tex;
    }

    const SurfaceSpec     &spec = GetSurfaceSpec(preset);
    const BaseSurfaceData &surface = GetBaseSurface(preset);
    const int              size_mask = surface.size_mask;
    const int              base_stride = size_mask + 1;

    PortDecodedTexture decoded{};
    decoded.width = static_cast<unsigned>(width_px);
    decoded.height = static_cast<unsigned>(height_px);
    decoded.format = render::TextureFormat::Rgba8;
    decoded.has_alpha = true;

    std::vector<uint8_t> rgba(static_cast<size_t>(width_px) * height_px * 4, 0);

    const float     cx = width_px * 0.5f;
    const float     cy = height_px * 0.5f;
    // Chiselled, a chip may stand out past the outline: room for it inside the picture.
    const float     margin = chiselled ? 3.0f : 1.5f;
    const float     half_w = width_px * 0.5f - margin;
    const float     half_h = height_px * 0.5f - margin;
    const int       plain_from = std::max(16, bevel + 5); // Past the bevel and its groove (and a chip): the stone alone.
    constexpr float radius = 11.0f;
    const float     bevel_width = static_cast<float>(bevel);
    const float     groove_at = bevel_width - 2.5f; // The groove inside the bevel, as far in from its inner edge at any width.
    const float     inv_w = 1.0f / static_cast<float>(std::max(1, width_px));
    const float     inv_h = 1.0f / static_cast<float>(std::max(1, height_px));

    for (int y = 0; y < height_px; ++y) {
        const int   by = y & size_mask;
        const bool  near_y_edge = (y < plain_from || y >= height_px - plain_from);
        const float v_norm = static_cast<float>(y) * inv_h;

        for (int x = 0; x < width_px; ++x) {
            const int    bx = x & size_mask;
            const size_t src_idx = (static_cast<size_t>(by) * base_stride + bx) * 4;
            const size_t dst_idx = (static_cast<size_t>(y) * width_px + x) * 4;

            const float u_norm = static_cast<float>(x) * inv_w;
            const float ambient = (0.45f - (u_norm * 0.45f + v_norm * 0.55f)) * 14.0f;

            const float marks = chiselled ? ChiselMarks(x, y) : 1.0f;
            if (!near_y_edge && x >= plain_from && x < width_px - plain_from) {
                for (int c = 0; c < 3; ++c) {
                    const float scale = c == 0 ? spec.scale_r : c == 1 ? spec.scale_g : spec.scale_b;
                    rgba[dst_idx + c] = static_cast<uint8_t>(std::clamp(static_cast<int>((surface.rgba[src_idx + c] + ambient * scale) * marks), 0, 255));
                }
                rgba[dst_idx + 3] = 255;
                continue;
            }

            const float px = static_cast<float>(x) + 0.5f;
            const float py = static_cast<float>(y) + 0.5f;
            // Chiselled, its outline chipped by a noise along it.
            const float chip = chiselled ? (Fbm(px / 5.0f, py / 5.0f, 2, 31) - 0.5f) * 2.6f : 0.0f;
            const float dist = RoundedBoxSdf(px, py, cx, cy, half_w, half_h, radius) + chip;
            if (dist > 0.5f) {
                continue;
            }

            const float edge_alpha = std::clamp(0.5f - dist, 0.0f, 1.0f);
            const float inward = -dist;

            float r = static_cast<float>(surface.rgba[src_idx + 0]) + ambient * spec.scale_r;
            float g = static_cast<float>(surface.rgba[src_idx + 1]) + ambient * spec.scale_g;
            float b = static_cast<float>(surface.rgba[src_idx + 2]) + ambient * spec.scale_b;

            if (inward < bevel_width) {
                constexpr float epsilon = 0.5f;
                const float     gx = RoundedBoxSdf(px + epsilon, py, cx, cy, half_w, half_h, radius) -
                                     RoundedBoxSdf(px - epsilon, py, cx, cy, half_w, half_h, radius);
                const float     gy = RoundedBoxSdf(px, py + epsilon, cx, cy, half_w, half_h, radius) -
                                     RoundedBoxSdf(px, py - epsilon, cx, cy, half_w, half_h, radius);
                const float     glen = std::max(1e-5f, std::hypot(gx, gy));
                const float     nx = gx / glen;
                const float     ny = gy / glen;

                const float light_dot = -(nx * 0.65f + ny * 0.76f);
                // Rounded, or chiselled in two flat facets: a steep outer one and a gentler inner one.
                const float profile = chiselled ? (inward < bevel_width * 0.45f ? 1.0f : 0.45f)
                                                : std::sin(std::min(1.0f, inward / bevel_width) * std::numbers::pi_v<float>);
                const float inner_groove = std::exp(-((inward - groove_at) * (inward - groove_at)) / 3.5f) * 6.0f;
                const float bevel = light_dot * profile * spec.bevel_strength - inner_groove;

                r += bevel * spec.bevel_r;
                g += bevel * spec.bevel_g;
                b += bevel * spec.bevel_b;

                if (inward < 1.8f) {
                    const float rim_t = std::clamp((1.8f - inward) / 1.8f, 0.0f, 1.0f);
                    r = r * (1.0f - rim_t * 0.62f) + spec.rim_r * rim_t;
                    g = g * (1.0f - rim_t * 0.62f) + spec.rim_g * rim_t;
                    b = b * (1.0f - rim_t * 0.62f) + spec.rim_b * rim_t;
                }
            }

            rgba[dst_idx + 0] = static_cast<uint8_t>(std::lround(std::clamp(r * marks, 0.0f, 255.0f)));
            rgba[dst_idx + 1] = static_cast<uint8_t>(std::lround(std::clamp(g * marks, 0.0f, 255.0f)));
            rgba[dst_idx + 2] = static_cast<uint8_t>(std::lround(std::clamp(b * marks, 0.0f, 255.0f)));
            rgba[dst_idx + 3] = static_cast<uint8_t>(std::lround(edge_alpha * 255.0f));
        }
    }

    decoded.levels.push_back(std::move(rgba));
    const unsigned tbp = PortCreateTexture(decoded, PortTextureOwner::Other, nullptr);
    if (tbp == 0) {
        return nullptr;
    }

    CachedWindowTex &entry = cache[key];
    entry.tbp = tbp;
    entry.tex.Initialize();
    std::ranges::copy(spec.tex_name, entry.tex.name);
    entry.tex.name[spec.tex_name.size()] = '\0';
    entry.tex.width = width_px;
    entry.tex.height = height_px;
    entry.tex.bpp = 4;
    entry.tex.block = -1;
    entry.tex.tex0 = static_cast<u_long>(tbp) | (1ull << 34);
    entry.tex.tex1 = 0;
    return &entry.tex;
}

} // namespace

void TrackerWindow::Draw(int x, int y, int width_px, int height_px, int alpha, WindowPreset preset) {
    detail::OnOwnCanvas([&](node::Canvas &canvas) { Draw(canvas, x, y, width_px, height_px, alpha, preset); });
}

void TrackerWindow::Draw(node::Canvas &canvas, int x, int y, int width_px, int height_px, int alpha, WindowPreset preset, int bevel,
                         bool chiselled) {
    if (preset == WindowPreset::None || width_px <= 0 || height_px <= 0 || alpha <= 0) {
        return;
    }
    if (preset == WindowPreset::DarkTranslucent) {
        HelpBox::Draw(canvas, x, y, width_px, height_px, alpha);
        return;
    }
    if (preset == WindowPreset::Recessed) {
        DrawIndentation(canvas, Rect(x, y, width_px, height_px), true, alpha);
        return;
    }

    CTexture *surface = (width_px >= 48 && height_px >= 48)
                            ? GetProceduralWindowTex(width_px, height_px, preset, bevel, chiselled)
                            : nullptr;
    if (surface == nullptr) {
        const float w = std::max(0.0f, (width_px - 28) / 16.0f);
        const float h = std::max(0.0f, (height_px - 76) / 16.0f);
        detail::DrawTreeOn(canvas, [&](node::Control &parent) { AddMenuHelpWin(parent, x, y, w, h, alpha); });
        return;
    }

    setbilinear(0);
    const detail::ScopedCanvasFilter nearest(canvas, node::TextureFilter::Nearest);
    detail::Sprite(canvas, surface, CRect_i_(x, y, width_px, height_px), CRect_i_(0, 0, width_px, height_px), static_cast<unsigned char>(alpha));
}

void TrackerWindow::DrawIndentation(const Rect &box, bool dark_variant, int alpha) {
    detail::OnOwnCanvas([&](node::Canvas &canvas) { DrawIndentation(canvas, box, dark_variant, alpha); });
}

void TrackerWindow::DrawIndentation(node::Canvas &canvas, const Rect &box, bool dark_variant, int alpha) {
    if (box.Empty() || alpha <= 0) {
        return;
    }

    CTexture *tex = detail::GetWhitePixelTex();
    if (tex == nullptr) {
        return;
    }

    const int rim_light_a = (alpha * (dark_variant ? 42 : 55)) >> 7;
    const int rim_shadow_a = (alpha * (dark_variant ? 95 : 70)) >> 7;
    const int mid_shadow_a = (alpha * (dark_variant ? 75 : 52)) >> 7;
    const int floor_a = (alpha * (dark_variant ? 56 : 36)) >> 7;

    detail::DrawRoundedRect(canvas, tex, box.x + 1, box.y + 1, box.w, box.h, 255, 248, 230, rim_light_a, true);
    detail::DrawRoundedRect(canvas, tex, box.x, box.y, box.w - 1, box.h - 1, 0, 0, 0, rim_shadow_a, true);

    if (box.w > 4 && box.h > 4) {
        detail::DrawRoundedRect(canvas, tex, box.x + 1, box.y + 1, box.w - 2, box.h - 2, 0, 0, 0, mid_shadow_a, true);
    }

    if (box.w > 6 && box.h > 6) {
        detail::DrawRoundedRect(canvas, tex, box.x + 2, box.y + 2, box.w - 3, box.h - 3, 0, 0, 0, floor_a, false);
    }
}

void TrackerWindow::DrawShallowWell(node::Canvas &canvas, const Rect &box, int alpha) {
    CTexture *tex = detail::GetWhitePixelTex();
    if (box.Empty() || alpha <= 0 || tex == nullptr) {
        return;
    }
    const auto part = [alpha](int of) { return (alpha * of) >> 7; };
    detail::DrawRoundedRect(canvas, tex, box.x + 1, box.y + 1, box.w, box.h, 255, 248, 230, part(48), true);
    detail::DrawRoundedRect(canvas, tex, box.x, box.y, box.w, box.h, 0, 0, 0, part(64), true);
    if (box.w > 6 && box.h > 6) {
        detail::DrawRoundedRect(canvas, tex, box.x + 2, box.y, box.w - 4, 1, 0, 0, 0, part(56), false);
        detail::DrawRoundedRect(canvas, tex, box.x + 1, box.y + 1, box.w - 2, 1, 0, 0, 0, part(36), false);
        detail::DrawRoundedRect(canvas, tex, box.x, box.y + 2, 1, box.h - 4, 0, 0, 0, part(48), false);
        detail::DrawRoundedRect(canvas, tex, box.x + 1, box.y + 2, 1, box.h - 4, 0, 0, 0, part(28), false);
    }
}

namespace {

// A carved picture's texel: black where it shades (shade below 0), cream where it's lit, as strong as the shade, `cover` of it there.
void SetCarvedTexel(std::vector<uint8_t> &rgba, size_t at, float shade, float cover) {
    const bool lit = shade > 0.0f;
    rgba[at + 0] = lit ? 255 : 0;
    rgba[at + 1] = lit ? 248 : 0;
    rgba[at + 2] = lit ? 230 : 0;
    rgba[at + 3] = static_cast<uint8_t>(std::lround(std::clamp(std::abs(shade) * cover, 0.0f, 1.0f) * 255.0f));
}

// A carved picture made into a texture held in entry.
CTexture *CarvedTex(CachedWindowTex &entry, std::vector<uint8_t> rgba, int width, int height, std::string_view name) {
    PortDecodedTexture decoded{};
    decoded.width = static_cast<unsigned>(width);
    decoded.height = static_cast<unsigned>(height);
    decoded.format = render::TextureFormat::Rgba8;
    decoded.has_alpha = true;
    decoded.levels.push_back(std::move(rgba));
    const unsigned tbp = PortCreateTexture(decoded, PortTextureOwner::Other, nullptr);
    if (tbp == 0) {
        return nullptr;
    }
    entry.tbp = tbp;
    entry.tex.Initialize();
    std::ranges::copy(name, entry.tex.name);
    entry.tex.name[name.size()] = '\0';
    entry.tex.width = width;
    entry.tex.height = height;
    entry.tex.bpp = 4;
    entry.tex.block = -1;
    entry.tex.tex0 = static_cast<u_long>(tbp) | (1ull << 34);
    entry.tex.tex1 = 0;
    return &entry.tex;
}

// The groove's picture: a slot with rounded ends, kCap wide each, its middle stretched; shaded as the socket, its floor lightening
// toward its foot, its top lip in shadow and its bottom rim catching the light.
constexpr int kGrooveHeight = 64;
constexpr int kGrooveCap = 32;
constexpr int kGrooveWidth = 2 * kGrooveCap + 64;

CTexture *GetGrooveTex() {
    static CachedWindowTex entry;
    if (entry.tbp != 0 && PortKeyLive(entry.tbp)) {
        return &entry.tex;
    }
    std::vector<uint8_t> rgba(static_cast<size_t>(kGrooveWidth) * kGrooveHeight * 4, 0);
    constexpr float      kRim = kGrooveHeight * 0.07f;
    constexpr float      kHalfW = kGrooveWidth * 0.5f - kRim - 1.0f;
    constexpr float      kHalfH = kGrooveHeight * 0.5f - kRim - 1.0f;
    constexpr float      kRound = kHalfH * 0.35f;
    constexpr float      kWall = kGrooveHeight * 0.22f;
    constexpr float      kCx = kGrooveWidth * 0.5f;
    constexpr float      kCy = kGrooveHeight * 0.5f;
    for (int y = 0; y < kGrooveHeight; ++y) {
        for (int x = 0; x < kGrooveWidth; ++x) {
            const float px = static_cast<float>(x) + 0.5f;
            const float py = static_cast<float>(y) + 0.5f;
            const float d = RoundedBoxSdf(px, py, kCx, kCy, kHalfW, kHalfH, kRound);
            const float gx = RoundedBoxSdf(px + 0.5f, py, kCx, kCy, kHalfW, kHalfH, kRound) - RoundedBoxSdf(px - 0.5f, py, kCx, kCy, kHalfW, kHalfH, kRound);
            const float gy = RoundedBoxSdf(px, py + 0.5f, kCx, kCy, kHalfW, kHalfH, kRound) - RoundedBoxSdf(px, py - 0.5f, kCx, kCy, kHalfW, kHalfH, kRound);
            const float g = std::max(1e-5f, std::hypot(gx, gy));
            const float toward = -(gx / g * 0.45f + gy / g * 0.89f); // 1 facing the light, above and a little left.
            float       shade = 0.0f;
            float       cover = 0.0f;
            if (d < 0.5f) {
                const float wall = std::clamp(1.0f + d / kWall, 0.0f, 1.0f);
                const float down = std::clamp((py - (kCy - kHalfH)) / (2.0f * kHalfH), 0.0f, 1.0f);
                shade = -0.30f + 0.16f * down - 0.5f * toward * wall;
                cover = std::clamp(0.5f - d, 0.0f, 1.0f);
            }
            if (d > -0.5f && d < kRim + 0.5f && toward < 0.0f) {
                const float rim = std::clamp(kRim + 0.5f - d, 0.0f, 1.0f) * std::clamp(d + 0.5f, 0.0f, 1.0f);
                const float lit = 0.45f * -toward * rim;
                if (cover < 1.0f && lit > 0.0f) {
                    shade = shade * cover + lit * (1.0f - cover);
                    cover = 1.0f;
                }
            }
            SetCarvedTexel(rgba, (static_cast<size_t>(y) * kGrooveWidth + x) * 4, shade, cover);
        }
    }
    return CarvedTex(entry, std::move(rgba), kGrooveWidth, kGrooveHeight, "groove");
}

// The round socket's picture, drawn over what sits in it: its middle clear (where the gem shows, the picture's own stone round it falling
// in the ring), the ring round it half in shadow, deepest under its top-left wall, its bottom-right wall and the rim beyond it catching
// the light; black where it shades, cream where it's lit, by alpha. Drawn once, kPixels across, edges smoothed.
CTexture *GetRoundSocketTex() {
    constexpr int          kPixels = 128;
    static CachedWindowTex entry;
    if (entry.tbp != 0 && PortKeyLive(entry.tbp)) {
        return &entry.tex;
    }
    std::vector<uint8_t> rgba(static_cast<size_t>(kPixels) * kPixels * 4, 0);
    constexpr float      kCentre = kPixels * 0.5f;
    constexpr float      kRim = kPixels * 0.04f;          // The lit rim beyond the edge.
    constexpr float      kRadius = kCentre - kRim - 1.0f; // The socket's edge.
    constexpr float      kWall = kPixels * 0.12f;         // How far in from its edge its wall's shading reaches.
    constexpr float      kLight = -0.70710678f;           // From the top left: a normal's dot with (kLight, kLight).
    constexpr float      kClear = kRadius * 0.70f;        // The clear middle's edge, softened over kClearSoft.
    constexpr float      kClearSoft = kRadius * 0.08f;
    for (int y = 0; y < kPixels; ++y) {
        for (int x = 0; x < kPixels; ++x) {
            const float dx = static_cast<float>(x) + 0.5f - kCentre;
            const float dy = static_cast<float>(y) + 0.5f - kCentre;
            const float d = std::hypot(dx, dy);
            const float toward = d > 0.0f ? (dx * kLight + dy * kLight) / d : 0.0f; // 1 at the top left, -1 at the bottom right.
            float       shade = 0.0f;                                               // Negative darkens, positive lights.
            float       cover = 0.0f;
            if (d < kRadius + 0.5f) {
                const float wall = std::clamp(1.0f - (kRadius - d) / kWall, 0.0f, 1.0f);
                shade = -0.5f - 0.6f * toward * wall;
                cover = std::clamp(kRadius + 0.5f - d, 0.0f, 1.0f) * std::clamp((d - kClear) / kClearSoft, 0.0f, 1.0f);
            }
            if (d > kRadius - 0.5f && d < kRadius + kRim + 0.5f && toward < 0.0f) {
                const float rim = std::clamp(kRadius + kRim + 0.5f - d, 0.0f, 1.0f) * std::clamp(d - kRadius + 0.5f, 0.0f, 1.0f);
                const float lit = 0.4f * -toward * rim;
                if (cover < 1.0f && lit > 0.0f) {
                    shade = shade * cover + lit * (1.0f - cover);
                    cover = 1.0f;
                }
            }
            SetCarvedTexel(rgba, (static_cast<size_t>(y) * kPixels + x) * 4, shade, cover);
        }
    }
    return CarvedTex(entry, std::move(rgba), kPixels, kPixels, "round_socket");
}

} // namespace

namespace {

// The carved band's picture for a band w x h logical pixels, kBandDetail texels to each: a raised strip, its edge cut round it, two strands
// weaving along it in grooves and a diamond cut twice at its middle; black where it shades, cream where it's lit.
constexpr int kBandDetail = 4;

CTexture *GetBandTex(int w, int h) {
    static std::map<std::pair<int, int>, CachedWindowTex> cache;
    if (const auto found = cache.find({w, h}); found != cache.end() && found->second.tbp != 0 && PortKeyLive(found->second.tbp)) {
        return &found->second.tex;
    }
    const int            tw = w * kBandDetail;
    const int            th = h * kBandDetail;
    std::vector<uint8_t> rgba(static_cast<size_t>(tw) * th * 4, 0);
    const float          k = static_cast<float>(kBandDetail);
    const float          cx = tw * 0.5f;
    const float          cy = th * 0.5f;
    const float          half_w = tw * 0.5f - k;
    const float          half_h = th * 0.5f - k;
    const float          amp = half_h * 0.5f;
    const float          period = th * 2.4f;
    const float          wave = 2.0f * std::numbers::pi_v<float> / period;
    constexpr float      kLx = -0.55f;
    constexpr float      kLy = -0.83f;
    // A groove along a signed distance s (texels) whose outward normal is nx, ny: its far wall from the light lit, its near wall shaded.
    const auto groove = [&](float s, float nx, float ny, float width) {
        const float core = std::clamp(1.0f - std::abs(s) / width, 0.0f, 1.0f);
        const float facing = -(nx * kLx + ny * kLy);
        return core * (-0.5f + 0.45f * (s > 0.0f ? 1.0f : -1.0f) * facing);
    };
    const auto sdf_normal = [&](auto sdf, float px, float py, float &nx, float &ny) {
        const float gx = sdf(px + 0.5f, py) - sdf(px - 0.5f, py);
        const float gy = sdf(px, py + 0.5f) - sdf(px, py - 0.5f);
        const float g = std::max(1e-5f, std::hypot(gx, gy));
        nx = gx / g;
        ny = gy / g;
    };
    const auto strip = [&](float px, float py) { return RoundedBoxSdf(px, py, cx, cy, half_w, half_h, half_h * 0.5f); };
    const auto diamond = [&](float scale) {
        return [&, scale](float px, float py) { return (std::abs(px - cx) / (th * 1.1f * scale) + std::abs(py - cy) / (half_h * scale) - 1.0f) * half_h * scale; };
    };
    const auto outer = diamond(0.95f);
    const auto inner = diamond(0.5f);
    for (int y = 0; y < th; ++y) {
        for (int x = 0; x < tw; ++x) {
            const float px = static_cast<float>(x) + 0.5f;
            const float py = static_cast<float>(y) + 0.5f;
            const float d = strip(px, py);
            if (d > k) {
                continue;
            }
            float nx = 0.0f;
            float ny = 0.0f;
            sdf_normal(strip, px, py, nx, ny);
            float shade = d < 0.0f ? 0.08f : 0.0f; // The strip stands a little from the stone.
            shade += groove(d, nx, ny, k * 0.9f);
            const float od = outer(px, py);
            if (d < -k && od > k * 1.2f && std::abs(px - cx) < half_w - half_h) {
                // The strands: y = cy +- amp sin(wave x), each a groove, their normal across the curve.
                for (const float sign : {1.0f, -1.0f}) {
                    const float slope = sign * amp * wave * std::cos(wave * (px - cx));
                    const float norm = std::sqrt(1.0f + slope * slope);
                    const float s = (py - (cy + sign * amp * std::sin(wave * (px - cx)))) / norm;
                    shade += groove(s, -slope / norm, 1.0f / norm, k * 1.15f);
                }
            }
            if (d < -k * 0.5f) {
                sdf_normal(outer, px, py, nx, ny);
                shade += groove(od, nx, ny, k * 1.1f);
                sdf_normal(inner, px, py, nx, ny);
                shade += groove(inner(px, py), nx, ny, k * 1.0f);
            }
            const float cover = std::clamp(0.5f + (k - d), 0.0f, 1.0f) * std::clamp(k + 0.5f - d, 0.0f, 1.0f);
            SetCarvedTexel(rgba, (static_cast<size_t>(y) * tw + x) * 4, std::clamp(shade, -1.0f, 1.0f), cover);
        }
    }
    CachedWindowTex made;
    if (CarvedTex(made, std::move(rgba), tw, th, "carved_band") == nullptr) {
        return nullptr; // Nothing kept for a size that couldn't be made.
    }
    CachedWindowTex &entry = cache[{w, h}];
    entry = made;
    return &entry.tex;
}

} // namespace

void TrackerWindow::DrawCarvedBand(node::Canvas &canvas, const Rect &box, int alpha) {
    if (box.w < 4 || box.h < 4 || box.w > 1024 || box.h > 128 || alpha <= 0) {
        return;
    }
    CTexture *band = GetBandTex(box.w, box.h);
    if (band == nullptr) {
        return;
    }
    const detail::ScopedCanvasFilter smooth(canvas, node::TextureFilter::Linear);
    detail::Sprite(canvas, band, CRect_i_(box.x, box.y, box.w, box.h), CRect_i_(0, 0, band->width, band->height), static_cast<unsigned char>(alpha));
}

void TrackerWindow::DrawGroove(node::Canvas &canvas, const Rect &box, int alpha) {
    CTexture *groove = box.Empty() || alpha <= 0 ? nullptr : GetGrooveTex();
    if (groove == nullptr) {
        return;
    }
    const detail::ScopedCanvasFilter smooth(canvas, node::TextureFilter::Linear);
    const auto                       a = static_cast<unsigned char>(alpha);
    // Its ends at the picture's own shape, half as wide as the groove is tall; its middle stretched between them.
    const int cap = std::min(box.h / 2, box.w / 2);
    detail::Sprite(canvas, groove, CRect_i_(box.x, box.y, cap, box.h), CRect_i_(0, 0, kGrooveCap, kGrooveHeight), a);
    if (box.w > 2 * cap) {
        detail::Sprite(canvas, groove, CRect_i_(box.x + cap, box.y, box.w - 2 * cap, box.h), CRect_i_(kGrooveCap, 0, kGrooveWidth - 2 * kGrooveCap, kGrooveHeight), a);
    }
    detail::Sprite(canvas, groove, CRect_i_(box.x + box.w - cap, box.y, cap, box.h), CRect_i_(kGrooveWidth - kGrooveCap, 0, kGrooveCap, kGrooveHeight), a);
}

void TrackerWindow::DrawRoundSocket(node::Canvas &canvas, const Rect &box, int alpha) {
    CTexture *socket = box.Empty() || alpha <= 0 ? nullptr : GetRoundSocketTex();
    if (socket == nullptr) {
        return;
    }
    const detail::ScopedCanvasFilter smooth(canvas, node::TextureFilter::Linear);
    detail::Sprite(canvas, socket, CRect_i_(box.x, box.y, box.w, box.h), CRect_i_(0, 0, socket->width, socket->height), static_cast<unsigned char>(alpha));
}

void TrackerWindow::DrawRaisedPlate(node::Canvas &canvas, const Rect &box, int alpha) {
    CTexture *tex = detail::GetWhitePixelTex();
    if (box.Empty() || alpha <= 0 || tex == nullptr) {
        return;
    }
    const auto part = [alpha](int of) { return (alpha * of) >> 7; };
    detail::DrawRoundedRect(canvas, tex, box.x, box.y, box.w, box.h, 255, 248, 230, part(18), true);
    if (box.w > 6 && box.h > 6) {
        // The shadow it casts, just beyond its bottom and right edges.
        detail::DrawRoundedRect(canvas, tex, box.x + 2, box.y + box.h, box.w - 2, 1, 0, 0, 0, part(72), false);
        detail::DrawRoundedRect(canvas, tex, box.x + box.w, box.y + 2, 1, box.h - 2, 0, 0, 0, part(60), false);
        detail::DrawRoundedRect(canvas, tex, box.x + box.w - 1, box.y + box.h - 1, 1, 1, 0, 0, 0, part(60), false);
        detail::DrawRoundedRect(canvas, tex, box.x + 2, box.y, box.w - 4, 1, 255, 248, 230, part(64), false);
        detail::DrawRoundedRect(canvas, tex, box.x, box.y + 2, 1, box.h - 4, 255, 248, 230, part(44), false);
        detail::DrawRoundedRect(canvas, tex, box.x + 2, box.y + box.h - 1, box.w - 4, 1, 0, 0, 0, part(56), false);
        detail::DrawRoundedRect(canvas, tex, box.x + box.w - 1, box.y + 2, 1, box.h - 4, 0, 0, 0, part(44), false);
    }
}

namespace {

// The battle menu's pack the stone banner is loaded from, kept until the next load: a block's textures
// are drawn from the bytes they were loaded from.
std::vector<u_long128> g_banner_pack;
CTexture              *g_banner_tex = nullptr;

} // namespace

CTexture *detail::LoadedStoneBannerTex() {
    return g_banner_tex;
}

bool TrackerWindow::LoadStoneBanner(int block) {
    ReleaseStoneBanner();
    char                 pack_name[] = "dungeon/dunmenu5.pak";
    const std::string    path = std::string(GetMenuTextureDir()) + GetNowSelectLanguage(GetMenuLangFlag()) + pack_name;
    const std::uintmax_t size = data::DataFileSize(path);
    if (size == 0) {
        return false;
    }
    // Reading may rewrite a message file in the pack into the whole sectors after it.
    g_banner_pack.assign((static_cast<std::size_t>(size) + 0x1000) / sizeof(u_long128) + 1, u_long128{});
    LoadFileMenuData(pack_name, reinterpret_cast<unsigned int *>(g_banner_pack.data()));
    char  image_name[] = "btlmenu2.img";
    auto *image = GetPackFile(reinterpret_cast<u_int *>(g_banner_pack.data()), image_name, nullptr);
    if (image == nullptr) {
        return false;
    }

    std::array<LOADTEXTURE_INFO2, 2> textures = {
        LOADTEXTURE_INFO2{.name = reinterpret_cast<char *>(image), .block_no = block, .mipmap = 0},
        LOADTEXTURE_INFO2{.name = nullptr,                         .block_no = 0,     .mipmap = 0},
    };
    std::array<int, 2> blocks = {block, -1};
    MenuTextureDelete(blocks.data());
    TexManager.CleanUpTextureList();
    TexManager.LoadTextureBlockEX(-1, textures.data());
    char texture_name[] = "wepstatus";
    g_banner_tex = TexManager.GetTexture(texture_name, block);
    return g_banner_tex != nullptr;
}

void TrackerWindow::ReleaseStoneBanner() {
    g_banner_tex = nullptr;
}

void TrackerWindow::DrawStoneBanner(const Rect &box, int alpha, int brightness,
                                    std::string_view title, const TextStyle &title_style) {
    detail::OnOwnCanvas([&](node::Canvas &canvas) { DrawStoneBanner(canvas, box, alpha, brightness, title, title_style); });
}

void TrackerWindow::DrawStoneBanner(node::Canvas &canvas, const Rect &box, int alpha, int brightness, std::string_view title,
                                    const TextStyle &title_style) {
    if (box.Empty() || alpha <= 0) {
        return;
    }

    CTexture *wep_tex = detail::GetWepStatusTex();
    if (wep_tex == nullptr) {
        DrawIndentation(canvas, box, false, alpha);
    } else {
        setbilinear(0);
        const detail::ScopedCanvasFilter nearest(canvas, node::TextureFilter::Nearest);
        const auto                       bright = static_cast<unsigned char>(brightness);
        const auto                       a = static_cast<unsigned char>(alpha);
        const int left_w = std::min(40, box.w / 3);
        const int right_w = std::min(32, box.w / 3);
        const int mid_w = std::max(0, box.w - left_w - right_w);

        detail::SpriteColoured(canvas, wep_tex, CRect_i_(box.x, box.y, left_w, box.h), CRect_i_(0xE0, 0x1A8, 0x28, 0x20), bright, bright, bright, a);
        if (mid_w > 0) {
            detail::SpriteColoured(canvas, wep_tex, CRect_i_(box.x + left_w, box.y, mid_w, box.h), CRect_i_(0x108, 0x1A8, 0x78, 0x20), bright, bright,
                                   bright, a);
        }
        if (right_w > 0) {
            detail::SpriteColoured(canvas, wep_tex, CRect_i_(box.x + left_w + mid_w, box.y, right_w, box.h), CRect_i_(0xD4, 0x1D4, 0x20, 0x20),
                                   bright, bright, bright, a);
        }
    }

    if (!title.empty()) {
        MenuTextureReload(detail::kMessageTextureBlock);
        Label label(title, title_style);
        detail::TextOn(canvas, [&] { label.Draw(box.CenterX(), box.y + 1, alpha); });
    }
}

void HelpBox::Draw(int x, int y, int width_px, int height_px, int alpha) {
    detail::OnOwnCanvas([&](node::Canvas &canvas) { Draw(canvas, x, y, width_px, height_px, alpha); });
}

void HelpBox::Draw(node::Canvas &canvas, int x, int y, int width_px, int height_px, int alpha) {
    setbilinear(0);
    const detail::ScopedCanvasFilter nearest(canvas, node::TextureFilter::Nearest);
    MenuTextureReload(BtlMenuReadBlock);
    const float w = std::max(0.0f, (width_px - 48) / 16.0f);
    const float h = std::max(0.0f, (height_px - 44) / 16.0f);
    detail::DrawTreeOn(canvas, [&](node::Control &parent) { AddMenuHelpWin(parent, x, y, w, h, alpha); });
}

void HelpBox::DrawTitled(int box_x, int bottom_y, int box_w, int text_offset_x,
                         std::string_view title, std::string_view desc,
                         int alpha, int line_height) {
    if (title.empty() || desc.empty() || alpha <= 0) {
        return;
    }

    const int                draw_x = box_x + (text_offset_x > 0 ? text_offset_x : 22);
    const int                max_text_w = box_w - 46;
    std::vector<std::string> lines = WrapText(desc, max_text_w);
    const int                num_lines = std::max(1, static_cast<int>(lines.size()));
    const int                box_h = 32 + (num_lines * line_height);
    const int                box_y = bottom_y - box_h;
    const int                title_y = box_y + 12;
    const int                desc_y = title_y + 24;

    // The box and its lines as a control tree, faded together.
    node::Root     root;
    node::Control &content = root.Content();
    content.theme = node::RetailTheme();
    content.modulate.a = static_cast<float>(alpha) / 128.0f;
    node::Panel &box = content.Add<node::Panel>();
    box.Overrides().SetStyleBox("Panel", "panel", std::make_shared<node::RetailWindowBox>(WindowPreset::DarkTranslucent, true));
    box.SetPlace({static_cast<float>(box_x), static_cast<float>(box_y)}, {static_cast<float>(box_w), static_cast<float>(box_h)});
    node::AddGameLabel(content, std::string(title), static_cast<float>(draw_x), static_cast<float>(title_y), 1.0f, ColorWhite);
    for (size_t i = 0; i < lines.size(); ++i) {
        node::AddGameLabel(content, lines[i], static_cast<float>(draw_x), static_cast<float>(desc_y + static_cast<int>(i) * line_height), 1.0f,
                           ColorWhite);
    }
    root.Layout();
    node::RenderCanvas canvas;
    root.Draw(canvas);
}

void TabPlate::Draw(int left, int right, int y, int alpha) {
    detail::OnOwnCanvas([&](node::Canvas &canvas) { Draw(canvas, left, right, y, alpha); });
}

void TabPlate::Draw(node::Canvas &canvas, int left, int right, int y, int alpha) {
    constexpr int plate_side = 24;
    constexpr int plate_height = 44;
    const float   middle = std::max(0.0f, static_cast<float>(right - left + 28 - 2 * plate_side) / 16.0f);
    detail::DrawTreeOn(canvas, [&](node::Control &parent) { AddMenuHelpWin(parent, left - 14, y - (plate_height - 20) / 2, middle, 0.0f, alpha); });
}

void Divider::DrawVertical(int x, int top_y, int bottom_y, int alpha) {
    detail::OnOwnCanvas([&](node::Canvas &canvas) { DrawVertical(canvas, x, top_y, bottom_y, alpha); });
}

void Divider::DrawHorizontal(int left_x, int right_x, int y, int alpha) {
    detail::OnOwnCanvas([&](node::Canvas &canvas) { DrawHorizontal(canvas, left_x, right_x, y, alpha); });
}

void Divider::DrawVertical(node::Canvas &canvas, int x, int top_y, int bottom_y, int alpha) {
    CTexture *tex = detail::GetWhitePixelTex();
    if (tex == nullptr || bottom_y <= top_y) {
        return;
    }
    const CRect_i_ uv_white(0x6A, 0x6E, 1, 1);
    const int      h = bottom_y - top_y;
    const auto     shade = [&](const CRect_i_ &dest, unsigned char r, unsigned char g, unsigned char b, int part) {
        detail::SpriteColoured(canvas, tex, dest, uv_white, r, g, b, static_cast<unsigned char>((alpha * part) >> 7));
    };

    shade(CRect_i_(x - 1, top_y, 1, h), 0, 0, 0, 50);
    shade(CRect_i_(x, top_y, 1, h), 0, 0, 0, 95);
    shade(CRect_i_(x + 1, top_y, 1, h), 0, 0, 0, 65);
    shade(CRect_i_(x + 2, top_y + 1, 1, h - 1), 255, 248, 230, 48);
}

void Divider::DrawHorizontal(node::Canvas &canvas, int left_x, int right_x, int y, int alpha) {
    CTexture *tex = detail::GetWhitePixelTex();
    if (tex == nullptr || right_x <= left_x) {
        return;
    }
    const CRect_i_ uv_white(0x6A, 0x6E, 1, 1);
    const int      w = right_x - left_x;
    const auto     shade = [&](const CRect_i_ &dest, unsigned char r, unsigned char g, unsigned char b, int part) {
        detail::SpriteColoured(canvas, tex, dest, uv_white, r, g, b, static_cast<unsigned char>((alpha * part) >> 7));
    };

    shade(CRect_i_(left_x, y - 1, w, 1), 0, 0, 0, 50);
    shade(CRect_i_(left_x, y, w, 1), 0, 0, 0, 95);
    shade(CRect_i_(left_x, y + 1, w, 1), 0, 0, 0, 65);
    shade(CRect_i_(left_x + 1, y + 2, w - 1, 1), 255, 248, 230, 48);
}

} // namespace dc::ui
