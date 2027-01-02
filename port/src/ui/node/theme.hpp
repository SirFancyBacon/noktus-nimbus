#pragma once

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include "ui/node/canvas.hpp"
#include "ui/node/types.hpp"

/**
 * Looks (docs/UI_FRAMEWORK.md, "Themes"): a control's colours, sizes, fonts, surfaces and sounds come from a theme by its type and a name
 * (Godot's Theme), never from numbers in a screen. The retail theme reproduces retail's look; another theme, or a pack, changes single
 * entries and falls back to the theme under it for the rest.
 */
namespace dc::ui::node {

/** A control's surface, drawn under its content (Godot's StyleBox): what it draws, and how far in from its edges the content sits. */
class StyleBox {
public:
    virtual ~StyleBox() = default;

    /** Draws the surface over `rect`, its colours multiplied by `modulate`. */
    virtual void Draw(Canvas &canvas, const Rect2 &rect, const Color &modulate) const = 0;

    Margins content_margins{}; /**< How far in from each edge the content sits. */
};

/** No surface, only margins. */
class StyleBoxEmpty final : public StyleBox {
public:
    void Draw(Canvas &, const Rect2 &, const Color &) const override {}
};

/** A flat colour, with a border of its own colour as wide as `border` says on each side. */
class StyleBoxFlat final : public StyleBox {
public:
    void Draw(Canvas &canvas, const Rect2 &rect, const Color &modulate) const override;

    Color   background{0.0f, 0.0f, 0.0f, 0.5f};
    Color   border_color{1.0f, 1.0f, 1.0f, 1.0f};
    Margins border{};
};

/**
 * A card: a rectangle with rounded corners (`radius`, in logical pixels), its fill shaded from `top` to `bottom`, inside a border of its own
 * colour and width, with an optional `rim`, a line of another colour just inside the border (a lit edge). Drawn in thin rows, each as wide
 * as the rounding leaves it, so it needs no picture.
 */
class StyleBoxCard final : public StyleBox {
public:
    void Draw(Canvas &canvas, const Rect2 &rect, const Color &modulate) const override;

    Color top{0.16f, 0.18f, 0.24f, 0.94f};
    Color bottom{0.08f, 0.09f, 0.13f, 0.94f};
    Color border_color{0.72f, 0.62f, 0.40f, 1.0f};
    Color rim{0.0f, 0.0f, 0.0f, 0.0f};
    float border = 2.0f;
    float radius = 8.0f;
};

/** Colours shaded over its rectangle (a color_rect's `shade`): a bar's fill, its gradient across what's filled. */
class StyleBoxShaded final : public StyleBox {
public:
    void Draw(Canvas &canvas, const Rect2 &rect, const Color &modulate) const override { canvas.DrawRectShaded(rect, colours * modulate); }

    Corners colours{};
};

/**
 * A region of a picture stretched over the control, as a nine-patch: its corners (`patch`, in texels from the region's edges, and drawn at
 * that many logical pixels) kept as painted, its edges stretched along, its middle both ways. A patch of 0 stretches the whole region.
 */
class StyleBoxTexture final : public StyleBox {
public:
    void Draw(Canvas &canvas, const Rect2 &rect, const Color &modulate) const override;

    TextureRef texture{};
    Rect2      region{};          /**< The region of the picture, in texels; empty: the whole picture. */
    Margins    patch{};           /**< The corners kept as painted, in texels. */
    Color      tint{};            /**< Multiplies the picture. */
    bool       draw_center = true; /**< Whether the middle is drawn, or only the frame. */
};

/**
 * A set of looks, each by a control type and a name ("Button", "font_color"). A look the theme lacks is taken from its fallback, and so on
 * down; the retail theme is the last.
 */
class Theme {
public:
    void SetColor(std::string_view type, std::string_view name, const Color &color);
    void SetConstant(std::string_view type, std::string_view name, float value);
    void SetFont(std::string_view type, std::string_view name, std::shared_ptr<const Font> font);
    void SetFontSize(std::string_view type, std::string_view name, float size);
    void SetStyleBox(std::string_view type, std::string_view name, std::shared_ptr<const StyleBox> box);
    void SetSound(std::string_view type, std::string_view name, std::string_view sound);

    std::optional<Color>            GetColor(std::string_view type, std::string_view name) const;
    std::optional<float>            GetConstant(std::string_view type, std::string_view name) const;
    std::shared_ptr<const Font>     GetFont(std::string_view type, std::string_view name) const;
    std::optional<float>            GetFontSize(std::string_view type, std::string_view name) const;
    std::shared_ptr<const StyleBox> GetStyleBox(std::string_view type, std::string_view name) const;
    std::optional<std::string>      GetSound(std::string_view type, std::string_view name) const;

    std::shared_ptr<const Theme> fallback; /**< Where a look this theme lacks is taken from; none: the end of the chain. */

private:
    template <typename T>
    using Table = std::map<std::string, T, std::less<>>;

    Table<Color>                           m_colors;
    Table<float>                           m_constants;
    Table<std::shared_ptr<const Font>>     m_fonts;
    Table<float>                           m_font_sizes;
    Table<std::shared_ptr<const StyleBox>> m_boxes;
    Table<std::string>                     m_sounds;
};

/** The theme every tree falls back to last (the retail theme, once the game has set one); a theme with nothing in it until then. */
const std::shared_ptr<const Theme> &DefaultTheme();

/** Sets the theme every tree falls back to last. */
void SetDefaultTheme(std::shared_ptr<const Theme> theme);

} // namespace dc::ui::node
