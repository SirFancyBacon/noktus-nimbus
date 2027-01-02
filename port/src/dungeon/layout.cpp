#include "dungeon/layout.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <ranges>
#include <utility>
#include <vector>

namespace dc::dungeon {

namespace {

std::vector<std::pair<std::string, Layout>> g_layouts;  // in the order asked: the last wins
std::map<std::string, Modifiers, std::less<>> g_modifiers; // by pack

// count more by percent, rounded to the nearest (a half up).
int More(int count, int percent) {
    return static_cast<int>(std::floor(static_cast<double>(count) * (100.0 + percent) / 100.0 + 0.5));
}

} // namespace

void SetLayout(const std::string &owner, std::optional<Layout> layout) {
    std::erase_if(g_layouts, [&owner](const auto &entry) { return entry.first == owner; });
    if (layout) {
        g_layouts.emplace_back(owner, *layout);
    }
}

std::optional<Layout> CurrentLayout() {
    if (g_layouts.empty()) {
        return std::nullopt;
    }
    return g_layouts.back().second;
}

void SetModifiers(const std::string &owner, Modifiers modifiers) {
    if (modifiers.rooms == 0 && modifiers.monsters == 0 && modifiers.boxes == 0) {
        g_modifiers.erase(owner);
    } else {
        g_modifiers[owner] = modifiers;
    }
}

Modifiers TotalModifiers() {
    Modifiers total;
    for (const Modifiers &each : std::views::values(g_modifiers)) {
        total.rooms += each.rooms;
        total.monsters += each.monsters;
        total.boxes += each.boxes;
    }
    total.rooms = std::clamp(total.rooms, 0, 300);
    total.monsters = std::clamp(total.monsters, 0, 300);
    total.boxes = std::clamp(total.boxes, -100, 300);
    return total;
}

void ForgetRequestsOf(std::string_view owner) {
    std::erase_if(g_layouts, [owner](const auto &entry) { return entry.first == owner; });
    if (const auto found = g_modifiers.find(owner); found != g_modifiers.end()) {
        g_modifiers.erase(found);
    }
}

void ForgetAllRequests() {
    g_layouts.clear();
    g_modifiers.clear();
}

FloorShape ShapeForFloor(int game_rooms) {
    FloorShape shape{.rooms = game_rooms};
    if (const std::optional<Layout> layout = CurrentLayout()) {
        shape = {.rooms = layout->rooms, .area = layout->area, .least_side = layout->least_side, .side_span = layout->most_side - layout->least_side + 1};
    }
    if (const int more = TotalModifiers().rooms; more != 0) {
        shape.rooms = std::min(More(shape.rooms, more), kMostRooms);
    }
    return shape;
}

int MonstersForFloor(int game_count) {
    const int more = TotalModifiers().monsters;
    return more == 0 ? game_count : std::min(More(game_count, more), kMostMonsters);
}

int BoxesForFloor(int game_count, bool keep_two, int room) {
    const int more = TotalModifiers().boxes;
    if (more == 0) {
        return game_count;
    }
    const int most = std::clamp(room, 0, kMostBoxes);
    return std::clamp(More(game_count, more), std::min(keep_two ? 2 : 0, most), most);
}

} // namespace dc::dungeon
