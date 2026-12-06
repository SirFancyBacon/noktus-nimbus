#pragma once

#include <string_view>

#include "platform/native_config.hpp"

/**
 * The IDs documents name the game's dungeons and towns by (docs/DOCUMENTS.md, "IDs"), as they name items and species:
 * `vanilla:` and the place's name. A document may also give the bare name or the game's number, which documents before
 * the IDs used, so packs made then still read.
 */
namespace dc::world {

/**
 * The dungeons, numbered as selectMapNo numbers them (dungeon.h): the Demon Shaft is 6.
 */
inline constexpr int kDungeons = 7;

/**
 * The towns, numbered as the Georama numbers them: Dark Heaven Castle, which has no ground, is 5.
 */
inline constexpr int kTowns = 6;

/**
 * A dungeon's ID by its number, as "vanilla:divine_beast_cave"; empty for a number that is no dungeon.
 */
std::string_view DungeonId(int dungeon);

/**
 * A town's ID by its number, as "vanilla:norune"; empty for a number that is no town.
 */
std::string_view TownId(int town);

/**
 * The dungeon a document names: its ID, its bare name or its number, below limit (the dungeons that document's kind holds).
 * Throws std::runtime_error, naming where, for anything else.
 */
int Dungeon(const platform::native_config::Json &value, std::string_view where, int limit = kDungeons);

/**
 * The town a document names, as Dungeon does.
 */
int Town(const platform::native_config::Json &value, std::string_view where, int limit = kTowns);

} // namespace dc::world
