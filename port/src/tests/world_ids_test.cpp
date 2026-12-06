#include <gtest/gtest.h>

#include <stdexcept>
#include <string>

#include "world/ids.hpp"

namespace dc::test {

namespace {

using Json = platform::native_config::Json;

// A document names a dungeon or town by its ID, or, as documents before the IDs did, by its bare name or number.
TEST(WorldIds, APlaceIsNamedByItsIdItsNameOrItsNumber) {
    EXPECT_EQ(world::DungeonId(6), "vanilla:demon_shaft");
    EXPECT_EQ(world::TownId(0), "vanilla:norune");
    EXPECT_TRUE(world::DungeonId(7).empty());
    EXPECT_EQ(world::Dungeon(Json("vanilla:shipwreck"), "here"), 2);
    EXPECT_EQ(world::Dungeon(Json("shipwreck"), "here"), 2);
    EXPECT_EQ(world::Dungeon(Json(2), "here"), 2);
    EXPECT_EQ(world::Town(Json("vanilla:yellow_drops"), "here"), 4);
    EXPECT_EQ(world::Town(Json("dark_heaven_castle"), "here"), 5);
    for (int dungeon = 0; dungeon < world::kDungeons; dungeon++) {
        EXPECT_EQ(world::Dungeon(Json(std::string(world::DungeonId(dungeon))), "here"), dungeon);
    }
}

// Anything else, or a place past the ones a document's kind holds, is refused, saying where.
TEST(WorldIds, AnythingElseIsRefusedSayingWhere) {
    EXPECT_THROW(world::Dungeon(Json("vanilla:norune"), "here"), std::runtime_error);
    EXPECT_THROW(world::Dungeon(Json("mypack:deep_cave"), "here"), std::runtime_error);
    EXPECT_THROW(world::Dungeon(Json(7), "here"), std::runtime_error);
    EXPECT_THROW(world::Dungeon(Json(-1), "here"), std::runtime_error);
    EXPECT_THROW(world::Dungeon(Json(1.5), "here"), std::runtime_error);
    EXPECT_THROW(world::Dungeon(Json("vanilla:demon_shaft"), "here", 6), std::runtime_error);
    EXPECT_THROW(world::Town(Json("vanilla:dark_heaven_castle"), "here", 5), std::runtime_error);
    try {
        world::Town(Json("vanilla:brownboo"), "quest.npc");
        FAIL();
    } catch (const std::runtime_error &error) {
        EXPECT_EQ(std::string(error.what()), "quest.npc: vanilla:brownboo is no town this document takes");
    }
}

} // namespace

} // namespace dc::test
