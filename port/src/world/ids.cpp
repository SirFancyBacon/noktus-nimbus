#include "world/ids.hpp"

#include <array>
#include <cstdint>
#include <format>
#include <stdexcept>
#include <string>
#include <utility>

namespace dc::world {

namespace {

using Json = platform::native_config::Json;

constexpr std::array<std::string_view, kDungeons> kDungeonIds = {
    "vanilla:divine_beast_cave",
    "vanilla:wise_owl_forest",
    "vanilla:shipwreck",
    "vanilla:sun_and_moon_temple",
    "vanilla:moon_sea",
    "vanilla:gallery_of_time",
    "vanilla:demon_shaft",
};

constexpr std::array<std::string_view, kTowns> kTownIds = {
    "vanilla:norune",
    "vanilla:matataki",
    "vanilla:queens",
    "vanilla:muska_lacka",
    "vanilla:yellow_drops",
    "vanilla:dark_heaven_castle",
};

constexpr std::string_view kVanilla = "vanilla:";

// A place's number by its ID or bare name, or by the number itself, below limit.
template <std::size_t N>
int Named(const Json &value, const std::array<std::string_view, N> &ids, std::string_view what, std::string_view where, int limit) {
    int number = -1;
    if (value.is_string()) {
        const std::string &name = value.get_ref<const std::string &>();
        for (std::size_t index = 0; index < ids.size(); index++) {
            if (name == ids[index] || name == ids[index].substr(kVanilla.size())) {
                number = static_cast<int>(index);
            }
        }
        if (number < 0 || number >= limit) {
            throw std::runtime_error(std::format("{}: {} is no {} this document takes", where, name, what));
        }
        return number;
    }
    if (value.is_number_integer() && std::in_range<int>(value.get<std::int64_t>())) {
        number = value.get<int>();
    }
    if (number < 0 || number >= limit) {
        throw std::runtime_error(std::format("{}: {} is no {} this document takes", where, value.dump(), what));
    }
    return number;
}

} // namespace

std::string_view DungeonId(int dungeon) {
    return dungeon >= 0 && dungeon < kDungeons ? kDungeonIds[static_cast<std::size_t>(dungeon)] : std::string_view{};
}

std::string_view TownId(int town) {
    return town >= 0 && town < kTowns ? kTownIds[static_cast<std::size_t>(town)] : std::string_view{};
}

int Dungeon(const Json &value, std::string_view where, int limit) {
    return Named(value, kDungeonIds, "dungeon", where, limit);
}

int Town(const Json &value, std::string_view where, int limit) {
    return Named(value, kTownIds, "town", where, limit);
}

} // namespace dc::world
