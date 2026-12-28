#include "text/digit_sheets.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <list>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <print>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include "platform/config.hpp"
#include "render/renderer_calls.hpp"
#include "render/texture_registry.hpp"
#include "render/types.hpp"
#include "text/captionfont.hpp"

namespace dc::text::digits {

namespace {

#ifdef __has_embed
// #embed is C23's; clang offers it to C++ as an extension, which __has_embed has already checked for.
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wc23-extensions"
#if __has_embed("../../../tools/font/ChronicleDigits-Regular.ttf")
#define CHRONICLE_HAS_EMBEDDED_DIGIT_FONT 1
alignas(16) constexpr unsigned char kEmbeddedDigitFont[] = {
#embed "../../../tools/font/ChronicleDigits-Regular.ttf"
};
#else
// The font is in the repository: missing, a path is wrong, and the game's own digits would stand in for it unseen.
#error "tools/font/ChronicleDigits-Regular.ttf not found from port/src/text"
#endif
#pragma clang diagnostic pop
#endif

constexpr std::u32string_view kDigits = U"0123456789";

// stayframe: the HUD's, the hit numbers' and the floor plate's italic sets (red, yellow, white), each standing on a drop; the small HUD
// sets (white, red), whose 0 the sheet paints small and round (drawn full-size, in the 8's box), and the menus' upright sets (yellow, cream), with their "/" and the cream set's "( + )".
constexpr Set kStayframe[] = {
    {0, 124, 12, 17, true, 2, kDigits, false, true},
    {0, 141, 12, 17, true, 2, kDigits, false, true},
    {0, 158, 12, 17, true, 2, kDigits, false, true},
    {0, 176, 12, 12, false, 0, U"0123456789/", false, false, 8},
    {0, 188, 12, 12, false, 0, U"0123456789/", false, false, 8},
    {0, 200, 12, 12, false, 0, U"0123456789/"},
    {0, 212, 12, 12, false, 0, U"0123456789/(+)"},
};
// perbrd: the money rows (gold, pink, blue) in lit metal, each with "+ -", and the board counts' italic sets with "/".
constexpr Set kPerbrd[] = {
    {0, 220, 12, 12, false, 4, U"0123456789+\u2212", true},
    {0, 232, 12, 12, false, 4, U"0123456789+\u2212", true},
    {0, 244, 12, 12, false, 4, U"0123456789+\u2212", true},
    {144, 220, 12, 12, true, 1, U"0123456789/"},
    {144, 232, 12, 12, true, 1, U"0123456789/"},
};
// status: the weapon marks' italic set. wepstatus: the weapon menu's values, with "/".
constexpr Set kStatus[] = {
    {256, 96, 12, 14, true, 1, kDigits},
};
constexpr Set kWepstatus[] = {
    {212, 500, 12, 12, false, 0, U"0123456789/"},
};

constexpr Sheet kSheets[] = {
    {"stayframe", 640, 224, kStayframe},
    {"perbrd",    512, 256, kPerbrd   },
    {"status",    384, 256, kStatus   },
    {"wepstatus", 384, 512, kWepstatus},
};

// The font drawn at a 200-pixel em (its 1000 units at 0.2 a pixel) before it's fitted: a set's weight is in these pixels.
constexpr float kFontScale = 0.2f;
// How far a slanted set leans: across, per pixel up.
constexpr float kSlant = 0.10f;
// A texel's painted fill: opaque and light.
constexpr int kOpaque = 100;
constexpr int kLight = 110;

using Rgb = std::array<float, 3>;

// Coverage, 0 to 1, w by h.
struct Coverage {
    int                w = 0;
    int                h = 0;
    std::vector<float> a;

    float &At(int x, int y) { return a[static_cast<std::size_t>(y) * w + x]; }

