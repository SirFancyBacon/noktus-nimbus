#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <string>
#include <vector>

#include "noktus/pack_list.hpp"

namespace dc::test {

namespace {

using noktus::packs::DefaultsSeen;
using noktus::packs::NewDefaults;
using noktus::packs::RenamedAway;
using noktus::packs::WithRenames;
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

TEST(PackList, ARenamedPackIsReadByItsNewNameInItsPlace) {
    const auto shipped = nlohmann::json::parse(
        R"({"load_order":["qol","meshes"],"defaults_seen_by_older_lists":["qol"],"renamed":{"plants":"meshes"}})");
    const auto player = WithRenames(nlohmann::json::parse(R"({"load_order":["fishing","plants","lures"]})"), shipped);
    EXPECT_EQ(player["load_order"], nlohmann::json({"fishing", "meshes", "lures"}));
    // Named under its new name already, it's offered no second time.
    EXPECT_EQ(NewDefaults(player, shipped), Names{});
    // Both names: once, where the first stood.
    EXPECT_EQ(WithRenames(nlohmann::json::parse(R"({"load_order":["meshes","fishing","plants"]})"), shipped)["load_order"],
              nlohmann::json({"meshes", "fishing"}));
    // A record of the old one has seen the new one: off by the player's choice, it stays off.
    const auto seen = WithRenames(nlohmann::json::parse(R"({"load_order":[],"defaults_seen":["qol","plants"]})"), shipped);
    EXPECT_EQ(NewDefaults(seen, shipped), Names{});
    // A folder of the player's own by the old name is theirs: named as it was.
    EXPECT_EQ(WithRenames(nlohmann::json::parse(R"({"load_order":["plants"]})"), shipped,
                          [](const std::string &folder) { return folder == "plants"; })["load_order"],
              nlohmann::json({"plants"}));
    // Without renames, a list is as it was.
    const auto as_is = nlohmann::json::parse(R"({"load_order":["plants"]})");
    EXPECT_EQ(WithRenames(as_is, kShipped), as_is);
}

TEST(PackList, AFolderByARenamedPacksOldNameIsNoLongerTheGames) {
    const auto shipped = nlohmann::json::parse(R"({"load_order":["qol","meshes"],"renamed":{"plants":"meshes"}})");
    EXPECT_TRUE(RenamedAway(shipped, "plants"));
    // The new name, any other pack, and the renamed one's target are the game's.
    EXPECT_FALSE(RenamedAway(shipped, "meshes"));
    EXPECT_FALSE(RenamedAway(shipped, "qol"));
    // Without renames, or a list at all, nothing is.
    EXPECT_FALSE(RenamedAway(kShipped, "plants"));
    EXPECT_FALSE(RenamedAway(nlohmann::json(), "plants"));
    EXPECT_FALSE(RenamedAway(nlohmann::json::parse(R"({"renamed":["plants"]})"), "plants"));
}

} // namespace

} // namespace dc::test
