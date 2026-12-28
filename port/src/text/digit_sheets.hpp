#pragma once

#include <span>
#include <string_view>

namespace dc::render {
struct PortDecodedTexture;
} // namespace dc::render

/**
 * The game's painted digits drawn from Chronicle Digits (tools/font/ChronicleDigits-Regular.ttf) as their sheets load: every digit set on
 * the HUD's and the menus' sheets, with the "/", "+", "-" and brackets beside them, is painted into its sheet at 4 or 8 times the sheet's
 * detail (2 with Pack Textures at Game Size), in the look the set has there, measured from the sheet itself: its outline's colour, its
 * fill's colour row by row (the money rows' lit metal instead: three flat faces split on 45-degree lines and a glint), its slant, its
 * weight and the drop the big sets stand on, each glyph filling the box the painted one fills. The game draws the sheets as it always has,
 * so every number it shows is the font's. A pack's own picture of a sheet is left as the pack has it.
 */
namespace dc::text::digits {

/** A run of cells on a sheet, painted from the font. */
struct Set {
    int                 x = 0;         /**< The first cell's left, in texels. */
    int                 y = 0;         /**< The cells' top. */
    int                 width = 0;     /**< A cell's width; the cells run right from x. */
    int                 height = 0;    /**< A cell's height. */
    bool                slant = false; /**< Leaning as the italic sets do. */
    int                 weight = 0;    /**< Extra stroke weight, in pixels of the font drawn at a 200-pixel em. */
    std::u32string_view glyphs;        /**< The cells' characters, left to right. */
    bool                metal = false; /**< The money rows' lit metal, in place of the fill's colour row by row. */
    bool                drop = false;  /**< Standing on a drop: a texel of a darker side under the glyph, the outline a texel deeper. */
    int                 zero_box = -1; /**< The cell whose painted box the 0 is drawn in, where the sheet paints its 0 small; -1 its own. */
};

/** A sheet of digits: its texture's name and size, and its sets. */
struct Sheet {
    std::string_view     name;
    int                  width = 0;
    int                  height = 0;
    std::span<const Set> sets;
};

/** Every sheet painted. */
std::span<const Sheet> Sheets();

/** The sheet with this name and size, or null. */
const Sheet *Find(std::string_view name, unsigned width, unsigned height);

/** The detail a sheet is painted at for a screen whose UI is ui_scale pixels to a texel: 4, or 8 where 4 would be enlarged. */
unsigned DetailFor(float ui_scale);

/** Whether the font is there to paint with (it's loaded the first time this is asked). */
bool Ready();

/**
 * Paints sheet's sets into texture, which must be the game's own picture at the game's size, at detail (2, 4 or 8) pixels to its texel.
 * False, leaving it as it was, when it can't.
 */
bool Paint(const Sheet &sheet, render::PortDecodedTexture &texture, unsigned detail);

/**
 * As a texture loads: paints it when it's one of the sheets and the game's own picture, at the detail for the screen (2 with Pack Textures at
 * Game Size). Says whether it did.
 */
bool Prepare(const char *name, render::PortDecodedTexture &texture);

} // namespace dc::text::digits