    float At(int x, int y) const { return a[static_cast<std::size_t>(y) * w + x]; }
};

Coverage Blank(int w, int h) {
    return Coverage{w, h, std::vector<float>(static_cast<std::size_t>(std::max(w, 0)) * std::max(h, 0), 0.0f)};
}

// The greatest coverage within radius pixels across and down (a square, as the sets' weight and outlines were measured with).
Coverage Grow(const Coverage &in, int radius) {
    if (radius <= 0) {
        return in;
    }
    Coverage across = Blank(in.w, in.h);
    for (int y = 0; y < in.h; y++) {
        for (int x = 0; x < in.w; x++) {
            float most = 0.0f;
            for (int dx = std::max(0, x - radius); dx <= std::min(in.w - 1, x + radius); dx++) {
                most = std::max(most, in.At(dx, y));
            }
            across.At(x, y) = most;
        }
    }
    Coverage out = Blank(in.w, in.h);
    for (int y = 0; y < in.h; y++) {
        for (int x = 0; x < in.w; x++) {
            float most = 0.0f;
            for (int dy = std::max(0, y - radius); dy <= std::min(in.h - 1, y + radius); dy++) {
                most = std::max(most, across.At(x, dy));
            }
            out.At(x, y) = most;
        }
    }
    return out;
}

// A light blur (a Gaussian 0.6 pixels wide), softening an outline's edge.
Coverage Soften(const Coverage &in) {
    constexpr float kSide = 0.166f;
    constexpr float kMiddle = 1.0f - 2 * kSide;
    auto            pass = [](const Coverage &from, bool down) {
        Coverage to = Blank(from.w, from.h);
        for (int y = 0; y < from.h; y++) {
            for (int x = 0; x < from.w; x++) {
                const int   lo_x = down ? x : std::max(0, x - 1);
                const int   hi_x = down ? x : std::min(from.w - 1, x + 1);
                const int   lo_y = down ? std::max(0, y - 1) : y;
                const int   hi_y = down ? std::min(from.h - 1, y + 1) : y;
                const float before = (down ? y > 0 : x > 0) ? from.At(lo_x, lo_y) : 0.0f;
                const float after = (down ? y + 1 < from.h : x + 1 < from.w) ? from.At(hi_x, hi_y) : 0.0f;
                to.At(x, y) = kSide * before + kMiddle * from.At(x, y) + kSide * after;
            }
        }
        return to;
    };
    return pass(pass(in, false), true);
}

// One axis of a resampling: for each output pixel, the source pixels it takes and their weights (a tent as wide as a source pixel, or
// as an output pixel's span of them when shrinking).
struct Taps {
    std::vector<int>   first;
    std::vector<int>   count;
    std::vector<float> weights; // count[i] of them for pixel i, in order
};

Taps MakeTaps(int from, int to) {
    Taps        taps;
    const float ratio = static_cast<float>(from) / static_cast<float>(to);
    const float support = std::max(1.0f, ratio);
    for (int i = 0; i < to; i++) {
        const float centre = (static_cast<float>(i) + 0.5f) * ratio - 0.5f;
        const int   lo = std::max(0, static_cast<int>(std::floor(centre - support)) + 1);
        const int   hi = std::min(from - 1, static_cast<int>(std::ceil(centre + support)) - 1);
        float       total = 0.0f;
        const auto  start = taps.weights.size();
        for (int s = lo; s <= hi; s++) {
            const float weight = std::max(0.0f, 1.0f - std::abs(static_cast<float>(s) - centre) / support);
            taps.weights.push_back(weight);
            total += weight;
        }
        if (total <= 0.0f) {
            // Past the source's edge: the nearest pixel.
            taps.weights.resize(start);
            const int nearest = std::clamp(static_cast<int>(std::lround(centre)), 0, from - 1);
            taps.first.push_back(nearest);
            taps.count.push_back(1);
            taps.weights.push_back(1.0f);
            continue;
        }
        for (auto k = start; k < taps.weights.size(); k++) {
            taps.weights[k] /= total;
        }
        taps.first.push_back(lo);
        taps.count.push_back(hi - lo + 1);
    }
    return taps;
}

Coverage Resample(const Coverage &in, int w, int h) {
    if (in.w <= 0 || in.h <= 0 || w <= 0 || h <= 0) {
        return Blank(std::max(w, 0), std::max(h, 0));
    }
    const Taps across = MakeTaps(in.w, w);
    const Taps down = MakeTaps(in.h, h);
    Coverage   wide = Blank(w, in.h);
    for (int y = 0; y < in.h; y++) {
        std::size_t k = 0;
        for (int x = 0; x < w; x++) {
            float sum = 0.0f;
            for (int t = 0; t < across.count[x]; t++, k++) {
                sum += across.weights[k] * in.At(across.first[x] + t, y);
            }
            wide.At(x, y) = sum;
        }
    }
    Coverage    out = Blank(w, h);
    std::size_t k = 0;
    for (int y = 0; y < h; y++) {
        const std::size_t row = k;
        for (int x = 0; x < w; x++) {
            k = row;
            float sum = 0.0f;
            for (int t = 0; t < down.count[y]; t++, k++) {
                sum += down.weights[k] * wide.At(x, down.first[y] + t);
            }
            out.At(x, y) = std::clamp(sum, 0.0f, 1.0f);
        }
    }
    return out;
}

// The glyph's ink as the font draws it at a 200-pixel em, cut to its ink, weighted and slanted as its set is: the shape that's fitted
// into a painted glyph's box.
std::optional<Coverage> MakeGlyphShape(char32_t ch, int weight, bool slant) {
    std::vector<unsigned char> alpha;
    int                        w = 0;
    int                        h = 0;
    int                        x0 = 0;
    int                        y0 = 0;
    if (!capfont::RenderGlyphScaled(ch, capfont::kDigitSlot, kFontScale, alpha, w, h, x0, y0) || w <= 0 || h <= 0) {
        return std::nullopt;
    }
    int left = w;
    int right = -1;
    int top = h;
    int bottom = -1;
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            if (alpha[static_cast<std::size_t>(y) * w + x] != 0) {
                left = std::min(left, x);
                right = std::max(right, x);
                top = std::min(top, y);
                bottom = std::max(bottom, y);
            }
        }
    }
    if (right < left) {
        return std::nullopt;
    }
    // Room for the weight on every side, so it thickens the strokes outward as well as in.
    Coverage shape = Blank(right - left + 1 + 2 * weight, bottom - top + 1 + 2 * weight);
    for (int y = top; y <= bottom; y++) {
        for (int x = left; x <= right; x++) {
            shape.At(x - left + weight, y - top + weight) = static_cast<float>(alpha[static_cast<std::size_t>(y) * w + x]) / 255.0f;
        }
    }
    shape = Grow(shape, weight);
    if (slant) {
        // Its foot where it stands, its top leant right.
        const int lean = static_cast<int>(std::ceil(kSlant * static_cast<float>(shape.h - 1)));
        Coverage  leant = Blank(shape.w + lean, shape.h);
        for (int y = 0; y < leant.h; y++) {
            const float shift = kSlant * static_cast<float>(shape.h - 1 - y);
            for (int x = 0; x < leant.w; x++) {
                const float source = static_cast<float>(x) - shift;
                const int   s0 = static_cast<int>(std::floor(source));
                const float t = source - static_cast<float>(s0);
                const float a = s0 >= 0 && s0 < shape.w ? shape.At(s0, y) : 0.0f;
                const float b = s0 + 1 >= 0 && s0 + 1 < shape.w ? shape.At(s0 + 1, y) : 0.0f;
                leant.At(x, y) = a * (1.0f - t) + b * t;
            }
        }
        shape = std::move(leant);
    }
    return shape;
}

