#include "georama/hooks.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <print>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "platform/mod_report.hpp"
#include "script/bridges.hpp"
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

constexpr std::array<std::string_view, 6> kKinds = {"building", "road", "river", "bridge", "lake", "on_river"};
constexpr int kKindBridge = 3;
constexpr int kKindOnRiver = 5;

hooks::Declaration PartAllowedDeclared() {
    return {
        .id = "vanilla:georama.part_allowed",
        .kind = hooks::Kind::Value,
        .input = {{.name = "town", .type = "town"},
                  {.name = "part", .type = "georama_part"},
                  {.name = "kind", .type = "part_kind"},
                  {.name = "x", .type = "number"},
                  {.name = "z", .type = "number"},
                  {.name = "rotation", .type = "number"},
                  {.name = "allowed", .type = "number"}},
        .output = {{.name = "allowed", .type = "number"}},
        .summary = "Whether a part may stand at a place in the Georama where the game's checks of the place found it may (the edit "
                   "cursor's preview, once a frame, and as the player sets it down): the town, the part (0 to 23) and its kind, where "
                   "(x, z) and its turn. allowed 1; 0 refuses it, and nothing allows what the game refuses. Not asked for a bridge, a "
                   "part on the river or a part picked up to move.",
    };
}

std::vector<hooks::FieldAccess<PartAllowedAsk>> PartAllowedFields() {
    hooks::FieldAccess<PartAllowedAsk> town{
        .field = {.name = "town", .type = "town"}
    };
    town.text = [](const PartAllowedAsk &ask) {
        const std::string_view id = world::TownId(ask.town);
        return id.empty() ? std::string("none") : std::string(id);
    };
    hooks::FieldAccess<PartAllowedAsk> kind{
        .field = {.name = "kind", .type = "part_kind"}
    };
    kind.text = [](const PartAllowedAsk &ask) {
        return std::string(ask.kind >= 0 && ask.kind < static_cast<int>(kKinds.size()) ? kKinds[static_cast<std::size_t>(ask.kind)] : "building");
    };
    // The kinds asked: never a bridge or a part on the river.
    kind.fits = hooks::OneOf({"building", "road", "river", "lake"});
    hooks::FieldAccess<PartAllowedAsk> allowed = hooks::NumberField("allowed", &PartAllowedAsk::allowed);
    allowed.set = [](PartAllowedAsk &ask, double value) { ask.allowed = value >= 0.5 ? 1 : 0; };
    return {std::move(town),
            hooks::WholeNumberField("part", "georama_part", &PartAllowedAsk::part, 0, kMostPart),
            std::move(kind),
            hooks::NumberField("x", &PartAllowedAsk::x),
            hooks::NumberField("z", &PartAllowedAsk::z),
            hooks::NumberField("rotation", &PartAllowedAsk::rotation),
            std::move(allowed)};
}

hooks::Point<PartAllowedAsk> g_part_allowed(PartAllowedDeclared(), PartAllowedFields());

// The preview's answers this frame (it asks twice in one), by what was asked.
struct Answer {
    PartAllowedAsk ask;
    bool           allowed = true;
};
std::array<Answer, 4> g_answers = {};
std::size_t           g_answer_count = 0;
std::int64_t          g_answers_frame = -1;

bool SameAsk(const PartAllowedAsk &a, const PartAllowedAsk &b) {
    return a.town == b.town && a.part == b.part && a.kind == b.kind && a.x == b.x && a.z == b.z && a.rotation == b.rotation;
}

// The player's placement in progress (PlayerPlacing): its town and part, until it's asked once; once let through, what the after
// handlers hear.
std::optional<PartPlace> g_placing;
std::optional<PartPlace> g_let_through;
// Where part_allowed is asked: in the player's placement of a part (not one picked up to move), or the cursor's preview of one
// (its frame, for the answers it keeps); otherwise not.
enum class Asking { No, Placing, Preview };
Asking       g_asking = Asking::No;
std::int64_t g_preview_frame = -1;

} // namespace

hooks::Event<PartPlace> &PlaceHook() {
    return g_place;
}

PlayerPlacing::PlayerPlacing(int town, int part, bool moved) {
    g_placing = PartPlace{.town = town, .part = part, .moved = moved};
    g_let_through.reset();
    previous_ = static_cast<int>(std::exchange(g_asking, moved ? Asking::No : Asking::Placing));
}

PlayerPlacing::~PlayerPlacing() {
    g_placing.reset();
    g_let_through.reset();
    g_asking = static_cast<Asking>(previous_);
}

CursorPreview::CursorPreview(std::int64_t frame, bool moving) {
    previous_ = static_cast<int>(std::exchange(g_asking, moving ? Asking::No : Asking::Preview));
    g_preview_frame = frame;
}

CursorPreview::~CursorPreview() {
    g_asking = static_cast<Asking>(previous_);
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

hooks::Point<PartAllowedAsk> &PartAllowedHook() {
    return g_part_allowed;
}

bool PartAllowed(int town, int part, int kind, float x, float z, int rotation) {
    if (g_asking == Asking::No || kind == kKindBridge || kind == kKindOnRiver || !g_part_allowed.Active()) {
        return true;
    }
    const PartAllowedAsk ask{.town = town, .part = part, .kind = kind, .x = x, .z = z, .rotation = rotation};
    // The preview asks twice a frame: the second shares the first's answer. A placement asks afresh.
    const bool preview = g_asking == Asking::Preview;
    if (preview) {
        if (g_answers_frame != g_preview_frame) {
            g_answers_frame = g_preview_frame;
            g_answer_count = 0;
        }
        for (std::size_t i = 0; i < g_answer_count; i++) {
            if (SameAsk(g_answers[i].ask, ask)) {
                return g_answers[i].allowed;
            }
        }
    }
    PartAllowedAsk told = ask;
    g_part_allowed.Run(told);
    // Only a refusal comes back: nothing allows what the game refuses, as it's asked only where its checks passed.
    const bool allowed = told.allowed != 0;
    if (preview && g_answer_count < g_answers.size()) {
        g_answers[g_answer_count++] = {.ask = ask, .allowed = allowed};
    }
    return allowed;
}

void PartWasPlaced() {
    if (std::optional<PartPlace> placed = std::exchange(g_let_through, std::nullopt)) {
        g_place.RunAfter(*placed);
    }
}

namespace {

// The requests as last checked, and their town; -1 when forgotten.
int g_requests_town = -1;
int g_requests[24] = {};

} // namespace

void ForgetRequests() {
    g_requests_town = -1;
}

void RequestsChecked(int town, const int (&requests)[24]) {
    if (g_requests_town == town && script::Listens(script::Event::RequestChanged)) {
        for (int part = 0; part < 24; part++) {
            if ((requests[part] != 0) != (g_requests[part] != 0)) {
                script::PostRequestChanged(town, part, requests[part] != 0);
            }
        }
    }
    g_requests_town = town;
    std::ranges::copy(requests, g_requests);
}

} // namespace dc::georama
