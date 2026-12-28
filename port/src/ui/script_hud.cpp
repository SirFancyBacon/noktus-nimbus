#include "ui/script_hud.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <format>
#include <map>
#include <ranges>
#include <system_error>

#include "game/menu_tree.hpp"
#include "render/passes.hpp"
#include "render/types.hpp"
#include "ui/node/game_screen.hpp"

namespace dc::ui::script_hud {

namespace {

// Where the column stands: under the dungeon's status block (its water row ends 54 below the block's top), and as high as that block's top
// at rest in a town, at the x the block's heart is drawn at.
constexpr float kColumnX = 32.0f;
constexpr float kUnderBlock = 58.0f;
constexpr float kTownTop = 22.0f;
// A bar's row and a line's, down the column (game.script_hud.json's steps); the room between a label and its gauge.
constexpr float kBarStep = 18.0f;
constexpr float kLabelGap = 6.0f;
// The small bars' frame (100 across) and the boss bar's (280), as game:hud_gauge's: the fill runs from the left cap's fourth column to the
// right cap's second, five less than the frame.
constexpr float kBarTrough = 100.0f - 5.0f;
constexpr float kBossTrough = 280.0f - 5.0f;

struct State {
    std::vector<Entry>                              entries;
    std::map<std::string, Value, std::less<>>       values;
    std::map<std::string, std::size_t, std::less<>> counts; // values held, by pack
};

State &Held() {
    static State state;
    return state;
}

auto FindEntry(std::string_view id) {
    std::vector<Entry> &entries = Held().entries;
    return std::ranges::find(entries, id, &Entry::id);
}

bool Shows(Where where, Where place) { return (static_cast<unsigned>(where) & static_cast<unsigned>(place)) != 0; }

node::Color ColorOf(const Rgb &rgb) {
    return {static_cast<float>(rgb.r) / 255.0f, static_cast<float>(rgb.g) / 255.0f, static_cast<float>(rgb.b) / 255.0f, 1.0f};
}

// A bar's fill and percentage under its values' names.
void SetGauge(node::ScreenValues &values, const std::string &under, const Bar &bar, float trough) {
    values.Set(under + "fill", std::round(static_cast<double>(trough) * std::clamp(bar.current / bar.max, 0.0, 1.0)));
    values.Set(under + "shaded", !bar.color.has_value());
    values.Set(under + "own", bar.color.has_value());
    values.Set(under + "color", bar.color ? ColorOf(*bar.color) : node::Color{});
    values.Set(under + "percent", std::format("{}%", Percent(bar)));
}

void Draw(Where place, float top, float shown) {
    if (shown <= 0.0f) {
        return;
    }
    std::vector<const Bar *>  bars;
    std::vector<const Line *> lines;
    const Bar                *boss = nullptr;
    for (const Entry &entry : Held().entries) {
        if (const Bar *bar = std::get_if<Bar>(&entry.what); bar != nullptr && Shows(bar->where, place)) {
            if (bar->boss) {
                boss = bar;
            } else {
                bars.push_back(bar);
            }
        } else if (const Line *line = std::get_if<Line>(&entry.what); line != nullptr && Shows(line->where, place)) {
            lines.push_back(line);
        }
    }

    if (!bars.empty() || !lines.empty()) {
        static node::GameScreen column("game:script_hud");
        node::ScreenValues     &values = column.Values();
        values.Set("column", node::Vec2{kColumnX, top});
        values.Set("alpha", static_cast<double>(shown));
        values.Set("bars", static_cast<double>(bars.size()));
        for (std::size_t i = 0; i < bars.size(); i++) {
            const std::string under = std::format("bars.{}.", i);
            values.Set(under + "label", bars[i]->label);
            SetGauge(values, under, *bars[i], kBarTrough);
        }
        // The gauges stand in a column of their own, after the widest label, so they line up.
        column.Update();
        float widest = 0.0f;
        for (std::size_t i = 0; i < bars.size(); i++) {
            widest = std::max(widest, column.PlaceOf(std::format("script_hud/bars/{}/bar/label", i)).w);
        }
        for (std::size_t i = 0; i < bars.size(); i++) {
            values.Set(std::format("bars.{}.gauge", i), node::Vec2{std::ceil(widest) + kLabelGap, 0.0f});
        }
        values.Set("lines_at", node::Vec2{0.0f, kBarStep * static_cast<float>(bars.size())});
        values.Set("lines", static_cast<double>(lines.size()));
        for (std::size_t i = 0; i < lines.size(); i++) {
            values.Set(std::format("lines.{}.text", i), lines[i]->text);
        }
        const render::UiAnchorScope anchor(render::UiAnchor::Side(-1, -1, true));
        game::DrawGameScreen(column);
    }

    if (boss != nullptr) {
        static node::GameScreen bar("game:boss_bar");
        node::ScreenValues     &values = bar.Values();
        values.Set("label", boss->label);
        values.Set("alpha", static_cast<double>(shown));
        SetGauge(values, "", *boss, kBossTrough);
        const render::UiAnchorScope anchor(render::UiAnchor::Side(0, 1, true));
        game::DrawGameScreen(bar);
    }
}

} // namespace

Placed SetBar(const std::string &id, Bar bar) {
    std::vector<Entry> &entries = Held().entries;
    const auto          found = FindEntry(id);
    if (found != entries.end() && !std::holds_alternative<Bar>(found->what)) {
        return Placed::OtherKind;
    }
    if (bar.boss) {
        const std::string_view boss = BossBar();
        if (!boss.empty() && boss != id) {
            return Placed::BossShown;
        }
    }
    if (found != entries.end()) {
        found->what = std::move(bar);
        return Placed::Updated;
    }
    if (entries.size() >= kMostEntries) {
        return Placed::Full;
    }
    entries.push_back({.id = id, .what = std::move(bar)});
    return Placed::Added;
}

Placed SetLine(const std::string &id, Line line) {
    std::vector<Entry> &entries = Held().entries;
    const auto          found = FindEntry(id);
    if (found != entries.end()) {
        if (!std::holds_alternative<Line>(found->what)) {
            return Placed::OtherKind;
        }
        found->what = std::move(line);
        return Placed::Updated;
    }
    if (entries.size() >= kMostEntries) {
        return Placed::Full;
    }
    entries.push_back({.id = id, .what = std::move(line)});
    return Placed::Added;
}

bool RemoveBar(std::string_view id) {
    const auto found = FindEntry(id);
    if (found == Held().entries.end() || !std::holds_alternative<Bar>(found->what)) {
        return false;
    }
    Held().entries.erase(found);
    return true;
}

bool RemoveLine(std::string_view id) {
    const auto found = FindEntry(id);
    if (found == Held().entries.end() || !std::holds_alternative<Line>(found->what)) {
        return false;
    }
    Held().entries.erase(found);
    return true;
}

const std::vector<Entry> &Entries() { return Held().entries; }

std::string_view BossBar() {
    for (const Entry &entry : Held().entries) {
        if (const Bar *bar = std::get_if<Bar>(&entry.what); bar != nullptr && bar->boss) {
            return entry.id;
        }
    }
    return {};
}

int Percent(const Bar &bar) {
    return static_cast<int>(std::lround(100.0 * std::clamp(bar.current / bar.max, 0.0, 1.0)));
}

bool SetValue(std::string_view pack, const std::string &name, Value value) {
    State     &state = Held();
    const auto found = state.values.find(name);
    if (found != state.values.end()) {
        found->second = std::move(value);
        return true;
    }
    const auto count = state.counts.find(pack);
    if (count != state.counts.end() && count->second >= kMostValues) {
        return false;
    }
    state.values.emplace(name, std::move(value));
    state.counts[std::string(pack)]++;
    return true;
}

std::size_t ValueCount(std::string_view pack) {
    const auto found = Held().counts.find(pack);
    return found != Held().counts.end() ? found->second : 0;
}

const Value *FindValue(std::string_view name) {
    const State &state = Held();
    const auto   found = state.values.find(name);
    return found != state.values.end() ? &found->second : nullptr;
}

std::string ValueText(const Value *value) {
    if (value == nullptr) {
        return {};
    }
    if (const double *number = std::get_if<double>(value)) {
        if (*number == std::floor(*number) && std::abs(*number) < 1e15) {
            return std::format("{}", static_cast<long long>(*number));
        }
        std::string text = std::format("{:.2f}", *number);
        while (text.back() == '0') {
            text.pop_back();
        }
        if (text.back() == '.') {
            text.pop_back();
        }
        return text;
    }
    if (const bool *on = std::get_if<bool>(value)) {
        return *on ? "true" : "false";
    }
    return std::get<std::string>(*value);
}

double ValueNumber(const Value *value) {
    if (value == nullptr) {
        return 0.0;
    }
    if (const double *number = std::get_if<double>(value)) {
        return *number;
    }
    if (const bool *on = std::get_if<bool>(value)) {
        return *on ? 1.0 : 0.0;
    }
    const std::string &text = std::get<std::string>(*value);
    double             number = 0.0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), number);
    return error == std::errc() && end == text.data() + text.size() && std::isfinite(number) ? number : 0.0;
}

void RemovePack(std::string_view pack) {
    State     &state = Held();
    const auto owned = [pack](std::string_view name) { return name.size() > pack.size() && name.starts_with(pack) && name[pack.size()] == ':'; };
    std::erase_if(state.entries, [&](const Entry &entry) { return owned(entry.id); });
    std::erase_if(state.values, [&](const auto &value) { return owned(value.first); });
    state.counts.erase(std::string(pack));
}

void Clear() {
    Held() = {};
}

void DrawTown() { Draw(Where::Town, kTownTop, 1.0f); }

void DrawDungeon(float top, float shown) {
    // Its fills cross the screen's top as the column slides in with the block, which isn't a reach for the window's edge (topStatusInfo's
    // own scope).
    const render::Layer2DScope layer(render::Layer2D::Ui, render::Layer2DScope::kDiffersFromRule);
    Draw(Where::Dungeon, top + kUnderBlock, std::clamp(shown, 0.0f, 1.0f));
}

} // namespace dc::ui::script_hud