// GlyphShape's, made once for each glyph, weight and slant: the sets share them.
std::shared_ptr<const Coverage> GlyphShape(char32_t ch, int weight, bool slant) {
    static std::mutex                                                                 mutex;
    static std::map<std::tuple<char32_t, int, bool>, std::shared_ptr<const Coverage>> made;
    const auto                                                                        key = std::make_tuple(ch, weight, slant);
    {
        const std::lock_guard lock(mutex);
        if (const auto found = made.find(key); found != made.end()) {
            return found->second;
        }
    }
    std::optional<Coverage>         shape = MakeGlyphShape(ch, weight, slant);
    std::shared_ptr<const Coverage> kept = shape ? std::make_shared<const Coverage>(std::move(*shape)) : nullptr;
    const std::lock_guard           lock(mutex);
    made.emplace(key, kept);
    return kept;
}

// The sheet as straight RGBA at its texels; empty where its first level isn't a whole picture of a format it knows.
std::vector<std::uint8_t> Straight(const render::PortDecodedTexture &texture) {
    const std::size_t pixels = static_cast<std::size_t>(texture.width) * texture.height;
    const bool        indexed = texture.format == render::TextureFormat::Index8;
    if ((!indexed && texture.format != render::TextureFormat::Rgba8) || texture.levels[0].size() < (indexed ? pixels : pixels * 4)) {
        return {};
    }
    std::vector<std::uint8_t> rgba(pixels * 4);
    if (indexed) {
        for (std::size_t pixel = 0; pixel < pixels; pixel++) {
            const std::uint32_t colour = texture.palette[texture.levels[0][pixel]];
            std::memcpy(&rgba[pixel * 4], &colour, 4);
        }
    } else {
        std::memcpy(rgba.data(), texture.levels[0].data(), pixels * 4);
    }
    return rgba;
}

// The money rows' faces, at a texel of a cell: 0 the white top, 1 the cream left, 2 the gold lower right.
int Face(int x, int y) {
    if (x + y >= 12) {
        return 2;
    }
    if (x - y <= -1) {
        return x + y < 10 ? 1 : 2;
    }
    return 0;
}

// A face's colour across a cell: colour = c[0] + c[1] x + c[2] y, in texels.
using Slope = std::array<Rgb, 3>;

