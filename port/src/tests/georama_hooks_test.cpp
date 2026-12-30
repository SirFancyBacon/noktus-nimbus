#include <gtest/gtest.h>

#include <vector>

#include "georama/hooks.hpp"

namespace dc::test {

namespace {

struct Cleared {
    ~Cleared() { georama::PlaceHook().Clear(); }
};

} // namespace

TEST(GeoramaHooks, OnlyThePlayersOwnPlacementIsAskedAndACancelKeepsItBack) {
    const Cleared cleared;
    std::vector<georama::PartPlace> before;
    std::vector<georama::PartPlace> after;
    std::vector<georama::PartPlace> cancelled;
    georama::PlaceHook().AddBefore(
        [&before](georama::PartPlace &place) {
            before.push_back(place);
            place.cancelled = place.part == 7;
        },
        0, "test");
    georama::PlaceHook().AddAfter([&after](const georama::PartPlace &place) { after.push_back(place); }, 0, "test");
    georama::PlaceHook().AddCancelled([&cancelled](const georama::PartPlace &place) { cancelled.push_back(place); }, 0, "test");

    // A town rebuilt from its save: no placement of the player's, nothing asked.
    EXPECT_TRUE(georama::PlaceGoesAhead(10.0f, 20.0f, 0, 0, 1));
    georama::PartWasPlaced();
    EXPECT_TRUE(before.empty());
    EXPECT_TRUE(after.empty());

    {
        const georama::PlayerPlacing placing(1, 3, false);
        EXPECT_TRUE(georama::PlaceGoesAhead(10.0f, 20.0f, 1, 2, 5));
        georama::PartWasPlaced();
    }
    ASSERT_EQ(before.size(), 1u);
    EXPECT_EQ(before[0].town, 1);
    EXPECT_EQ(before[0].part, 3);
    EXPECT_EQ(before[0].x, 10.0f);
    EXPECT_EQ(before[0].z, 20.0f);
    EXPECT_EQ(before[0].rotation, 1);
    EXPECT_EQ(before[0].placed, 2);
    EXPECT_EQ(before[0].stock, 5);
    ASSERT_EQ(after.size(), 1u);
    EXPECT_EQ(after[0].part, 3);

    {
        const georama::PlayerPlacing placing(1, 7, false);
        EXPECT_FALSE(georama::PlaceGoesAhead(10.0f, 20.0f, 0, 0, 1));
        georama::PartWasPlaced(); // the game doesn't set it down; were it asked, nothing is told
    }
    EXPECT_EQ(cancelled.size(), 1u);
    EXPECT_EQ(after.size(), 1u);

    // A part picked up to move: its cancel is refused, and it's set down.
    {
        const georama::PlayerPlacing placing(1, 7, true);
        EXPECT_TRUE(georama::PlaceGoesAhead(10.0f, 20.0f, 0, 0, 1));
        georama::PartWasPlaced();
    }
    EXPECT_TRUE(before.back().moved);
    EXPECT_EQ(cancelled.size(), 1u);
    ASSERT_EQ(after.size(), 2u);
    EXPECT_TRUE(after.back().moved);

    // Asked once a placement: a second ask in it (a handler's own placement) goes ahead unasked.
    {
        const georama::PlayerPlacing placing(1, 7, false);
        EXPECT_FALSE(georama::PlaceGoesAhead(10.0f, 20.0f, 0, 0, 1));
        const std::size_t asked = before.size();
        EXPECT_TRUE(georama::PlaceGoesAhead(30.0f, 40.0f, 0, 0, 1));
        EXPECT_EQ(before.size(), asked);
    }
    EXPECT_EQ(after.size(), 2u);

    // A placement the game refused before asking: nothing to tell after.
    {
        const georama::PlayerPlacing placing(1, 3, false);
        georama::PartWasPlaced();
    }
    EXPECT_EQ(after.size(), 2u);
}

} // namespace dc::test
