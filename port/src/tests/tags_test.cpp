// nlohmann/json before the game headers, whose one-letter macros it cannot stand.
#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <filesystem>
#include <format>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "dungeon/loot.hpp"
#include "enemies/floors.hpp"
#include "enemies/species.hpp"
#include "item/framework.hpp"
#include "itemdata.hpp"
#include "platform/datapacks.hpp"
#include "platform/mod_report.hpp"
#include "platform/native_config.hpp"
#include "tags/tags.hpp"
#include "tests/platform_fixture.hpp"

// Tags (tags/tags.hpp): groups any pack adds to, merged in load order; the game's traits published as tags; lists naming them.
namespace dc::test {

using namespace dc::platform;

namespace {

namespace fs = std::filesystem;

using Ids = std::vector<std::string>;

class Tags : public ::testing::Test {
protected:
    fs::path directory = fs::canonical(fs::temp_directory_path()) / std::format("dc_tags_{}", ProcessId());

    void SetUp() override {
        fs::remove_all(directory);
        fs::create_directories(directory / "data");
        item::Clear();
        item::Register({.id = "test:bread", .number = game::ITEM_BREAD});
        item::Register({.id = "test:cheese", .number = game::ITEM_CHEESE});
        item::Register(item::Def{.id = "test:fish", .number = game::ITEM_FLAPPING_FISH}.With(item::Fish{}));
        mod_report::Clear();
    }

    void TearDown() override {
        datapacks::Clear();
        tags::Clear();
        dungeon::LoadLoot();
        enemies::LoadFloors();
        item::Clear();
        mod_report::Clear();
        fs::remove_all(directory);
    }

    // A pack's file under its gameplay folder.
    void Write(const std::string &pack, const std::string &path, const nlohmann::json &document) const {
        const fs::path file = directory / "datapacks" / pack / "gameplay" / path;
        fs::create_directories(file.parent_path());
        std::ofstream(file) << document.dump();
    }

    static nlohmann::json Tag(const std::string &id, const std::string &of, const Ids &values, bool replace = false, const Ids &optional = {}) {
        nlohmann::json tag = {
            {"schema_version", native_config::kBaseVersion},
            {"kind",           "tag"                      },
            {"id",             id                         },
            {"of",             of                         },
            {"values",         values                     }
        };
        if (replace) {
            tag["replace"] = true;
        }
        if (!optional.empty()) {
            tag["optional"] = optional;
        }
        return tag;
    }

    void Load(const Ids &order) const {
        nlohmann::json list = {
            {"schema_version", 1    },
            {"load_order",     order}
        };
        std::ofstream(directory / "datapacks/datapacks.json") << list.dump();
        datapacks::Load(directory / "data", {});
        tags::Load();
    }

    [[nodiscard]] static std::vector<mod_report::Entry> Of(mod_report::Kind kind) {
        std::vector<mod_report::Entry> found;
        std::ranges::copy_if(mod_report::Entries(), std::back_inserter(found), [kind](const mod_report::Entry &entry) { return entry.kind == kind; });
        return found;
    }

