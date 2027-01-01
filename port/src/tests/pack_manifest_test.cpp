#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <set>
#include <string>
#include <vector>

#include "noktus/pack_manifest.hpp"

namespace dc::test {

namespace {

using noktus::packs::CheckPacks;
using noktus::packs::CompareVersions;
using noktus::packs::InRange;
using noktus::packs::Manifest;
using noktus::packs::ReadManifest;

Manifest Read(std::string_view folder, const char *text) {
    return ReadManifest(nlohmann::json::parse(text), folder);
}

std::vector<std::string> Messages(const noktus::packs::Check &check, std::string_view folder) {
    std::vector<std::string> out;
    for (const noktus::packs::Finding &finding : check.findings) {
        if (finding.folder == folder) {
            out.push_back(finding.message);
        }
    }
    return out;
}

bool Has(const std::vector<std::string> &messages, std::string_view text) {
    return std::ranges::any_of(messages, [text](const std::string &message) { return message.contains(text); });
}

// Version 1 (a name, a version, an author, a description) still reads; version 2 adds an ID, the mod API and game it
// was made for, and the packs it depends on, may use, can't run with or goes after. A pack without a manifest is its
// folder; one whose manifest isn't JSON is too, saying so.
TEST(PackManifest, VersionOneAndTwoReadAndAFolderWithoutOneIsItself) {
    const Manifest one = Read("lures", R"({"schema_version": 1, "kind": "datapack", "name": "Lures", "version": "0.3.0"})");
    EXPECT_EQ(one.id, "lures");
    EXPECT_EQ(one.name, "Lures");
    EXPECT_EQ(one.api, 0);
    EXPECT_TRUE(one.problems.empty());

    const Manifest two = Read("Bakery Pack", R"({"schema_version": 2, "kind": "datapack", "id": "bakery", "name": "Bakery", "version": "1.2.0",
        "api": 1, "game": ">=1.0.0 <2.0.0", "load_after": ["qol"], "settings": [],
        "dependencies": [{"id": "lures", "version": ">=0.2"}, {"id": "ovens", "optional": true}, {"id": "no_bread", "incompatible": true}]})");
    EXPECT_EQ(two.folder, "Bakery Pack");
    EXPECT_EQ(two.id, "bakery");
    EXPECT_EQ(two.api, 1);
    EXPECT_EQ(two.game, ">=1.0.0 <2.0.0");
    ASSERT_EQ(two.dependencies.size(), 3u);
    EXPECT_EQ(two.dependencies[0].version, ">=0.2");
    EXPECT_TRUE(two.dependencies[1].optional);
    EXPECT_TRUE(two.dependencies[2].incompatible);
    EXPECT_EQ(two.load_after, std::vector<std::string>{"qol"});
    EXPECT_TRUE(two.problems.empty());

    const Manifest none = ReadManifest(nlohmann::json(), "plain");
    EXPECT_EQ(none.id, "plain");
    EXPECT_TRUE(none.problems.empty());

    const Manifest broken = ReadManifest(nlohmann::json::parse(R"({"schema_version": 2,})", nullptr, false), "broken");
    EXPECT_EQ(broken.id, "broken");
    ASSERT_EQ(broken.problems.size(), 1u);
    EXPECT_TRUE(broken.problems.front().contains("not JSON"));
}

// What can't be read is said, and the rest still read.
TEST(PackManifest, WhatCantBeReadIsSaid) {
    const Manifest odd = Read("odd", R"({"schema_version": 3, "kind": "datapack", "id": "Odd Pack", "api": "one", "game": "new",
        "dependencies": [{"id": "x", "version": "soon"}, {"id": "Y"}, {"id": "z", "optional": true, "incompatible": true}, {"id": "w", "why": 1}],
        "load_after": [7], "colour": "red"})");
    EXPECT_EQ(odd.id, "odd");
    EXPECT_TRUE(Has(odd.problems, "schema_version 3 is for a later version of the game"));
    EXPECT_TRUE(Has(odd.problems, "id Odd Pack is not lower-case"));
    EXPECT_TRUE(Has(odd.problems, "api \"one\" is not a mod API version"));
    EXPECT_TRUE(Has(odd.problems, "game new is not a version range"));
    EXPECT_TRUE(Has(odd.problems, "x's version soon is not a version range"));
    EXPECT_TRUE(Has(odd.problems, "whose id is not a pack ID"));
    EXPECT_TRUE(Has(odd.problems, "z is both optional and incompatible"));
    EXPECT_TRUE(Has(odd.problems, "w: fields this version does not read: why"));
    EXPECT_TRUE(Has(odd.problems, "load_after holds 7"));
    EXPECT_TRUE(Has(odd.problems, "fields this version does not read: colour"));
    ASSERT_EQ(odd.dependencies.size(), 3u) << "x and Y, required, are kept to refuse the pack; z is left out";
    EXPECT_TRUE(odd.dependencies[0].unreadable);
    EXPECT_TRUE(odd.dependencies[1].unreadable);
    EXPECT_FALSE(odd.dependencies[2].unreadable) << "w, whose unread field is said, is kept";
    EXPECT_FALSE(Read("x", R"({"name": "X"})").problems.empty()) << "a manifest needs its schema_version and kind";
    const Manifest self = Read("self", R"({"schema_version": 2, "kind": "datapack", "dependencies": [{"id": "self", "incompatible": true}]})");
    EXPECT_TRUE(self.dependencies.empty());
    EXPECT_TRUE(Has(self.problems, "dependencies names the pack itself"));
}

