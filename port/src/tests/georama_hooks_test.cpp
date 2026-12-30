#include <gtest/gtest.h>

#include <vector>

#include "georama/hooks.hpp"

namespace dc::test {

namespace {

struct Cleared {
    ~Cleared() {
        georama::PlaceHook().Clear();
        georama::PartAllowedHook().Clear();
    }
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

TEST(GeoramaHooks, APartIsRefusedOnlyWhereThePlayerPlacesItAndThePreviewAsksOnceAFrame) {
    const Cleared cleared;
    int           asked = 0;
    georama::PartAllowedHook().Add(
        [&asked](georama::PartAllowedAsk &ask) {
            asked++;
            if (ask.part == 2 && ask.x > 10.0f) {
                ask.allowed = 0;
            }
        },
        0, "test");

    // A town rebuilt from its save: never asked.
    EXPECT_TRUE(georama::PartAllowed(1, 2, 0, 12.0f, 5.0f, 0));
    EXPECT_EQ(asked, 0);

    // The preview: its two asks in a frame share an answer; the next frame asks again.
    for (int frame = 0; frame < 2; frame++) {
        for (int call = 0; call < 2; call++) {
            const georama::CursorPreview preview(frame, false);
            EXPECT_FALSE(georama::PartAllowed(1, 2, 0, 12.0f, 5.0f, 0));
            EXPECT_TRUE(georama::PartAllowed(1, 2, 0, 8.0f, 5.0f, 0));
        }
    }
    EXPECT_EQ(asked, 4) << "two places, once a frame each";

    // The placement asks afresh, every time.
    {
        const georama::PlayerPlacing placing(1, 2, false);
        EXPECT_FALSE(georama::PartAllowed(1, 2, 0, 12.0f, 5.0f, 0));
        EXPECT_FALSE(georama::PartAllowed(1, 2, 0, 12.0f, 5.0f, 0));
    }
    EXPECT_EQ(asked, 6);

    // A part picked up to move, a bridge and a part on the river: never asked.
    {
        const georama::PlayerPlacing placing(1, 2, true);
        EXPECT_TRUE(georama::PartAllowed(1, 2, 0, 12.0f, 5.0f, 0));
    }
    {
        const georama::CursorPreview preview(5, true);
        EXPECT_TRUE(georama::PartAllowed(1, 2, 0, 12.0f, 5.0f, 0));
    }
    {
        const georama::PlayerPlacing placing(1, 2, false);
        EXPECT_TRUE(georama::PartAllowed(1, 2, 3, 12.0f, 5.0f, 0));
        EXPECT_TRUE(georama::PartAllowed(1, 2, 5, 12.0f, 5.0f, 0));
    }
    EXPECT_EQ(asked, 6);

    // Nothing allows what the game refuses: a handler's 1 changes nothing, as it's asked only where the game's checks passed.
    georama::PartAllowedHook().Clear();
    georama::PartAllowedHook().Add([](georama::PartAllowedAsk &ask) { ask.allowed = 7; }, 0, "test");
    {
        const georama::PlayerPlacing placing(1, 2, false);
        EXPECT_TRUE(georama::PartAllowed(1, 2, 0, 12.0f, 5.0f, 0));
    }
}

} // namespace dc::test
