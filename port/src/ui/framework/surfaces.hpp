#pragma once

#include <string_view>
#include <utility>

#include "ui/framework/text.hpp"
#include "ui/framework/types.hpp"

namespace dc::ui::node {
class Canvas;
}

namespace dc::ui {

/**
 * Visual material presets for window background plates.
 */
enum class WindowPreset {
    BlueStone,
    Paper,
    DarkTranslucent,
    Recessed,
    None,
};

/**
 * Procedural and 9-slice window surface renderer.
 */
class TrackerWindow {
public:
    /**
     * Draws a window plate of the specified preset at (x, y).
     */
    static void Draw(int x, int y, int width_px, int height_px, int alpha = 0x80,
                     WindowPreset preset = WindowPreset::BlueStone);

    /** How wide the stone and paper plates' bevelled edge is, in logical pixels, unless a window asks for another. */
    static constexpr int kBevel = 12;

    /**
     * As Draw, on a canvas; a stone or paper plate (one 48 pixels or more each way) with its edge bevelled `bevel` wide, and `chiselled`,
     * its outline chipped, its bevel cut in two flat facets and cracks and pits in its stone, its colours the plate's own.
     */
    static void Draw(node::Canvas &canvas, int x, int y, int width_px, int height_px, int alpha, WindowPreset preset, int bevel = kBevel,
                     bool chiselled = false);

    /**
     * Draws a window plate of the specified preset inside a bounding rectangle.
     */
    static void Draw(const Rect &box, int alpha = 0x80,
                     WindowPreset preset = WindowPreset::BlueStone) {
        Draw(box.x, box.y, box.w, box.h, alpha, preset);
    }

    /**
     * Draws a parchment paper window plate at (x, y).
     */
    static void DrawPaper(int x, int y, int width_px, int height_px, int alpha = 0x80) {
        Draw(x, y, width_px, height_px, alpha, WindowPreset::Paper);
    }

    /**
     * Draws a parchment paper window plate inside a bounding rectangle.
     */
    static void DrawPaper(const Rect &box, int alpha = 0x80) {
        Draw(box.x, box.y, box.w, box.h, alpha, WindowPreset::Paper);
    }

    /**
     * Draws a dark translucent window plate at (x, y).
     */
    static void DrawDark(int x, int y, int width_px, int height_px, int alpha = 0x80) {
        Draw(x, y, width_px, height_px, alpha, WindowPreset::DarkTranslucent);
    }

    /**
     * Draws a dark translucent window plate inside a bounding rectangle.
     */
    static void DrawDark(const Rect &box, int alpha = 0x80) {
        Draw(box.x, box.y, box.w, box.h, alpha, WindowPreset::DarkTranslucent);
    }

    /**
     * Draws a recessed inner well with top-left shadow and bottom-right rim highlight.
     */
    static void DrawIndentation(const Rect &box, bool dark_variant = true, int alpha = 0x80);

    /** As DrawIndentation, on a canvas. */
    static void DrawIndentation(node::Canvas &canvas, const Rect &box, bool dark_variant, int alpha);

    /**
     * A broad, shallow well, on a canvas: its floor half in shadow, deepest under its top and left lips, a rim of light along its
     * bottom-right. DrawIndentation's layers suit a groove; over a wide box they'd darken it to black.
     */
    static void DrawShallowWell(node::Canvas &canvas, const Rect &box, int alpha);

    /**
     * A plate raised from the stone, on a canvas: its face a little lighter, lit along its top and left edges, darker along its bottom
     * and right, and casting a shadow down and right. A heading's plate on a tablet.
     */
    static void DrawRaisedPlate(node::Canvas &canvas, const Rect &box, int alpha);

    /**
     * A groove cut into the stone for a gauge, filling box, on a canvas: a slot with rounded ends, shadowed under its top lip, its floor
     * lightening toward its foot, its bottom rim catching the light; from a picture drawn once with smooth edges, its ends kept to their
     * shape and its middle stretched to the box's length. A gauge's fill sits in it two rows below its top.
     */
    static void DrawGroove(node::Canvas &canvas, const Rect &box, int alpha);