// The settings a pack holds: by dotted key, at a switch's, choice's or number's value; anything else left out, said.
TEST(PackManifest, HoldsAreSettingsByKey) {
    const Manifest held = Read("held", R"({"schema_version": 2, "kind": "datapack",
        "holds": {"game.element_quick_select": true, "packs.qol.slot": "off", "packs.x.size": 3, "plain": true, ".a.b": 1, "a.b": [1], "c.d": null}})");
    EXPECT_EQ(held.holds, nlohmann::json::parse(R"({"game.element_quick_select": true, "packs.qol.slot": "off", "packs.x.size": 3})"));
    EXPECT_TRUE(Has(held.problems, "holds: plain is not a setting's key"));
    EXPECT_TRUE(Has(held.problems, "holds: .a.b is not a setting's key"));
    EXPECT_TRUE(Has(held.problems, "holds: a.b holds [1]"));
    EXPECT_TRUE(Has(held.problems, "holds: c.d holds null"));
    EXPECT_TRUE(Has(Read("odd", R"({"schema_version": 2, "kind": "datapack", "holds": [1]})").problems, "holds is not an object"));
}

// The API a pack's names mean: MoonFactory's, or this game's (left out); another word is said, and read as this game's.
TEST(PackManifest, CompatNamesMoonFactoryOnly) {
    EXPECT_EQ(Read("mf", R"({"schema_version": 2, "kind": "datapack", "compat": "moonfactory"})").compat, "moonfactory");
    EXPECT_EQ(Read("own", R"({"schema_version": 2, "kind": "datapack"})").compat, "");
    const Manifest other = Read("other", R"({"schema_version": 2, "kind": "datapack", "compat": "skse"})");
    EXPECT_EQ(other.compat, "");
    EXPECT_TRUE(Has(other.problems, "compat \"skse\" is not an API this version knows"));
}

TEST(PackManifest, VersionsCompareAsSemanticVersions) {
    EXPECT_LT(CompareVersions("0.9.0", "0.10.0"), 0);
    EXPECT_EQ(CompareVersions("1.2", "1.2.0"), 0);
    EXPECT_GT(CompareVersions("2.0.0", "1.99"), 0);
    EXPECT_LT(CompareVersions("1.0.0-rc.4", "1.0.0"), 0);
    EXPECT_LT(CompareVersions("1.0.0-rc.4", "1.0.0-rc.10"), 0);
    EXPECT_LT(CompareVersions("1.0.0-beta", "1.0.0-rc.1"), 0);
    EXPECT_EQ(CompareVersions("1.0.0+build.7", "1.0.0"), 0);
    EXPECT_EQ(InRange("1.5.0", ">=1.0.0 <2.0.0"), true);
    EXPECT_EQ(InRange("2.0.0", ">=1.0.0 <2.0.0"), false);
    EXPECT_EQ(InRange("0.2.1", "0.2"), true) << "a version alone is that version or later";
    EXPECT_EQ(InRange("0.1.9", "0.2"), false);
    EXPECT_EQ(InRange("1.0.0", "=1.0.0"), true);
    EXPECT_EQ(InRange("1.0.0", ""), true);
    EXPECT_FALSE(InRange("1.0.0", ">=soon").has_value());
    EXPECT_FALSE(InRange("1.5.0", ">=1.0.0<2.0.0").has_value()) << "two comparisons run together";
    EXPECT_FALSE(InRange("1.5.0", ">=1.0.0\t<2.0.0").has_value()) << "a tab between them";
}

