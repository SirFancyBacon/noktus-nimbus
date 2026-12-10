#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <string>
#include <vector>

#include "noktus/pack_list.hpp"

namespace dc::test {

namespace {

using noktus::packs::DefaultsSeen;
using noktus::packs::NewDefaults;
using Names = std::vector<std::string>;

const nlohmann::json kShipped = nlohmann::json::parse(
    R"({"schema_version":1,"load_order":["qol","meshes"],"defaults_seen_by_older_lists":["qol"]})");

TEST(PackList, AListWithoutARecordIsGivenTheDefaultsOlderListsHaventSeen) {
    // Saved before lists recorded what they'd seen: qol off by the player's choice stays off; meshes, new since, is turned on.
    EXPECT_EQ(NewDefaults(nlohmann::json::parse(R"({"schema_version":1,"load_order":["fishing"]})"), kShipped), Names{"meshes"});
    // A default the list names already isn't added again.
    EXPECT_EQ(NewDefaults(nlohmann::json::parse(R"({"schema_version":1,"load_order":["meshes","qol"]})"), kShipped), Names{});
}

TEST(PackList, ADefaultTheListHasSeenStaysAsThePlayerLeftIt) {
    EXPECT_EQ(NewDefaults(nlohmann::json::parse(R"({"schema_version":1,"load_order":[],"defaults_seen":["qol","meshes"]})"), kShipped),
              Names{});
    // Its record counts, not the older lists': qol unseen by this list is offered.
    EXPECT_EQ(NewDefaults(nlohmann::json::parse(R"({"schema_version":1,"load_order":[],"defaults_seen":["meshes"]})"), kShipped),
              Names{"qol"});
}

TEST(PackList, WithoutOlderListsNamedEveryDefaultCountsAsSeen) {
    const auto shipped = nlohmann::json::parse(R"({"schema_version":1,"load_order":["qol","meshes"]})");
    EXPECT_EQ(NewDefaults(nlohmann::json::parse(R"({"schema_version":1,"load_order":[]})"), shipped), Names{});
    // Nor is anything offered without the game's own list.
    EXPECT_EQ(NewDefaults(nlohmann::json::parse(R"({"schema_version":1,"load_order":[]})"), nlohmann::json()), Names{});
}

TEST(PackList, SavingRecordsEveryDefaultOffered) {
    // A list without a record: the older lists' defaults, then the game's now.
    EXPECT_EQ(DefaultsSeen(nlohmann::json::parse(R"({"schema_version":1,"load_order":[]})"), kShipped), (Names{"qol", "meshes"}));
    // A record keeps what it held, a default since dropped from the game's list among them.
    EXPECT_EQ(DefaultsSeen(nlohmann::json::parse(R"({"load_order":[],"defaults_seen":["old","qol"]})"), kShipped),
              (Names{"old", "qol", "meshes"}));
    // No list of the player's yet.
    EXPECT_EQ(DefaultsSeen(nlohmann::json::object(), kShipped), (Names{"qol", "meshes"}));
}

TEST(PackList, AMalformedRecordOffersNothingTwice) {
    // A record that isn't a list of names reads as empty: every default unseen, but those the list names aren't added again.
    EXPECT_EQ(NewDefaults(nlohmann::json::parse(R"({"load_order":["qol"],"defaults_seen":[1]})"), kShipped), Names{"meshes"});
}

} // namespace

} // namespace dc::test