    static Ids MembersOf(const std::string &id, tags::Of of = tags::Of::Item) {
        const Ids *members = tags::Members(id, of);
        return members != nullptr ? *members : Ids{"<no such tag>"};
    }
};

} // namespace

TEST_F(Tags, EveryPacksFileOfATagIsMergedInLoadOrder) {
    Write("a", "tags/test.food.json", Tag("test:food", "item", {"test:bread"}));
    Write("b", "tags/test.food.json", Tag("test:food", "item", {"test:cheese", "test:bread"}));
    Load({"a", "b"});
    EXPECT_EQ(MembersOf("test:food"), (Ids{"test:bread", "test:cheese"})) << "each member once, in the order given";
    EXPECT_TRUE(mod_report::Entries().empty());
}

TEST_F(Tags, ReplaceThrowsAwayWhatEarlierPacksGaveAndIsSaid) {
    Write("a", "tags/test.food.json", Tag("test:food", "item", {"test:bread"}));
    Write("b", "tags/test.food.json", Tag("test:food", "item", {"test:cheese"}, true));
    Load({"a", "b"});
    EXPECT_EQ(MembersOf("test:food"), Ids{"test:cheese"});
    const auto conflicts = Of(mod_report::Kind::Conflict);
    ASSERT_EQ(conflicts.size(), 1u);
    EXPECT_EQ(conflicts[0].part, "tag test:food");
}

TEST_F(Tags, IncludesExpandInTheirPlaceAndLoopsAreSaid) {
    Write("a", "tags/test.food.json", Tag("test:food", "item", {"test:bread", "#test:snacks"}));
    Write("a", "tags/test.snacks.json", Tag("test:snacks", "item", {"test:cheese", "#test:food"}));
    Load({"a"});
    EXPECT_EQ(MembersOf("test:food"), (Ids{"test:bread", "test:cheese"}));
    EXPECT_EQ(MembersOf("test:snacks"), (Ids{"test:cheese", "test:bread"})) << "each worked out on its own, whichever is met first";
    EXPECT_FALSE(Of(mod_report::Kind::Problem).empty()) << "the loop said";
}

TEST_F(Tags, AMemberNothingHasIsSaidUnlessOptional) {
    Write("a", "tags/test.food.json", Tag("test:food", "item", {"test:bread", "test:none"}, false, {"other:maybe", "#other:maybe_tag"}));
    Load({"a"});
    EXPECT_EQ(MembersOf("test:food"), Ids{"test:bread"});
    const auto problems = Of(mod_report::Kind::Problem);
    ASSERT_EQ(problems.size(), 1u) << "test:none, not the optional ones";
    EXPECT_NE(problems[0].message.find("test:none"), std::string::npos) << problems[0].message;
}

TEST_F(Tags, TheGamePublishesTheTraitsAsTagsPacksCannotChange) {
    Write("a", "tags/vanilla.trait.fish.json", Tag("vanilla:trait/fish", "item", {"test:bread"}));
    Write("a", "tags/vanilla.all_food.json", Tag("vanilla:all_food", "item", {"test:bread"}));
    Load({"a"});
    EXPECT_EQ(MembersOf("vanilla:all_food"), Ids{"<no such tag>"}) << "vanilla: is the game's own namespace";
    EXPECT_EQ(MembersOf("vanilla:trait/fish"), Ids{"test:fish"});
    EXPECT_EQ(Of(mod_report::Kind::Problem).size(), 2u) << "both of the pack's files refused";
    EXPECT_EQ(MembersOf("vanilla:trait/fish", tags::Of::Monster), Ids{"<no such tag>"}) << "a tag of items isn't one of monsters";
}

TEST_F(Tags, AWrongDocumentIsRefused) {
    Write("a", "tags/test.misnamed.json", Tag("test:food", "item", {"test:bread"}));
    Write("a", "tags/test.kinds.json", Tag("test:kinds", "weapon", {"test:bread"}));
    Write("a", "tags/test.bad.json", Tag("test:bad", "item", {"bread"}));
    Write("b", "tags/test.kinds.json", Tag("test:kinds", "monster", {"vanilla:cave_bat"}));
    Write("c", "tags/test.kinds.json", Tag("test:kinds", "item", {"test:bread"}));
    Load({"a", "b", "c"});
    EXPECT_EQ(MembersOf("test:food"), Ids{"<no such tag>"}) << "a file must be named for its ID";
    EXPECT_EQ(MembersOf("test:bad"), Ids{"<no such tag>"}) << "a value must be namespace:name";
    EXPECT_EQ(MembersOf("test:kinds", tags::Of::Monster), Ids{"vanilla:cave_bat"}) << "pack c's, of another kind, refused";
    EXPECT_EQ(Of(mod_report::Kind::Problem).size(), 4u);
}

TEST_F(Tags, ListsExpandTheirTags) {
    Write("a", "tags/test.food.json", Tag("test:food", "item", {"test:bread", "test:cheese"}));
    Load({"a"});
    EXPECT_EQ(tags::Expand(nlohmann::json::array({"test:fish", "#test:food"}), tags::Of::Item, "here"),
              nlohmann::json::array({"test:fish", "test:bread", "test:cheese"}));
    const nlohmann::json edit = {
        {"add",    {"#test:food"}},
        {"remove", {"test:fish"} }
    };
    EXPECT_EQ(tags::Expand(edit, tags::Of::Item, "here")["add"], nlohmann::json::array({"test:bread", "test:cheese"}));
    EXPECT_EQ(tags::Expand("not a list", tags::Of::Item, "here"), "not a list");
    EXPECT_THROW(tags::Expand(nlohmann::json::array({"#test:none"}), tags::Of::Item, "here"), std::runtime_error);
    EXPECT_THROW(tags::Expand(nlohmann::json::array({"#test:food"}), tags::Of::Monster, "here"), std::runtime_error) << "not monsters";
    EXPECT_EQ(tags::Expand(nlohmann::json::array({"test:bread", "#test:food"}), tags::Of::Item, "here").size(), 3u) << "a box list's copies count";
}

TEST_F(Tags, LootAndFloorListsNameTags) {
    Write("a", "tags/test.food.json", Tag("test:food", "item", {"test:bread", "test:cheese"}));
    Write("a", "tags/test.bats.json", Tag("test:bats", "monster", {"vanilla:cave_bat"}));
    Write("a", "dungeon/loot.patch.json", {
                                              {"schema_version", native_config::kBaseVersion                                                      },
                                              {"kind",           "dungeon_loot_patch"                                                             },
                                              {"dungeons",       {{{"dungeon", "vanilla:divine_beast_cave"}, {"chests", {{"5", {"#test:food"}}}}}}},
    });
    Write("a", "enemies/floors.patch.json", {
                                                {"schema_version", native_config::kBaseVersion                                                                 },
                                                {"kind",           "enemy_floors_patch"                                                                        },
                                                {"dungeons",       {{{"dungeon", "vanilla:divine_beast_cave"}, {"floors", {{"2", {{"add", {"#test:bats"}}}}}}}}},
    });
    Write("a", "tags/test.more_bats.json", Tag("test:more_bats", "monster", {"vanilla:cave_bat", "#test:bats"}));
    Load({"a"});
    EXPECT_EQ(tags::Expand(nlohmann::json::array({"vanilla:cave_bat", "#test:more_bats"}), tags::Of::Monster, "here"),
              nlohmann::json::array({"vanilla:cave_bat"}))
        << "a floor loads a species once: a tag's already listed isn't put in again";
    dungeon::LoadLoot();
    enemies::LoadFloors();
    const auto &lists = dungeon::Loot(0).chests[0];
    const auto  five = std::ranges::find(lists, 5, &dungeon::ChestList::floor);
    ASSERT_NE(five, lists.end());
    EXPECT_EQ(five->items, (std::vector<int>{game::ITEM_BREAD, game::ITEM_CHEESE}));
    const auto floor = enemies::FloorSpecies(0, 1, false);
    EXPECT_TRUE(std::ranges::contains(floor, enemies::SpeciesEntry("vanilla:cave_bat")));
    for (const mod_report::Entry &entry : mod_report::Entries()) {
        ADD_FAILURE() << entry.source << ": " << entry.message;
    }
}

} // namespace dc::test