// The least-squares slope through points (x, y, colour); none with fewer than three.
std::optional<Slope> FitSlope(const std::vector<std::array<float, 5>> &points) {
    if (points.size() < 3) {
        return std::nullopt;
    }
    std::array<std::array<double, 3>, 3> m{};
    std::array<std::array<double, 3>, 3> v{};
    for (const auto &p : points) {
        const std::array<double, 3> row = {1.0, p[0], p[1]};
        for (int i = 0; i < 3; i++) {
            for (int j = 0; j < 3; j++) {
                m[i][j] += row[i] * row[j];
            }
            for (int c = 0; c < 3; c++) {
                v[i][c] += row[i] * p[2 + c];
            }
        }
    }
    // Gauss-Jordan on the 3x3 normal equations, the three colours at once.
    for (int col = 0; col < 3; col++) {
        int pivot = col;
        for (int r = col + 1; r < 3; r++) {
            if (std::abs(m[r][col]) > std::abs(m[pivot][col])) {
                pivot = r;
            }
        }
        if (std::abs(m[pivot][col]) < 1e-9) {
            return std::nullopt;
        }
        std::swap(m[col], m[pivot]);
        std::swap(v[col], v[pivot]);
        for (int r = 0; r < 3; r++) {
            if (r == col) {
                continue;
            }
            const double f = m[r][col] / m[col][col];
            for (int j = 0; j < 3; j++) {
                m[r][j] -= f * m[col][j];
            }
            for (int c = 0; c < 3; c++) {
                v[r][c] -= f * v[col][c];
            }
        }
    }
    Slope slope{};
    for (int i = 0; i < 3; i++) {
        for (int c = 0; c < 3; c++) {
            slope[i][c] = static_cast<float>(v[i][c] / m[i][i]);
        }
    }
    return slope;
}

// A set as the sheet paints it: its outline's colour, and its fill's, row by row or as metal; a drop's side colour.
struct Look {
    Rgb                  outline{};
    std::optional<Rgb>   side;
    std::vector<Rgb>     rows; // the fill's colour at each texel row of a cell
    bool                 metal = false;
    std::array<Slope, 3> faces{};
    std::optional<Rgb>   glint;
};

bool IsFill(const std::uint8_t *p) {
    return p[3] > kOpaque && p[0] + p[1] + p[2] > 3 * kLight;
}

const std::uint8_t *Texel(const std::vector<std::uint8_t> &rgba, int sheet_width, int x, int y) {
    return &rgba[(static_cast<std::size_t>(y) * sheet_width + x) * 4];
}