// A pack whose dependencies fail isn't loaded, and one needing it isn't either; anything else is said and the pack
// loads as ordered.
TEST(PackManifest, APackWhoseDependenciesFailIsntLoaded) {
    const Manifest             lures = Read("lures", R"({"schema_version": 2, "kind": "datapack", "id": "lures", "version": "0.1.0"})");
    const Manifest             bakery = Read("bakery", R"({"schema_version": 2, "kind": "datapack", "id": "bakery",
        "dependencies": [{"id": "lures", "version": ">=0.2.0"}]})");
    const Manifest             cakes = Read("cakes", R"({"schema_version": 2, "kind": "datapack", "id": "cakes", "dependencies": [{"id": "bakery"}]})");
    const Manifest             ovens = Read("ovens", R"({"schema_version": 2, "kind": "datapack", "id": "ovens",
        "dependencies": [{"id": "stoves"}, {"id": "lures", "optional": true}]})");
    const noktus::packs::Check check = CheckPacks({lures, bakery, cakes, ovens});
    EXPECT_EQ(check.refused, (std::set<std::string>{"bakery", "cakes", "ovens"}));
    EXPECT_TRUE(Has(Messages(check, "bakery"), "not loaded: it needs lures >=0.2.0; 0.1.0 is on"));
    EXPECT_TRUE(Has(Messages(check, "cakes"), "not loaded: it needs bakery, which isn't loaded"));
    EXPECT_TRUE(Has(Messages(check, "ovens"), "not loaded: it needs stoves, which isn't switched on"));
    EXPECT_TRUE(Messages(check, "lures").empty());

    // A required dependency that can't be read can't be met: the pack isn't loaded. An optional one is left out.
    const Manifest             typo = Read("typo", R"({"schema_version": 2, "kind": "datapack", "id": "typo",
        "dependencies": [{"id": "lures", "version": "^0.1.0"}, {"id": "Ovens", "optional": true}]})");
    const noktus::packs::Check typos = CheckPacks({lures, typo});
    EXPECT_EQ(typos.refused, std::set<std::string>{"typo"});
    EXPECT_TRUE(Has(Messages(typos, "typo"), "not loaded: one of its dependencies can't be read"));
    EXPECT_EQ(typo.dependencies.size(), 1u);

    const Manifest fixed = Read("bakery", R"({"schema_version": 2, "kind": "datapack", "id": "bakery", "dependencies": [{"id": "lures"}]})");
    EXPECT_TRUE(CheckPacks({lures, fixed}).refused.empty());
}

// The game's own namespaces, vanilla and game, are no pack's: one taking either, by its id or its folder's name, isn't loaded, and
// nor is a pack that needs it.
TEST(PackManifest, APackOfTheGamesOwnIdIsntLoaded) {
    const Manifest             named = Read("my_items", R"({"schema_version": 2, "kind": "datapack", "id": "vanilla"})");
    const Manifest             folder = Read("game", R"({"schema_version": 2, "kind": "datapack", "name": "Game Tweaks"})");
    const Manifest             needs = Read("extra", R"({"schema_version": 2, "kind": "datapack", "id": "extra", "dependencies": [{"id": "vanilla"}]})");
    const Manifest             fine = Read("vanilla_plus", R"({"schema_version": 2, "kind": "datapack", "id": "vanilla_plus"})");
    const noktus::packs::Check check = CheckPacks({named, folder, needs, fine});
    EXPECT_EQ(check.refused, (std::set<std::string>{"my_items", "game", "extra"}));
    EXPECT_TRUE(Has(Messages(check, "my_items"), "not loaded: its ID vanilla is the game's own"));
    EXPECT_TRUE(Has(Messages(check, "game"), "not loaded: its ID game is the game's own"));
    EXPECT_TRUE(Has(Messages(check, "extra"), "not loaded: it needs vanilla, which isn't loaded"));
    EXPECT_TRUE(Messages(check, "vanilla_plus").empty());
}

