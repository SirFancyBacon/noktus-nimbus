// nlohmann/json before the game headers, whose one-letter macros it cannot stand.
#include "world/wind.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <format>
#include <map>
#include <optional>
#include <print>
#include <random>
#include <stdexcept>
#include <string>
#include <utility>

#include "app/gameloop.hpp"
#include "dun/gameloop.hpp"
#include "edit.hpp"
#include "editloop.hpp"
#include "editmapscript.hpp"
#include "character.hpp"
#include "main.hpp"
#include "platform/native_config.hpp"
#include "render/noktus_host.hpp"
#include "game/wind.hpp"
#include "world/ids.hpp"

namespace dc::world::wind {

using Json = nlohmann::json;
namespace native_config = platform::native_config;

namespace {

constexpr const char         *kPath = "visuals/wind.json";
constexpr native_config::Kind kKind{.name = "wind"};
constexpr float               kMostStrength = 4.0f;
constexpr float               kMostSpeed = 4.0f;

std::array<Tuning, kTowns>    g_towns{};
std::array<Tuning, kDungeons> g_dungeons{};

float Bounded(const Json &row, const char *key, float fallback, float low, float high, std::string_view where) {
    const auto found = row.find(key);
    if (found == row.end()) {
        return fallback;
    }
    const float value = native_config::Float(*found);
    if (value < low || value > high) {
        throw std::runtime_error(std::format("{} {} must be from {} to {}", where, key, low, high));
    }
    return value;
}

std::array<float, 3> Direction(const Json &row, std::string_view where) {
    const auto found = row.find("direction");
    if (found == row.end()) {
        return Tuning{}.direction;
    }
    if (!found->is_array() || found->size() != 3) {
        throw std::runtime_error(std::format("{} direction must be three numbers, x, y and z", where));
    }
    const std::array<float, 3> direction = {native_config::Float((*found)[0]), native_config::Float((*found)[1]), native_config::Float((*found)[2])};
    if (direction[0] * direction[0] + direction[1] * direction[1] + direction[2] * direction[2] < 1e-8f) {
        throw std::runtime_error(std::format("{} direction must point somewhere", where));
    }
    return direction;
}

// The dungeons' own gust, which the game hasn't: walked as CWind::Step walks a town's, a tenth of its range at most a tick, on numbers of our own.
float DungeonGust() {
    static std::minstd_rand engine(20011214);
    static float            gust = 0.5f;
    static std::int64_t     walked = -1;
    const std::int64_t      tick = app::GameFrameCount();
    if (tick != walked) {
        walked = tick;
        gust = std::clamp(gust + 0.2f * (std::uniform_real_distribution<float>(0.0f, 1.0f)(engine) - 0.5f), 0.0f, 1.0f);
    }
    return gust;
}

// DC_SHELTER_DUMP=<file>: once a second, the shelter 30 m round the anchor at its height, a greyscale PGM (white open, black covered), north up.
void DumpShelter(const float *anchor, const std::array<float, 3> &toward) {
    static const char  *path = std::getenv("DC_SHELTER_DUMP");
    static std::int64_t dumped = -60;
    const std::int64_t  tick = app::GameFrameCount();
    if (path == nullptr || path[0] == '\0' || tick - dumped < 60) {
        return;
    }
    dumped = tick;
    constexpr int   kSide = 120;
    constexpr float kStep = 5.0f; // half a metre in the game's units
    std::string     pixels;
    pixels.reserve(kSide * kSide);
    for (int row = 0; row < kSide; row++) {
        for (int column = 0; column < kSide; column++) {
            const float x = anchor[0] + (static_cast<float>(column) - kSide / 2.0f) * kStep;
            const float z = anchor[2] + (static_cast<float>(row) - kSide / 2.0f) * kStep;
            const float open = render::NoktusShelter({x, anchor[1], z}, toward);
            pixels.push_back(static_cast<char>(row == kSide / 2 && column == kSide / 2 ? 128 : std::lround(std::clamp(open, 0.0f, 1.0f) * 255.0f)));
        }
    }
    std::FILE *file = std::fopen(path, "wb");
    if (file != nullptr) {
        std::print(file, "P5\n{} {}\n255\n", kSide, kSide);
        std::fwrite(pixels.data(), 1, pixels.size(), file);
        std::fclose(file);
    }
}

float ShelterAt(const float *anchor, const std::array<float, 3> &toward) {
    DumpShelter(anchor, toward);
    return render::NoktusShelter({anchor[0], anchor[1], anchor[2]}, toward);
}

// The way a town's wind blows before the stick turns it (the town loop's): the event's while one gives its own, else the map's. A wall's lee
// falls by it, not by where the player runs.
std::array<float, 3> TownBlowing() {
    const float *wind = game::EdEventInfo.wind[3] > 0.0f ? game::EdEventInfo.wind : (game::EditMapInfo != nullptr ? game::EditMapInfo->wind : nullptr);
    return wind != nullptr ? std::array<float, 3>{wind[0], wind[1], wind[2]} : std::array<float, 3>{};
}

// DC_WIND_TRACE=1: once a second, the wind the first cloth asking that tick took.
void Trace(std::string_view place, float speed, float gust, float shelter, const float *out) {
    static const bool         on = [] {
        const char *value = std::getenv("DC_WIND_TRACE");
        return value != nullptr && value[0] != '\0' && value[0] != '0';
    }();
    static std::int64_t       traced = -60;
    const std::int64_t        tick = app::GameFrameCount();
    if (!on || tick - traced < 60) {
        return;
    }
    traced = tick;
    std::println(stderr, "wind {} speed {:.3f} gust {:.3f} shelter {:.3f} push {:.4f} {:.4f} {:.4f}", place, speed, gust, shelter, out[0], out[1], out[2]);
}

// Noktus's gust at the anchor (render::NoktusGust), where the grass there takes it, as the game's own gust (a walk from still to full): its mean
// at a half, spread about as widely as the walk, at most full. The cloth and the grass sway in the same gusts. Nothing without Noktus, or where
// the scene blows no wind of its own (the game's gust then).
std::optional<float> FieldGust(const float *anchor) {
    const SceneBlow blow = SceneWind();
    if (blow.mean[0] == 0.0f && blow.mean[1] == 0.0f && blow.mean[2] == 0.0f) {
        return std::nullopt;
    }
    const std::optional<float> share = render::NoktusGust({anchor[0], anchor[1], anchor[2]}, blow.mean, blow.gustiness);
    return share ? std::optional<float>(std::clamp(0.5f + 0.8f * (*share - 1.0f), 0.0f, 1.0f)) : std::nullopt;
}

} // namespace

void Load() {
    std::array<Tuning, kTowns>    towns{};
    std::array<Tuning, kDungeons> dungeons{};
    native_config::Read(kPath, kKind, [&](const Json &document) {
        std::array<Tuning, kTowns>    read_towns{};
        std::array<Tuning, kDungeons> read_dungeons{};
        std::array<bool, kTowns>      town_seen{};
        std::array<bool, kDungeons>   dungeon_seen{};
        if (const auto found = document.find("towns"); found != document.end()) {
            for (const Json &row : native_config::Array(document, "towns")) {
                const int         town = world::Town(native_config::At(row, "town"), "town");
                const std::string where(TownId(town));
                if (std::exchange(town_seen[static_cast<std::size_t>(town)], true)) {
                    throw std::runtime_error(std::format("{} is listed twice", where));
                }
                Tuning &tuning = read_towns[static_cast<std::size_t>(town)];
                tuning.strength = Bounded(row, "strength", 1.0f, 0.0f, kMostStrength, where);
                tuning.gusts = Bounded(row, "gusts", 1.0f, 0.0f, 1.0f, where);
                native_config::NoteUnknown(row, {"town", "strength", "gusts"}, "towns.");
            }
        }
        if (const auto found = document.find("dungeons"); found != document.end()) {
            for (const Json &row : native_config::Array(document, "dungeons")) {
                const int         dungeon = world::Dungeon(native_config::At(row, "dungeon"), "dungeon");
                const std::string where(DungeonId(dungeon));
                if (std::exchange(dungeon_seen[static_cast<std::size_t>(dungeon)], true)) {
                    throw std::runtime_error(std::format("{} is listed twice", where));
                }
                Tuning &tuning = read_dungeons[static_cast<std::size_t>(dungeon)];
                tuning.speed = Bounded(row, "speed", 0.0f, 0.0f, kMostSpeed, where);
                tuning.direction = Direction(row, where);
                tuning.gusts = Bounded(row, "gusts", 1.0f, 0.0f, 1.0f, where);
                native_config::NoteUnknown(row, {"dungeon", "speed", "direction", "gusts"}, "dungeons.");
            }
        }
        native_config::NoteUnknown(document, {"schema_version", "kind", "towns", "dungeons"});
        towns = read_towns;
        dungeons = read_dungeons;
    });
    g_towns = towns;
    g_dungeons = dungeons;
}

const Tuning &Town(int town) {
    static const Tuning game;
    return town >= 0 && town < kTowns ? g_towns[static_cast<std::size_t>(town)] : game;
}

const Tuning &Dungeon(int dungeon) {
    static const Tuning none;
    return dungeon >= 0 && dungeon < kDungeons ? g_dungeons[static_cast<std::size_t>(dungeon)] : none;
}

std::array<float, 3> Push(const std::array<float, 3> &direction, float speed, float gust, float gusts, float strength, float shelter) {
    const float length = std::sqrt(direction[0] * direction[0] + direction[1] * direction[1] + direction[2] * direction[2]);
    if (!(length > 1e-6f) || !std::isfinite(length)) {
        return {};
    }
    const float share = 1.0f - gusts + gusts * std::clamp(gust, 0.0f, 1.0f);
    const float open = kLeastShare + (1.0f - kLeastShare) * std::clamp(shelter, 0.0f, 1.0f);
    const float scale = speed * strength * share * open / length;
    return {direction[0] * scale, direction[1] * scale, direction[2] * scale};
}

void ClothPush(const void *game_wind, const float *anchor, float *out) {
    out[0] = out[1] = out[2] = out[3] = 0.0f;
    if (game_wind == &game::EdWind) {
        // A town's or a scene's, which the town loop sets each tick from the map and the events, turned by the stick: a town's tuned.
        const game::CWind &wind = game::EdWind;
        const bool         town = game::mode == game::GAME_MODE_EDIT && game::NowEditMap >= 0 && game::NowEditMap < kTowns;
        const Tuning       tuning = town ? Town(game::NowEditMap) : Tuning{};
        const float        shelter = ShelterAt(anchor, TownBlowing());
        const float        gust = FieldGust(anchor).value_or(wind.gust);
        const auto push = Push({wind.dir[0], wind.dir[1], wind.dir[2]}, wind.velocity, gust, tuning.gusts, tuning.strength, shelter);
        std::copy(push.begin(), push.end(), out);
        Trace(town ? TownId(game::NowEditMap) : "scene", wind.velocity * tuning.strength, gust, shelter, out);
    } else if (game_wind != nullptr) {
        // The title's, the opening's: scenes of their own, as the game blows them.
        static_cast<game::CWind *>(const_cast<void *>(game_wind))->GetWindNoise(out);
        out[3] = 0.0f;
    } else if (game::mode == game::GAME_MODE_DUNGEON) {
        const Tuning &tuning = Dungeon(game::selectMapNo);
        if (tuning.speed > 0.0f) {
            const std::optional<float> field = FieldGust(anchor);
            const float                gust = field ? *field : DungeonGust();
            const float shelter = ShelterAt(anchor, tuning.direction);
            const auto  push = Push(tuning.direction, tuning.speed, gust, tuning.gusts, 1.0f, shelter);
            std::copy(push.begin(), push.end(), out);
            Trace(DungeonId(game::selectMapNo), tuning.speed, gust, shelter, out);
        }
    }
}

SceneBlow SceneWind() {
    // The mean wind, steady (gusts 0): Noktus sweeps gusts of its own across it, as gusty as the place's tuning says.
    if (game::mode == game::GAME_MODE_EDIT && game::NowEditMap >= 0) {
        const game::CWind &wind = game::EdWind;
        const Tuning       tuning = game::NowEditMap < kTowns ? Town(game::NowEditMap) : Tuning{};
        return {Push(TownBlowing(), wind.velocity, 1.0f, 0.0f, tuning.strength, 1.0f), tuning.gusts};
    }
    if (game::mode == game::GAME_MODE_DUNGEON) {
        const Tuning &tuning = Dungeon(game::selectMapNo);
        if (tuning.speed > 0.0f) {
            return {Push(tuning.direction, tuning.speed, 1.0f, 0.0f, 1.0f, 1.0f), tuning.gusts};
        }
    }
    return {};
}

// Where the player stands, while they walk a town or a dungeon floor: not in Georama, whose view takes in the town (the grass round its camera thins
// to cards there).
std::optional<std::array<float, 3>> Player() {
    float place[4] = {};
    if (game::mode == game::GAME_MODE_EDIT && game::NowEditMap >= 0 && game::Chara != nullptr) {
        const int town_mode = game::GameMode;
        if (town_mode == game::ED_MODE_GEORAMA || town_mode == game::ED_MODE_GEORAMA_MENU_INIT || town_mode == game::ED_MODE_GEORAMA_MENU ||
            town_mode == game::ED_MODE_RETURN_MENU_GEORAMA) {
            return std::nullopt;
        }
        game::Chara->GetPosition(place);
        return std::array<float, 3>{place[0], place[1], place[2]};
    }
    if (game::mode == game::GAME_MODE_DUNGEON) {
        game::CharaMain.GetPosition(place);
        return std::array<float, 3>{place[0], place[1], place[2]};
    }
    return std::nullopt;
}

// The owner, 2026-12-08: the plants blew on while paused.
bool Held() {
    if (game::mode == game::GAME_MODE_EDIT) {
        const int town_mode = game::GameMode;
        return game::EdPauseFlag != 0 || town_mode == game::ED_MODE_MENU_INIT || town_mode == game::ED_MODE_MENU ||
               town_mode == game::ED_MODE_RETURN_MENU_WALK || town_mode == game::ED_MODE_RETURN_MENU_GEORAMA ||
               town_mode == game::ED_MODE_GEORAMA_MENU_INIT || town_mode == game::ED_MODE_GEORAMA_MENU;
    }
    if (game::mode == game::GAME_MODE_DUNGEON) {
        // A pack's script's question or boss card holds play as the pause does (dialog/script_choice.hpp, ui/boss_caption.hpp).
        return game::gameTask == game::GAME_TASK_PAUSE || game::gameTask == game::GAME_TASK_PACK_CHOICE || game::gameTask == game::GAME_TASK_PACK_CARD ||
               game::BtGameModeFlag == game::BT_GAME_MODE_BATTLE_MENU;
    }
    return false;
}

void Publish() {
    const SceneBlow wind = SceneWind();
    render::NoktusSetWind(wind.mean, wind.gustiness, Held());
    if (const std::optional<std::array<float, 3>> player = Player()) {
        render::NoktusSetPlayer(*player);
    }
}

} // namespace dc::world::wind
