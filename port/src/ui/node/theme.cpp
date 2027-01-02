#include "ui/node/theme.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <optional>
#include <vector>

namespace dc::ui::node {

namespace {

std::string Key(std::string_view type, std::string_view name) {
    return std::format("{}/{}", type, name);
}

// A look from a theme or the first theme under it that has one.
template <typename T, typename Get>
T Lookup(const Theme *theme, Get get) {
    for (; theme != nullptr; theme = theme->fallback.get()) {
        if (T found = get(*theme)) {
            return found;
        }
    }
    return T{};
}

std::shared_ptr<const Theme> &DefaultThemeSlot() {
    static std::shared_ptr<const Theme> theme = std::make_shared<Theme>();
    return theme;
}

} // namespace

namespace {

// A card's rows: a quarter of a logical pixel each where its corners round, fine enough at any window's scale.
constexpr float kCardRow = 0.25f;

// How far in a quarter circle of radius leaves a row `height` tall, `down` from the circle's top.
float RoundInset(float radius, float down, float height) {
    const float from_middle = radius - (down + height / 2.0f);
    return radius - std::sqrt(std::max(radius * radius - from_middle * from_middle, 0.0f));
}

// A colour between top and bottom by where y stands in rect.
Color Between(const Rect2 &rect, const Color &top, const Color &bottom, float y) {
    const float t = std::clamp((y - rect.y) / rect.h, 0.0f, 1.0f);
    return Color{top.r + (bottom.r - top.r) * t, top.g + (bottom.g - top.g) * t, top.b + (bottom.b - top.b) * t, top.a + (bottom.a - top.a) * t};
}

// A rounded rectangle filled in rows, top to bottom, each row's colour between top and bottom by its height and each as wide as the
// corners' rounding leaves it (a quarter circle of radius at each corner), the rows sent as one draw.
void FillRounded(Canvas &canvas, const Rect2 &rect, float radius, const Color &top, const Color &bottom) {
    if (rect.w <= 0.0f || rect.h <= 0.0f || (top.a <= 0.0f && bottom.a <= 0.0f)) {
        return;
    }
    radius = std::clamp(radius, 0.0f, std::min(rect.w, rect.h) / 2.0f);
    std::vector<Canvas::ShadedRect> rows;
    const auto row = [&](float y, float height, float inset) {
        rows.push_back({{rect.x + inset, y, rect.w - 2.0f * inset, height}, Corners::Vertical(Between(rect, top, bottom, y), Between(rect, top, bottom, y + height))});
    };
    for (float y = 0.0f; y < radius; y += kCardRow) {
        const float height = std::min(kCardRow, radius - y);
        const float inset = RoundInset(radius, y, height);
        row(rect.y + y, height, inset);
        row(rect.Bottom() - y - height, height, inset);
    }
    if (rect.h > 2.0f * radius) {
        row(rect.y + radius, rect.h - 2.0f * radius, 0.0f);
    }
    canvas.DrawRectsShaded(rows);
}

// A rounded ring of one colour: what lies between a rounded rectangle and the one `width` inside it (its radius that much less), drawn as
// left and right pieces of each row, whole rows where the inside hasn't begun, and strips down the straight sides; one draw.
void RingRounded(Canvas &canvas, const Rect2 &rect, float radius, float width, const Color &colour) {
    if (rect.w <= 0.0f || rect.h <= 0.0f || width <= 0.0f || colour.a <= 0.0f) {
        return;
    }
    radius = std::clamp(radius, 0.0f, std::min(rect.w, rect.h) / 2.0f);
    width = std::min(width, std::min(rect.w, rect.h) / 2.0f);
    const float inner = std::max(radius - width, 0.0f);
    const float band = std::max(radius, width + inner); // the rows from the top (and the bottom) where either edge rounds
    const Corners fill = Corners::Vertical(colour, colour);
    std::vector<Canvas::ShadedRect> pieces;
    const auto piece = [&](float x, float y, float w, float h) {
        if (w > 0.0f && h > 0.0f) {
            pieces.push_back({{x, y, w, h}, fill});
        }
    };
    const auto rows = [&](float y, float height, float outer_inset, std::optional<float> inner_inset) {
        for (const float at : {rect.y + y, rect.Bottom() - y - height}) {
            if (!inner_inset) {
                piece(rect.x + outer_inset, at, rect.w - 2.0f * outer_inset, height);
            } else {
                const float side = width + *inner_inset - outer_inset;
                piece(rect.x + outer_inset, at, side, height);
                piece(rect.Right() - outer_inset - side, at, side, height);
            }
        }
    };
    for (float y = 0.0f; y < band && y < rect.h / 2.0f; y += kCardRow) {
        const float height = std::min({kCardRow, band - y, rect.h / 2.0f - y});
        const float outer_inset = y < radius ? RoundInset(radius, y, height) : 0.0f;
        const std::optional<float> inner_inset = y < width ? std::nullopt : std::optional{y - width < inner ? RoundInset(inner, y - width, height) : 0.0f};
        rows(y, height, outer_inset, inner_inset);
    }
    if (rect.h > 2.0f * band) {
        piece(rect.x, rect.y + band, width, rect.h - 2.0f * band);
        piece(rect.Right() - width, rect.y + band, width, rect.h - 2.0f * band);
    }
    canvas.DrawRectsShaded(pieces);
}

} // namespace

void StyleBoxCard::Draw(Canvas &canvas, const Rect2 &rect, const Color &modulate) const {
    // The border and the rim as rings, the fill only inside them: nothing of them shows through a fill that lets the screen through.
    float inset = 0.0f;
    if (border > 0.0f) {
        RingRounded(canvas, rect, radius, border, border_color * modulate);
        inset = border;
    }
    const Rect2 within = {rect.x + inset, rect.y + inset, rect.w - 2.0f * inset, rect.h - 2.0f * inset};
    float       rim_width = 0.0f;
    if ((rim * modulate).a > 0.0f) {
        rim_width = 1.0f;
        RingRounded(canvas, within, std::max(radius - inset, 0.0f), rim_width, rim * modulate);
    }
    const float total = inset + rim_width;
    FillRounded(canvas, {rect.x + total, rect.y + total, rect.w - 2.0f * total, rect.h - 2.0f * total}, std::max(radius - total, 0.0f), top * modulate,
                bottom * modulate);
}

void StyleBoxFlat::Draw(Canvas &canvas, const Rect2 &rect, const Color &modulate) const {
    const Color fill = background * modulate;
    const Color edge = border_color * modulate;
    if (fill.a > 0.0f) {
        canvas.DrawRect({rect.x + border.left, rect.y + border.top, rect.w - border.left - border.right, rect.h - border.top - border.bottom}, fill);
    }
    if (edge.a <= 0.0f) {
        return;
    }
    if (border.top > 0.0f) {
        canvas.DrawRect({rect.x, rect.y, rect.w, border.top}, edge);
    }
    if (border.bottom > 0.0f) {
        canvas.DrawRect({rect.x, rect.Bottom() - border.bottom, rect.w, border.bottom}, edge);
    }
    if (border.left > 0.0f) {
        canvas.DrawRect({rect.x, rect.y + border.top, border.left, rect.h - border.top - border.bottom}, edge);
    }
    if (border.right > 0.0f) {
        canvas.DrawRect({rect.Right() - border.right, rect.y + border.top, border.right, rect.h - border.top - border.bottom}, edge);
    }
}

void StyleBoxTexture::Draw(Canvas &canvas, const Rect2 &rect, const Color &modulate) const {
    if (!texture) {
        return;
    }
    const Rect2 source = region.w > 0.0f && region.h > 0.0f ? region : Rect2{0.0f, 0.0f, texture.size.x, texture.size.y};
    const Color color = tint * modulate;
    if (patch == Margins{}) {
        canvas.DrawTexture(texture, rect, source, color);
        return;
    }
    // Three columns and three rows, in the picture and on the screen: the corners as painted, the edges and middle stretched.
    const float src_x[4] = {source.x, source.x + patch.left, source.Right() - patch.right, source.Right()};
    const float src_y[4] = {source.y, source.y + patch.top, source.Bottom() - patch.bottom, source.Bottom()};
    const float dst_x[4] = {rect.x, rect.x + patch.left, rect.Right() - patch.right, rect.Right()};
    const float dst_y[4] = {rect.y, rect.y + patch.top, rect.Bottom() - patch.bottom, rect.Bottom()};
    for (int row = 0; row < 3; row++) {
        for (int column = 0; column < 3; column++) {
            if (row == 1 && column == 1 && !draw_center) {
                continue;
            }
            const Rect2 dst{dst_x[column], dst_y[row], dst_x[column + 1] - dst_x[column], dst_y[row + 1] - dst_y[row]};
            const Rect2 src{src_x[column], src_y[row], src_x[column + 1] - src_x[column], src_y[row + 1] - src_y[row]};
            if (dst.w > 0.0f && dst.h > 0.0f && src.w > 0.0f && src.h > 0.0f) {
                canvas.DrawTexture(texture, dst, src, color);
            }
        }
    }
}

void Theme::SetColor(std::string_view type, std::string_view name, const Color &color) {
    m_colors[Key(type, name)] = color;
}

void Theme::SetConstant(std::string_view type, std::string_view name, float value) {
    m_constants[Key(type, name)] = value;
}

void Theme::SetFont(std::string_view type, std::string_view name, std::shared_ptr<const Font> font) {
    m_fonts[Key(type, name)] = std::move(font);
}

void Theme::SetFontSize(std::string_view type, std::string_view name, float size) {
    m_font_sizes[Key(type, name)] = size;
}

void Theme::SetStyleBox(std::string_view type, std::string_view name, std::shared_ptr<const StyleBox> box) {
    m_boxes[Key(type, name)] = std::move(box);
}

void Theme::SetSound(std::string_view type, std::string_view name, std::string_view sound) {
    m_sounds[Key(type, name)] = std::string(sound);
}

std::optional<Color> Theme::GetColor(std::string_view type, std::string_view name) const {
    const std::string key = Key(type, name);
    return Lookup<std::optional<Color>>(this, [&](const Theme &theme) -> std::optional<Color> {
        const auto found = theme.m_colors.find(key);
        return found != theme.m_colors.end() ? std::optional(found->second) : std::nullopt;
    });
}

std::optional<float> Theme::GetConstant(std::string_view type, std::string_view name) const {
    const std::string key = Key(type, name);
    return Lookup<std::optional<float>>(this, [&](const Theme &theme) -> std::optional<float> {
        const auto found = theme.m_constants.find(key);
        return found != theme.m_constants.end() ? std::optional(found->second) : std::nullopt;
    });
}

std::shared_ptr<const Font> Theme::GetFont(std::string_view type, std::string_view name) const {
    const std::string key = Key(type, name);
    return Lookup<std::shared_ptr<const Font>>(this, [&](const Theme &theme) -> std::shared_ptr<const Font> {
        const auto found = theme.m_fonts.find(key);
        return found != theme.m_fonts.end() ? found->second : nullptr;
    });
}

std::optional<float> Theme::GetFontSize(std::string_view type, std::string_view name) const {
    const std::string key = Key(type, name);
    return Lookup<std::optional<float>>(this, [&](const Theme &theme) -> std::optional<float> {
        const auto found = theme.m_font_sizes.find(key);
        return found != theme.m_font_sizes.end() ? std::optional(found->second) : std::nullopt;
    });
}

std::shared_ptr<const StyleBox> Theme::GetStyleBox(std::string_view type, std::string_view name) const {
    const std::string key = Key(type, name);
    return Lookup<std::shared_ptr<const StyleBox>>(this, [&](const Theme &theme) -> std::shared_ptr<const StyleBox> {
        const auto found = theme.m_boxes.find(key);
        return found != theme.m_boxes.end() ? found->second : nullptr;
    });
}

std::optional<std::string> Theme::GetSound(std::string_view type, std::string_view name) const {
    const std::string key = Key(type, name);
    return Lookup<std::optional<std::string>>(this, [&](const Theme &theme) -> std::optional<std::string> {
        const auto found = theme.m_sounds.find(key);
        return found != theme.m_sounds.end() ? std::optional(found->second) : std::nullopt;
    });
}

const std::shared_ptr<const Theme> &DefaultTheme() {
    return DefaultThemeSlot();
}

void SetDefaultTheme(std::shared_ptr<const Theme> theme) {
    DefaultThemeSlot() = theme ? std::move(theme) : std::make_shared<Theme>();
}

} // namespace dc::ui::node