std::optional<Look> Measure(const Set &set, const std::vector<std::uint8_t> &rgba, int sheet_width, int rows) {
    const int                                        cells = static_cast<int>(set.glyphs.size());
    Look                                             look;
    std::array<double, 3>                            ring{};
    std::size_t                                      ring_count = 0;
    std::vector<std::array<double, 3>>               fill_sum(rows, std::array<double, 3>{});
    std::vector<int>                                 fill_count(rows, 0);
    std::array<std::vector<std::array<float, 5>>, 3> face_points;
    std::array<double, 3>                            glint{};
    int                                              glint_count = 0;
    std::array<double, 3>                            side{};
    int                                              side_count = 0;
    for (int cell = 0; cell < cells; cell++) {
        for (int y = 0; y < rows; y++) {
            for (int x = 0; x < set.width; x++) {
                const std::uint8_t *p = Texel(rgba, sheet_width, set.x + cell * set.width + x, set.y + y);
                if (p[3] <= kOpaque) {
                    continue;
                }
                if (!IsFill(p)) {
                    // A drop's side: the texels right under the fill.
                    if (set.drop && y > 0 && IsFill(Texel(rgba, sheet_width, set.x + cell * set.width + x, set.y + y - 1))) {
                        for (int c = 0; c < 3; c++) {
                            side[c] += p[c];
                        }
                        side_count++;
                        continue;
                    }
                    for (int c = 0; c < 3; c++) {
                        ring[c] += p[c];
                    }
                    ring_count++;
                    continue;
                }
                for (int c = 0; c < 3; c++) {
                    fill_sum[y][c] += p[c];
                }
                fill_count[y]++;
                if (set.metal) {
                    // The glint: a warm texel in the white face near the top left.
                    if (p[0] - p[2] > 20 && y < 5 && x + y < 11 && x - y > -1) {
                        for (int c = 0; c < 3; c++) {
                            glint[c] += p[c];
                        }
                        glint_count++;
                        continue;
                    }
                    face_points[Face(x, y)].push_back(
                        {static_cast<float>(x), static_cast<float>(y), static_cast<float>(p[0]), static_cast<float>(p[1]), static_cast<float>(p[2])});
                }
            }
        }
    }
    if (std::ranges::all_of(fill_count, [](int n) { return n == 0; })) {
        return std::nullopt;
    }
    for (int c = 0; c < 3; c++) {
        look.outline[c] = ring_count > 0 ? static_cast<float>(ring[c] / static_cast<double>(ring_count)) : 0.0f;
    }
    if (set.drop) {
        look.side = side_count > 0 ? Rgb{static_cast<float>(side[0] / side_count), static_cast<float>(side[1] / side_count),
                                         static_cast<float>(side[2] / side_count)}
                                   : look.outline;
    }
    // Rows without fill take the nearest rows' colours between them, or the nearest row's past the ends.
    look.rows.resize(rows);
    std::vector<int> have;
    for (int y = 0; y < rows; y++) {
        if (fill_count[y] > 0) {
            have.push_back(y);
            for (int c = 0; c < 3; c++) {
                look.rows[y][c] = static_cast<float>(fill_sum[y][c] / fill_count[y]);
            }
        }
    }
    for (int y = 0; y < rows; y++) {
        if (fill_count[y] > 0) {
            continue;
        }
        const auto after = std::ranges::upper_bound(have, y);
        if (after == have.begin()) {
            look.rows[y] = look.rows[have.front()];
        } else if (after == have.end()) {
            look.rows[y] = look.rows[have.back()];
        } else {
            const int   hi = *after;
            const int   lo = *(after - 1);
            const float t = static_cast<float>(y - lo) / static_cast<float>(hi - lo);
            for (int c = 0; c < 3; c++) {
                look.rows[y][c] = look.rows[lo][c] * (1.0f - t) + look.rows[hi][c] * t;
            }
        }
    }
    if (set.metal) {
        look.metal = true;
        for (int face = 0; face < 3; face++) {
            const std::optional<Slope> slope = FitSlope(face_points[face]);
            if (!slope) {
                look.metal = false; // too little of a face to fit: the colour row by row instead
                break;
            }
            look.faces[face] = *slope;
        }
        if (glint_count > 0) {
            look.glint = Rgb{static_cast<float>(glint[0] / glint_count), static_cast<float>(glint[1] / glint_count),
                             static_cast<float>(glint[2] / glint_count)};
        }
    }
    return look;
}

// The fill's colour at a pixel of a cell painted at detail pixels a texel.
Rgb Material(const Look &look, int px, int py, int detail) {
    const float d = static_cast<float>(detail);
    if (!look.metal) {
        return look.rows[std::clamp(py / detail, 0, static_cast<int>(look.rows.size()) - 1)];
    }
    // At texel centres' coordinates, the faces' edges a third of a texel soft.
    const float u = (static_cast<float>(px) + 0.5f) / d - 0.5f;
    const float v = (static_cast<float>(py) + 0.5f) / d - 0.5f;
    auto        colour = [&](int face) {
        const Slope &s = look.faces[face];
        Rgb          out{};
        for (int c = 0; c < 3; c++) {
            out[c] = std::clamp(s[0][c] + s[1][c] * u + s[2][c] * v, 0.0f, 255.0f);
        }
        return out;
    };
    auto        step = [](float distance) { return std::clamp(distance / 0.33f + 0.5f, 0.0f, 1.0f); };
    const float gold_top = step(u + v - 11.5f); // x + y >= 12
    const float left = step(-(u - v + 0.5f));   // x - y <= -1
    const float gold_left = step(u + v - 9.5f); // x + y >= 10, in the left face
    const Rgb   white = colour(0);
    const Rgb   cream = colour(1);
    const Rgb   gold = colour(2);
    Rgb         out{};
    for (int c = 0; c < 3; c++) {
        const float lower = cream[c] * (1.0f - gold_left) + gold[c] * gold_left;
        const float inner = white[c] * (1.0f - left) + lower * left;
        out[c] = inner * (1.0f - gold_top) + gold[c] * gold_top;
    }
    return out;
}

// Coverage with what lies up to n pixels above each pixel brought down onto it: a shape swept n pixels down.
Coverage SweepDown(const Coverage &in, int n) {
    Coverage out = in;
    for (int y = 0; y < in.h; y++) {
        for (int x = 0; x < in.w; x++) {
            for (int k = 1; k <= n && k <= y; k++) {
                out.At(x, y) = std::max(out.At(x, y), in.At(x, y - k));
            }
        }
    }
    return out;
}