    /**
     * A carved band across a tablet, filling box (up to 1024 by 128), on a canvas: a strip standing a little from the stone, its edge cut,
     * two strands weaving along it in grooves and a diamond cut twice at its middle; from a picture drawn once for its size, finely.
     */
    static void DrawCarvedBand(node::Canvas &canvas, const Rect &box, int alpha);

    /**
     * A round socket cut into the stone, filling box, on a canvas: DrawShallowWell's look in a ring, its middle left clear, from a picture
     * drawn once with smooth edges and scaled to the box. Drawn before an icon with clear edges, or after one whose own background would
     * show, which the ring then shades.
     */
    static void DrawRoundSocket(node::Canvas &canvas, const Rect &box, int alpha);

    /**
     * Loads the stone banner's picture (wepstatus, from the battle menu's pack) into block, for a screen
     * drawn outside the battle menu, the only place the game loads it. The block is the screen's: it
     * holds nothing else of the screen's meanwhile. Returns false when the data lacks the picture.
     */
    static bool LoadStoneBanner(int block);

    /**
     * Stops drawing from the picture LoadStoneBanner loaded, before its screen reuses the block.
     */
    static void ReleaseStoneBanner();

    /**
     * Draws a 3-piece stone title banner with an optional centered title label.
     */
    static void DrawStoneBanner(const Rect &box, int alpha = 0x80, int brightness = 0x80,
                                std::string_view title = {},
                                const TextStyle &title_style = {
                                    .color = ColorGold,
                                    .drop_shadow = true,
                                    .align = Alignment::Center,
                                    .scale = metrics::kScaleHeader,
                                });

    /** As DrawStoneBanner, on a canvas (its title still drawn as text is). */
    static void DrawStoneBanner(node::Canvas &canvas, const Rect &box, int alpha, int brightness, std::string_view title,
                                const TextStyle &title_style);
};

/**
 * Translucent 9-slice help box and titled description panel renderer.
 */
class HelpBox {
public:
    /**
     * Draws an untitled translucent 9-slice help box at (x, y).
     */
    static void Draw(int x, int y, int width_px, int height_px, int alpha = 0x80);

    /** As Draw, on a canvas. */
    static void Draw(node::Canvas &canvas, int x, int y, int width_px, int height_px, int alpha);

    /**
     * Draws an untitled translucent 9-slice help box inside a bounding rectangle.
     */
    static void Draw(const Rect &box, int alpha = 0x80) {
        Draw(box.x, box.y, box.w, box.h, alpha);
    }

    /**
     * Draws a bottom-anchored help box with a title line and word-wrapped description.
     */
    static void DrawTitled(int box_x, int bottom_y, int box_w, int text_offset_x,
                           std::string_view title, std::string_view desc,
                           int alpha = 0x80, int line_height = 28);
};

/**
 * Horizontal backing plate for tab strips.
 */
class TabPlate {
public:
    /**
     * Draws a horizontal tab backing plate spanning from left to right at vertical position y.
     */
    static void Draw(int left, int right, int y, int alpha = 0x80);

    /** As Draw, on a canvas. */
    static void Draw(node::Canvas &canvas, int left, int right, int y, int alpha);
};

/**
 * Beveled separator line renderer for multi-pane layouts.
 */
class Divider {
public:
    /**
     * Draws a vertical recessed divider line from top_y to bottom_y at horizontal position x.
     */
    static void DrawVertical(int x, int top_y, int bottom_y, int alpha = 0x80);

    /**
     * Draws a horizontal recessed divider line from left_x to right_x at vertical position y.
     */
    static void DrawHorizontal(int left_x, int right_x, int y, int alpha = 0x80);

    /** As DrawVertical and DrawHorizontal, on a canvas. */
    static void DrawVertical(node::Canvas &canvas, int x, int top_y, int bottom_y, int alpha);
    static void DrawHorizontal(node::Canvas &canvas, int left_x, int right_x, int y, int alpha);
};

} // namespace dc::ui
