#include "georama/hooks.hpp"

#include <algorithm>
#include <format>
#include <optional>
#include <print>
#include <string>
#include <utility>
#include <vector>

#include "platform/mod_report.hpp"
#include "world/ids.hpp"

namespace dc::georama {

namespace {

constexpr int kMostPart = 23;

hooks::Declaration PlaceDeclared() {
    return {
        .id = "vanilla:georama.place",
        .kind = hooks::Kind::Event,
        .input = {{.name = "town", .type = "town"},
                  {.name = "part", .type = "georama_part"},
                  {.name = "x", .type = "number"},
                  {.name = "z", .type = "number"},
                  {.name = "rotation", .type = "number"},
                  {.name = "placed", .type = "number"},
                  {.name = "stock", .type = "number"},
                  {.name = "moved", .type = "flag"}},
        .cancellable = true,
        .summary = "A part the player is about to set down in the Georama, once the game has found it fits and has a copy and a place "
                   "for it: the town, the part (0 to 23), where (x, z), its turn (-1 to 2 quarter turns), the copies set down before "
                   "and held, and whether it's a part picked up to move. Cancelled, it isn't set down and keeps its copy (a moved part's "
                   "cancel is refused); after handlers hear it set down. A town rebuilt from its save places its parts without asking.",
    };
}

std::vector<hooks::FieldAccess<PartPlace>> PlaceFields() {
    hooks::FieldAccess<PartPlace> town{
        .field = {.name = "town", .type = "town"}
    };
    town.text = [](const PartPlace &place) {
        const std::string_view id = world::TownId(place.town);
        return id.empty() ? std::string("none") : std::string(id);
    };
    hooks::FieldAccess<PartPlace> moved{
        .field = {.name = "moved", .type = "flag"}
    };
    moved.flag = [](const PartPlace &place) { return place.moved; };
    return {std::move(town),
            hooks::WholeNumberField("part", "georama_part", &PartPlace::part, 0, kMostPart),
            hooks::NumberField("x", &PartPlace::x),
            hooks::NumberField("z", &PartPlace::z),
            hooks::NumberField("rotation", &PartPlace::rotation),
            hooks::NumberField("placed", &PartPlace::placed),
            hooks::NumberField("stock", &PartPlace::stock),
            std::move(moved)};
}

hooks::Event<PartPlace> g_place(PlaceDeclared(), PlaceFields());

// The player's placement in progress (PlayerPlacing): its town and part, until it's asked once; once let through, what the after
// handlers hear.
std::optional<PartPlace> g_placing;
std::optional<PartPlace> g_let_through;

} // namespace

hooks::Event<PartPlace> &PlaceHook() {
    return g_place;
}

PlayerPlacing::PlayerPlacing(int town, int part, bool moved) {
    g_placing = PartPlace{.town = town, .part = part, .moved = moved};
    g_let_through.reset();
}

PlayerPlacing::~PlayerPlacing() {
    g_placing.reset();
    g_let_through.reset();
}

bool PlaceGoesAhead(float x, float z, int rotation, int placed, int stock) {
    if (!g_placing || !g_place.Active()) {
        return true;
    }
    // Asked once: a placement a handler makes from inside the hook isn't the player's.
    PartPlace place = *std::exchange(g_placing, std::nullopt);
    place.x = x;
    place.z = z;
    place.rotation = rotation;
    place.placed = placed;
    place.stock = stock;
    place.cancelled = false;
    PartPlace told = place;
    g_place.RunBefore(told);
    if (told.cancelled && place.moved) {
        // Said once, as long as the mod report holds it.
        const std::string text = std::format("{}: a cancel of a part picked up to move is refused; it's set down", g_place.Declared().id);
        const auto       &entries = platform::mod_report::Entries();
        if (std::ranges::none_of(entries, [&text](const platform::mod_report::Entry &entry) { return entry.message == text; })) {
            std::println(stderr, "hooks: {}", text);
            platform::mod_report::Add(platform::mod_report::Kind::Problem, g_place.Declared().id, text);
        }
    } else if (told.cancelled) {
        place.cancelled = true;
        g_place.RunCancelled(place);
        return false;
    }
    g_let_through = place;
    return true;
}

void PartWasPlaced() {
    if (std::optional<PartPlace> placed = std::exchange(g_let_through, std::nullopt)) {
        g_place.RunAfter(*placed);
    }
}

} // namespace dc::georama