// A cell painted: the glyph filling the painted glyph's box (box_* in texels, from the cell's top left) in the set's look, ringed by its
// outline a texel wide (standing on a drop where the set has one: a texel of its side's colour under it and the outline a texel deeper
// below), the rest of the cell clear. RGBA, cell_w by cell_h.
std::vector<std::uint8_t> PaintCell(const Coverage &shape, const Look &look, int cell_w, int cell_h, int box_x, int box_y, int box_w,
                                    int box_h, int detail) {
    const Coverage glyph = Resample(shape, box_w * detail, box_h * detail);
    Coverage       mask = Blank(cell_w, cell_h);
    for (int y = 0; y < glyph.h; y++) {
        for (int x = 0; x < glyph.w; x++) {
            const int cx = box_x * detail + x;
            const int cy = box_y * detail + y;
            if (cx < cell_w && cy < cell_h) {
                mask.At(cx, cy) = glyph.At(x, y);
            }
        }
    }
    // A drop: the glyph swept a texel down in the side's colour, and its outline swept as far again.
    const Coverage dropped = look.side ? SweepDown(mask, detail) : Blank(cell_w, cell_h);
    Coverage       ring = Soften(Grow(look.side ? dropped : mask, detail));
    if (look.side) {
        ring = SweepDown(ring, detail);
    }
    // The glint where the painting has it: on the glyph's solid pixel nearest 3.5 texels across and 2.5 down from the cell's corner.
    int glint_x = -1;
    int glint_y = -1;
    if (look.metal && look.glint) {
        float nearest = 1e30f;
        for (int y = 0; y < cell_h; y++) {
            for (int x = 0; x < cell_w; x++) {
                if (mask.At(x, y) <= 200.0f / 255.0f) {
                    continue;
                }
                const float dx = static_cast<float>(x) / static_cast<float>(detail) - 3.5f;
                const float dy = static_cast<float>(y) / static_cast<float>(detail) - 2.5f;
                if (dx * dx + dy * dy < nearest) {
                    nearest = dx * dx + dy * dy;
                    glint_x = x;
                    glint_y = y;
                }
            }
        }
    }
    const float               glint_sigma = 0.55f * static_cast<float>(detail);
    std::vector<std::uint8_t> out(static_cast<std::size_t>(cell_w) * cell_h * 4, 0);
    for (int y = 0; y < cell_h; y++) {
        for (int x = 0; x < cell_w; x++) {
            const float m = mask.At(x, y);
            const float r = ring.At(x, y);
            const float s = dropped.At(x, y);
            if (m <= 0.0f && r <= 0.0f && s <= 0.0f) {
                continue; // clear
            }
            Rgb fill = m > 0.0f ? Material(look, x, y, detail) : Rgb{};
            if (glint_x >= 0 && m > 0.0f) {
                const float dx = static_cast<float>(x - glint_x);
                const float dy = static_cast<float>(y - glint_y);
                const float a = std::exp(-(dx * dx + dy * dy) / (2.0f * glint_sigma * glint_sigma));
                for (int c = 0; c < 3; c++) {
                    fill[c] = fill[c] * (1.0f - a) + (*look.glint)[c] * a;
                }
            }
            // The outline laid on the clear cell, the drop's side over it, the fill over both, kept as straight colour: a soft edge
            // keeps its layer's colour and fades by its alpha alone.
            std::uint8_t *p = &out[(static_cast<std::size_t>(y) * cell_w + x) * 4];
            const float   beneath = s + r * (1.0f - s);
            const float   alpha = m + beneath * (1.0f - m);
            for (int c = 0; c < 3; c++) {
                const float under = (look.side ? (*look.side)[c] * s : 0.0f) + look.outline[c] * r * (1.0f - s);
                const float premultiplied = fill[c] * m + under * (1.0f - m);
                p[c] = static_cast<std::uint8_t>(std::lround(std::clamp(alpha > 0.0f ? premultiplied / alpha : 0.0f, 0.0f, 255.0f)));
            }
            p[3] = static_cast<std::uint8_t>(std::lround(std::clamp(255.0f * alpha, 0.0f, 255.0f)));
        }
    }
    return out;
}

std::vector<std::uint8_t> Halve(const std::vector<std::uint8_t> &rgba, unsigned width, unsigned height) {
    const unsigned            w = std::max(1u, width >> 1);
    const unsigned            h = std::max(1u, height >> 1);
    std::vector<std::uint8_t> out(static_cast<std::size_t>(w) * h * 4);
    for (unsigned y = 0; y < h; y++) {
        for (unsigned x = 0; x < w; x++) {
            for (unsigned c = 0; c < 4; c++) {
                unsigned sum = 0;
                for (unsigned dy = 0; dy < 2; dy++) {
                    for (unsigned dx = 0; dx < 2; dx++) {
                        const unsigned sx = std::min(width - 1, x * 2 + dx);
                        const unsigned sy = std::min(height - 1, y * 2 + dy);
                        sum += rgba[(static_cast<std::size_t>(sy) * width + sx) * 4 + c];
                    }
                }
                out[(static_cast<std::size_t>(y) * w + x) * 4 + c] = static_cast<std::uint8_t>((sum + 2) / 4);
            }
        }
    }
    return out;
}

