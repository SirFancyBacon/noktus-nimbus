#pragma once

/**
 * @file
 * A motion's, weights' or bind pose's records as CreateAnimeDataEX builds the game's key lists and bind matrices from them (route C, C5):
 * each channel's frame, target, type and key count, its keys' eight words each in order; a bind pose's matrices' words. Read from their
 * standard glTF (data/standard_motions.hpp) since data layout 6, motion_records.bin's before.
 */

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace dc::data::motion_records {

struct Records {
    std::string                               alias;
    bool                                      bind = false;
    std::vector<std::array<std::uint32_t, 4>> channels; /**< frame, target, type, key count */
    std::vector<std::array<std::uint32_t, 8>> keys;     /**< Every channel's keys, in order: Mot_Key's words. */
    std::vector<std::uint32_t>                matrices; /**< A bind pose's: sixteen words a matrix. */
};

/** Where records differ from the file the game would read (`size` bytes at `bytes`), as CreateAnimeDataEX reads it: or nothing. */
std::string Differ(const Records &records, const void *bytes, std::size_t size);

} // namespace dc::data::motion_records