// Of two packs that can't run together, the earlier in the load order isn't loaded, the later winning; one that can't
// run with a pack that isn't loaded itself loads.
TEST(PackManifest, OfTwoIncompatiblePacksTheLaterLoads) {
    const Manifest             lures = Read("lures", R"({"schema_version": 2, "kind": "datapack", "id": "lures"})");
    const Manifest             diet = Read("diet", R"({"schema_version": 2, "kind": "datapack", "id": "diet",
        "dependencies": [{"id": "lures", "incompatible": true}]})");
    const noktus::packs::Check later = CheckPacks({lures, diet});
    EXPECT_EQ(later.refused, std::set<std::string>{"lures"});
    EXPECT_TRUE(Has(Messages(later, "lures"), "not loaded: diet can't run with it, and comes after it"));
    const noktus::packs::Check earlier = CheckPacks({diet, lures});
    EXPECT_EQ(earlier.refused, std::set<std::string>{"diet"});
    EXPECT_TRUE(Has(Messages(earlier, "diet"), "not loaded: it can't run with lures, which comes after it"));

    const Manifest needy = Read("needy", R"({"schema_version": 2, "kind": "datapack", "id": "needy", "dependencies": [{"id": "stoves"}]})");
    const Manifest picky = Read("picky", R"({"schema_version": 2, "kind": "datapack", "id": "picky",
        "dependencies": [{"id": "needy", "incompatible": true}]})");
    EXPECT_EQ(CheckPacks({picky, needy}).refused, std::set<std::string>{"needy"}) << "needy isn't loaded, so picky is";
}

// A pack's own version that isn't one is said, and the pack is read as unversioned.
TEST(PackManifest, APacksOwnVersionThatIsntOneIsSaid) {
    const Manifest odd = Read("odd", R"({"schema_version": 2, "kind": "datapack", "version": "v1.2.0"})");
    EXPECT_TRUE(odd.version.empty());
    EXPECT_TRUE(Has(odd.problems, "version v1.2.0 is not a version"));
}

// Said, and loaded all the same: a dependency or a load_after pack after it, an optional one too old, a later mod API, a
// game outside its range, two packs with one ID.
TEST(PackManifest, OtherProblemsAreSaidAndThePacksLoad) {
    const Manifest lures = Read("lures", R"({"schema_version": 2, "kind": "datapack", "id": "lures", "version": "0.1.0"})");
    const Manifest qol = Read("qol", R"({"schema_version": 2, "kind": "datapack", "id": "qol"})");
    const Manifest bakery = Read("bakery", R"({"schema_version": 2, "kind": "datapack", "id": "bakery", "api": 2, "game": ">=2.0.0",
        "dependencies": [{"id": "lures"}, {"id": "qol", "optional": true}], "load_after": ["qol"]})");
    const Manifest picky = Read("picky", R"({"schema_version": 2, "kind": "datapack", "id": "picky",
        "dependencies": [{"id": "lures", "optional": true, "version": ">=0.5"}]})");
    const Manifest copy = Read("lures copy", R"({"schema_version": 2, "kind": "datapack", "id": "lures"})");

    const noktus::packs::Check check = CheckPacks({bakery, lures, qol, picky, copy}, "1.0.0-rc.4");
    EXPECT_TRUE(check.refused.empty());
    const std::vector<std::string> said = Messages(check, "bakery");
    EXPECT_TRUE(Has(said, "needs lures: move lures above it in the load order"));
    EXPECT_TRUE(Has(said, "uses qol: move qol above it"));
    EXPECT_TRUE(Has(said, "goes after qol: move qol above it"));
    EXPECT_TRUE(Has(said, "mod API 2"));
    EXPECT_TRUE(Has(said, "made for game versions >=2.0.0; this is 1.0.0-rc.4"));
    EXPECT_TRUE(Has(Messages(check, "picky"), "uses lures >=0.5; 0.1.0 is on"));
    EXPECT_TRUE(Has(Messages(check, "lures copy"), "has the ID lures, as lures has"));
    EXPECT_EQ(Messages(CheckPacks({bakery, lures, qol}), "bakery").size(), 4u) << "no game version: its range isn't checked";
}

} // namespace

} // namespace dc::test