// A cell painted, and where in the sheet at its detail it goes.
struct PaintedCell {
    std::size_t               x = 0;
    std::size_t               y = 0;
    int                       width = 0;
    int                       height = 0;
    std::vector<std::uint8_t> pixels;
};

// Every cell of sheet painted from rgba (the sheet at its texels) at detail d.
std::vector<PaintedCell> PaintCells(const Sheet &sheet, const std::vector<std::uint8_t> &rgba, int width, int height, int d) {
    std::vector<PaintedCell> painted;
    for (const Set &set : sheet.sets) {
        const int cells = static_cast<int>(set.glyphs.size());
        const int rows = std::min(set.height, height - set.y);
        if (rows <= 0 || set.x + cells * set.width > width) {
            continue;
        }
        const std::optional<Look> look = Measure(set, rgba, width, rows);
        if (!look) {
            continue;
        }

        // A painted glyph's box: where its fill is (right below left where it has none).
        struct Box {
            int left, right, top, bottom;
        };

        auto box_of = [&](int cell) {
            Box box{set.width, -1, rows, -1};
            for (int y = 0; y < rows; y++) {
                for (int x = 0; x < set.width; x++) {
                    if (IsFill(Texel(rgba, width, set.x + cell * set.width + x, set.y + y))) {
                        box = {std::min(box.left, x), std::max(box.right, x), std::min(box.top, y), std::max(box.bottom, y)};
                    }
                }
            }
            return box;
        };
        for (int cell = 0; cell < cells; cell++) {
            Box box = box_of(cell);
            if (box.right < box.left) {
                continue;
            }
            if (cell == 0 && set.zero_box > 0 && set.zero_box < cells) {
                if (const Box other = box_of(set.zero_box); other.right >= other.left) {
                    box = other;
                }
            }
            const int                             left = box.left;
            const int                             right = box.right;
            const int                             top = box.top;
            const int                             bottom = box.bottom;
            const std::shared_ptr<const Coverage> shape = GlyphShape(set.glyphs[cell], set.weight, set.slant);
            if (!shape) {
                continue;
            }
            PaintedCell out;
            out.x = static_cast<std::size_t>(set.x + cell * set.width) * d;
            out.y = static_cast<std::size_t>(set.y) * d;
            out.width = set.width * d;
            out.height = rows * d;
            out.pixels = PaintCell(*shape, *look, out.width, out.height, left, top, right - left + 1, bottom - top + 1, d);
            painted.push_back(std::move(out));
        }
    }
    return painted;
}

std::uint64_t Fnv1a(const std::vector<std::uint8_t> &bytes) {
    std::uint64_t hash = 14695981039346656037ull;
    for (const std::uint8_t byte : bytes) {
        hash = (hash ^ byte) * 1099511628211ull;
    }
    return hash;
}

// The cells painted lately, by sheet, detail and the sheet's pixels: the menus load their sheets again each time they open, and the
// same sheet is painted the same, so it's painted once (a few megabytes at most: cells, not sheets).
struct Painted {
    std::string_view                                sheet;
    unsigned                                        detail = 0;
    std::uint64_t                                   pixels = 0;
    std::shared_ptr<const std::vector<PaintedCell>> cells;
};

constexpr std::size_t kRemembered = 8;

std::shared_ptr<const std::vector<PaintedCell>> CellsFor(const Sheet &sheet, const std::vector<std::uint8_t> &rgba, int width, int height,
                                                         unsigned detail) {
    static std::mutex         mutex;
    static std::list<Painted> remembered; // the latest first
    const std::uint64_t       pixels = Fnv1a(rgba);
    {
        const std::lock_guard lock(mutex);
        for (auto it = remembered.begin(); it != remembered.end(); ++it) {
            if (it->sheet == sheet.name && it->detail == detail && it->pixels == pixels) {
                remembered.splice(remembered.begin(), remembered, it);
                return remembered.front().cells;
            }
        }
    }
    const auto start = std::chrono::steady_clock::now();
    auto       cells = std::make_shared<const std::vector<PaintedCell>>(PaintCells(sheet, rgba, width, height, static_cast<int>(detail)));
    std::println(stderr, "digits: {} painted at {}x, {} cells, in {:.1f} ms", sheet.name, detail, cells->size(),
                 std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
    const std::lock_guard lock(mutex);
    remembered.push_front(Painted{sheet.name, detail, pixels, cells});
    if (remembered.size() > kRemembered) {
        remembered.pop_back();
    }
    return cells;
}

} // namespace

