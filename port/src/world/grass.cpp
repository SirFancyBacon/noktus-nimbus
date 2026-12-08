// nlohmann/json before the game headers, whose one-letter macros it cannot stand.
#include "world/grass.hpp"
#include "render/path_map.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <format>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "editloop.hpp"
#include "editmapscript.hpp"
#include "main.hpp"
#include "platform/native_config.hpp"
#include "world/ids.hpp"

namespace dc::world::grass {

using Json = nlohmann::json;
namespace native_config = platform::native_config;

namespace {

constexpr const char         *kPath = "visuals/grass.json";
constexpr native_config::Kind kKind{.name = "grass"};

std::array<float, kTowns> Defaults() {
    std::array<float, kTowns> heights{};
    heights.fill(kDefaultHeight);
    return heights;
}

std::array<float, kTowns> g_heights = Defaults();

} // namespace

void Load() {
    std::array<float, kTowns> heights = Defaults();
    std::vector<std::string>  paths;
    native_config::Read(kPath, kKind, [&](const Json &document) {
        std::array<float, kTowns> read = Defaults();
        std::vector<std::string>  read_paths;
        if (document.contains("paths")) {
            for (const Json &picture : native_config::Array(document, "paths")) {
                if (!picture.is_string() || picture.get<std::string>().empty()) {
                    throw std::runtime_error("paths must be pictures' names");
                }
                if (std::ranges::contains(read_paths, picture.get<std::string>())) {
                    throw std::runtime_error(std::format("{} is listed twice", picture.get<std::string>()));
                }
                read_paths.push_back(picture.get<std::string>());
            }
        }
        std::array<bool, kTowns>  seen{};
        if (document.contains("towns")) {
            for (const Json &row : native_config::Array(document, "towns")) {
                const int         town = world::Town(native_config::At(row, "town"), "town");
                const std::string where(TownId(town));
                if (std::exchange(seen[static_cast<std::size_t>(town)], true)) {
                    throw std::runtime_error(std::format("{} is listed twice", where));
                }
                const float height = native_config::Float(native_config::At(row, "height"));
                if (height < 0.0f || height > kMostHeight) {
                    throw std::runtime_error(std::format("{} height must be from 0 to {}", where, kMostHeight));
                }
                read[static_cast<std::size_t>(town)] = height;
                native_config::NoteUnknown(row, {"town", "height"}, "towns.");
            }
        }
        native_config::NoteUnknown(document, {"schema_version", "kind", "towns", "paths"});
        heights = read;
        paths = std::move(read_paths);
    });
    g_heights = heights;
    render::SetPathPictures(std::move(paths));
}

float TownHeight(int town) {
    return town >= 0 && town < kTowns ? g_heights[static_cast<std::size_t>(town)] : 0.0f;
}

float HeightHere() {
    if (game::mode != game::GAME_MODE_EDIT) {
        return 0.0f;
    }
    // None in Georama for now (the owner, 2026-12-07: it doesn't look right from its view), nor its menus.
    const int town_mode = game::GameMode;
    if (town_mode == game::ED_MODE_GEORAMA || town_mode == game::ED_MODE_GEORAMA_MENU_INIT || town_mode == game::ED_MODE_GEORAMA_MENU ||
        town_mode == game::ED_MODE_RETURN_MENU_GEORAMA) {
        return 0.0f;
    }
    return TownHeight(game::NowEditMap);
}

} // namespace dc::world::grass