std::span<const Sheet> Sheets() {
    return kSheets;
}

const Sheet *Find(std::string_view name, unsigned width, unsigned height) {
    for (const Sheet &sheet : kSheets) {
        if (sheet.name == name && std::cmp_equal(sheet.width, width) && std::cmp_equal(sheet.height, height)) {
            return &sheet;
        }
    }
    return nullptr;
}

unsigned DetailFor(float ui_scale) {
    return ui_scale > 4.0f ? 8u : 4u;
}

bool Ready() {
    static std::once_flag once;
    std::call_once(once, [] {
#ifdef CHRONICLE_HAS_EMBEDDED_DIGIT_FONT
        if (!capfont::LoadDigitFontMemory(kEmbeddedDigitFont, sizeof(kEmbeddedDigitFont))) {
            std::println(stderr, "font: the digit font (embedded ChronicleDigits-Regular.ttf) can't be read; the game's own digits stay");
        }
#endif
    });
    return capfont::DigitFontLoaded();
}

bool Paint(const Sheet &sheet, render::PortDecodedTexture &texture, unsigned detail) {
    if (detail != 2 && detail != 4 && detail != 8) {
        return false;
    }
    if (texture.scale != 1 || texture.levels.empty() || std::cmp_not_equal(texture.width, sheet.width) ||
        std::cmp_not_equal(texture.height, sheet.height) || !Ready()) {
        return false;
    }
    const auto                      width = static_cast<int>(texture.width);
    const auto                      height = static_cast<int>(texture.height);
    const auto                      d = static_cast<int>(detail);
    const std::vector<std::uint8_t> rgba = Straight(texture);
    if (rgba.empty()) {
        return false;
    }
    const std::shared_ptr<const std::vector<PaintedCell>> cells = CellsFor(sheet, rgba, width, height, detail);
    if (cells->empty()) {
        return false;
    }

    // The sheet enlarged, each texel a block of pixels, the cells then painted over it.
    const std::size_t         big_width = static_cast<std::size_t>(width) * d;
    std::vector<std::uint8_t> big(big_width * height * d * 4);
    for (int y = 0; y < height; y++) {
        std::uint8_t *row = &big[static_cast<std::size_t>(y) * d * big_width * 4];
        for (int x = 0; x < width; x++) {
            const std::uint8_t *texel = Texel(rgba, width, x, y);
            for (int k = 0; k < d; k++) {
                std::memcpy(row + (static_cast<std::size_t>(x) * d + k) * 4, texel, 4);
            }
        }
        for (int k = 1; k < d; k++) {
            std::memcpy(row + static_cast<std::size_t>(k) * big_width * 4, row, big_width * 4);
        }
    }

    for (const PaintedCell &cell : *cells) {
        for (int y = 0; y < cell.height; y++) {
            std::memcpy(&big[((cell.y + y) * big_width + cell.x) * 4], &cell.pixels[static_cast<std::size_t>(y) * cell.width * 4],
                        static_cast<std::size_t>(cell.width) * 4);
        }
    }
    std::vector<std::vector<std::uint8_t>> levels;
    levels.push_back(std::move(big));
    for (std::size_t level = 1; level < texture.levels.size(); level++) {
        const unsigned above_w = std::max(1u, (texture.width * detail) >> (level - 1));
        const unsigned above_h = std::max(1u, (texture.height * detail) >> (level - 1));
        levels.push_back(Halve(levels.back(), above_w, above_h));
    }
    texture.levels = std::move(levels);
    texture.scale = detail;
    texture.format = render::TextureFormat::Rgba8;
    texture.has_alpha = true;
    texture.four_bit = false;
    return true;
}

bool Prepare(const char *name, render::PortDecodedTexture &texture) {
    if (name == nullptr || texture.from_pack || texture.scale != 1) {
        return false;
    }
    const Sheet *sheet = Find(name, texture.width, texture.height);
    if (sheet == nullptr) {
        return false;
    }
    // Pack Textures at Game Size, for less GPU memory: twice the game's detail, still smooth at its own size.
    if (platform::ConfigGet().pack_textures_game_size) {
        return Paint(*sheet, texture, 2);
    }
    const render::LogicalMapping mapping = render::GetUiMapping(render::kMainTarget);
    return Paint(*sheet, texture, DetailFor(std::max(mapping.scale_x, mapping.scale_y)));
}

} // namespace dc::text::digits
