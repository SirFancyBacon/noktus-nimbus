// nlohmann/json before the game headers, whose one-letter macros it cannot stand.
#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <filesystem>
#include <format>
#include <fstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "crowns.hpp"
#include "data/stand_ins.hpp"
#include "platform/datapacks.hpp"
#include "platform/mod_report.hpp"
#include "platform/native_config.hpp"
#include "tests/platform_fixture.hpp"
#include "world/vegetation.hpp"

// The model framework's stand-in rule (data/stand_ins.hpp): its fields read alike for every kind built on it, and which document stands in
// for which region of a picture, two documents claiming one region said and the later pack's kept.
namespace dc::test {

using namespace dc::platform;
namespace stand_ins = dc::data::stand_ins;

namespace {

namespace fs = std::filesystem;

nlohmann::json Row(const std::string &picture, const nlohmann::json &region) {
    return {
        {"picture", picture          },
        {"region",  region           },
        {"model",   "props/fence.glb"}
    };
}

stand_ins::Rule RuleOver(const std::string &picture, std::array<float, 4> region, const std::string &model = "props/fence.glb") {
    return {.picture = picture, .region = region, .model = model};
}

class DataStandIns : public ::testing::Test {
protected:
    fs::path directory = fs::canonical(fs::temp_directory_path()) / std::format("dc_data_stand_ins_{}", ProcessId());

    void SetUp() override {
        fs::remove_all(directory);
        fs::create_directories(directory / "data");
        stand_ins::ForgetClaims();
        mod_report::Clear();
    }

    void TearDown() override {
        datapacks::Clear();
        stand_ins::ForgetClaims();
        world::vegetation::Load();
        mod_report::Clear();
        fs::remove_all(directory);
    }

    // Packs a and b, b the later, each holding vegetation.json with these rows (none where empty); then `more` empty packs after both, c and d.
    void Packs(const nlohmann::json &a_rows, const nlohmann::json &b_rows, int more = 0) const {
        for (const auto &[name, rows] : {
                 std::pair{"a", a_rows},
                 std::pair{"b", b_rows}
        }) {
            const fs::path file = directory / "datapacks" / name / "gameplay/visuals/vegetation.json";
            fs::create_directories(file.parent_path());
            if (!rows.empty()) {
                std::ofstream(file) << nlohmann::json{
                    {"schema_version", native_config::kBaseVersion},
                    {"kind",           "vegetation"               },
                    {"crowns",         rows                       }
                }.dump();
            }
        }
        nlohmann::json order = {"a", "b"};
        for (int i = 0; i < more; i++) {
            const std::string name(1, static_cast<char>('c' + i));
            fs::create_directories(directory / "datapacks" / name);
            std::ofstream(directory / "datapacks" / name / "README.md") << name;
            order.push_back(name);
        }
        std::ofstream(directory / "datapacks/datapacks.json") << nlohmann::json{{"schema_version", 1}, {"load_order", order}}.dump();
        datapacks::Load(directory / "data", {});
    }

    [[nodiscard]] static std::vector<mod_report::Entry> Of(mod_report::Kind kind) {
        std::vector<mod_report::Entry> found;
        std::ranges::copy_if(mod_report::Entries(), std::back_inserter(found), [kind](const mod_report::Entry &entry) { return entry.kind == kind; });
        return found;
    }
};

} // namespace

TEST_F(DataStandIns, ARowsSharedFieldsAreRead) {
    nlohmann::json  row = Row("textures/atlas", {0.25, 0.0, 0.75, 0.5});
    stand_ins::Rule rule = stand_ins::Read(row);
    EXPECT_EQ(rule.picture, "textures/atlas");
    EXPECT_FLOAT_EQ(rule.region[0], 0.25f);
    EXPECT_FLOAT_EQ(rule.region[3], 0.5f);
    EXPECT_EQ(rule.model, "props/fence.glb");
    EXPECT_FALSE(rule.only_joining || rule.by_corners || rule.each_card || rule.poles) << "every way of laying it false where left out";
    for (const char *key : {"only_joining", "by_corners", "each_card", "poles"}) {
        nlohmann::json one = row;
        one[key] = true;
        rule = stand_ins::Read(one);
        EXPECT_EQ(rule.only_joining, std::string(key) == "only_joining");
        EXPECT_EQ(rule.by_corners, std::string(key) == "by_corners");
        EXPECT_EQ(rule.each_card, std::string(key) == "each_card");
        EXPECT_EQ(rule.poles, std::string(key) == "poles");
    }
}

TEST_F(DataStandIns, AWrongRowIsRefused) {
    const nlohmann::json row = Row("textures/atlas", {0.25, 0.0, 0.75, 0.5});
    for (const char *missing : {"picture", "region", "model"}) {
        nlohmann::json without = row;
        without.erase(missing);
        EXPECT_THROW(stand_ins::Read(without), std::runtime_error) << "without " << missing;
    }
    nlohmann::json wrong = row;
    wrong["region"] = {0.75, 0.0, 0.25, 0.5};
    EXPECT_THROW(stand_ins::Read(wrong), std::runtime_error) << "its corners out of order";
    wrong["region"] = {0.0, 0.0, 1.5, 0.5};
    EXPECT_THROW(stand_ins::Read(wrong), std::runtime_error) << "past the picture";
    wrong["region"] = {0.0, 0.0, 1.0};
    EXPECT_THROW(stand_ins::Read(wrong), std::runtime_error) << "three numbers";
    wrong = row;
    wrong["model"] = "";
    EXPECT_THROW(stand_ins::Read(wrong), std::runtime_error) << "an empty model";
    wrong = row;
    wrong["each_card"] = "yes";
    EXPECT_THROW(stand_ins::Read(wrong), std::runtime_error) << "not true or false";
    for (const auto &[first, second] : {
             std::pair{"by_corners", "only_joining"},
             std::pair{"each_card",  "poles"       },
             std::pair{"by_corners", "each_card"   },
             std::pair{"by_corners", "poles"       }
    }) {
        nlohmann::json both = row;
        both[first] = true;
        both[second] = true;
        EXPECT_THROW(stand_ins::Read(both), std::runtime_error) << first << " and " << second;
    }
}

TEST_F(DataStandIns, ItsFieldsAreKnownByName) {
    for (const std::string_view field : stand_ins::kFields) {
        EXPECT_TRUE(stand_ins::IsField(field)) << field;
    }
    EXPECT_FALSE(stand_ins::IsField("trunk")) << "a plant's own";
    EXPECT_FALSE(stand_ins::IsField("pictures"));
}

TEST_F(DataStandIns, OneDocumentsRegionsOfAPictureDoNotOverlap) {
    const std::vector<stand_ins::Rule> apart = {RuleOver("textures/atlas", {0.0f, 0.0f, 0.5f, 0.5f}), RuleOver("textures/atlas", {0.5f, 0.0f, 1.0f, 0.5f}),
                                                RuleOver("textures/other", {0.25f, 0.0f, 0.75f, 0.5f})};
    EXPECT_NO_THROW(stand_ins::CheckOverlaps(apart)) << "touching at an edge, or of another picture";
    const std::vector<stand_ins::Rule> overlapping = {RuleOver("textures/atlas", {0.0f, 0.0f, 0.5f, 0.5f}),
                                                      RuleOver("textures/atlas", {0.25f, 0.25f, 0.75f, 0.75f})};
    EXPECT_THROW(stand_ins::CheckOverlaps(overlapping), std::runtime_error);
}

TEST_F(DataStandIns, ARegionAnotherKindClaimsIsLeftOutAndSaid) {
    const std::vector<stand_ins::Rule> fences = {RuleOver("textures/atlas", {0.0f, 0.0f, 0.5f, 0.5f})};
    EXPECT_EQ(stand_ins::Claim("fences", "data/gameplay/visuals/fences.json", fences), std::vector<bool>{true});
    const std::vector<stand_ins::Rule> plants = {RuleOver("textures/atlas", {0.25f, 0.25f, 0.75f, 0.75f}, "plants/bush.glb"),
                                                 RuleOver("textures/atlas", {0.5f, 0.5f, 1.0f, 1.0f}, "plants/fern.glb")};
    EXPECT_EQ(stand_ins::Claim("vegetation", "data/gameplay/visuals/vegetation.json", plants), (std::vector<bool>{false, true}));
    const auto problems = Of(mod_report::Kind::Problem);
    ASSERT_EQ(problems.size(), 1u) << "no packs: the data's own documents, a problem to fix there";
    EXPECT_EQ(problems[0].source, "data/gameplay/visuals/vegetation.json");
    EXPECT_NE(problems[0].message.find("fences.json (fences)"), std::string::npos) << problems[0].message;

    // A kind read again starts afresh: the fences' claim gone, the plants' region is theirs.
    stand_ins::Claim("fences", {}, {});
    EXPECT_EQ(stand_ins::Claim("vegetation", "data/gameplay/visuals/vegetation.json", plants), (std::vector<bool>{true, true}));
    // And now the plants hold it, a fence over it is left out.
    EXPECT_EQ(stand_ins::Claim("fences", "data/gameplay/visuals/fences.json", fences), std::vector<bool>{false});
}

TEST_F(DataStandIns, OneKindsOwnRulesNeverConflictWithEachOther) {
    const std::vector<stand_ins::Rule> rules = {RuleOver("textures/atlas", {0.0f, 0.0f, 0.5f, 0.5f})};
    EXPECT_EQ(stand_ins::Claim("vegetation", "one.json", rules), std::vector<bool>{true});
    EXPECT_EQ(stand_ins::Claim("vegetation", "another.json", rules), std::vector<bool>{true}) << "its claim replaced, not opposed";
    EXPECT_TRUE(mod_report::Entries().empty());
}

TEST_F(DataStandIns, TheLaterPacksRuleKeepsTheRegionAndTheConflictIsSaid) {
    Packs(nlohmann::json::array(), nlohmann::json::array({Row("textures/atlas", {0.0, 0.0, 0.5, 0.5})}));
    // No second kind is built yet: a fences document of pack a, the earlier, claimed first, as a kind read before the plants would be.
    const std::string fences = (directory / "datapacks/a/gameplay/visuals/fences.json").string();
    std::vector<bool> told;
    ASSERT_EQ(stand_ins::Claim("fences", fences, std::vector{RuleOver("textures/atlas", {0.25f, 0.25f, 0.5f, 0.5f})},
                               [&](const std::vector<bool> &kept) { told = kept; }),
              std::vector<bool>{true});
    world::vegetation::Load();
    ASSERT_EQ(game::crowns::Rules().size(), 1u) << "pack b's plant kept: b loads after a";
    EXPECT_EQ(told, std::vector<bool>{false}) << "the fences told they lost their rule";
    const auto conflicts = Of(mod_report::Kind::Conflict);
    ASSERT_EQ(conflicts.size(), 1u);
    EXPECT_NE(conflicts[0].source.find("datapacks/b/gameplay/visuals/vegetation.json"), std::string::npos) << "named by the one kept";
    ASSERT_EQ(conflicts[0].values.size(), 2u);
    EXPECT_EQ(conflicts[0].values[0].source, fences) << "the one left out first";
    EXPECT_EQ(conflicts[0].values[0].value, R"("props/fence.glb")");
    EXPECT_EQ(conflicts[0].part, "textures/atlas region 0.25, 0.25, 0.5, 0.5");
    EXPECT_TRUE(Of(mod_report::Kind::Problem).empty());

    // The other way round, the plants read first: a fence of pack a claimed after them is left out at once.
    mod_report::Clear();
    told.clear();
    stand_ins::Claim("fences", {}, {});
    world::vegetation::Load();
    EXPECT_EQ(stand_ins::Claim("fences", fences, std::vector{RuleOver("textures/atlas", {0.25f, 0.25f, 0.5f, 0.5f})}), std::vector<bool>{false});
    EXPECT_EQ(game::crowns::Rules().size(), 1u);
    EXPECT_EQ(Of(mod_report::Kind::Conflict).size(), 1u);
}

TEST_F(DataStandIns, AKindThatLosesARegionIsToldAndRedrawn) {
    Packs(nlohmann::json::array({Row("textures/atlas", {0.0, 0.0, 0.5, 0.5})}), nlohmann::json::array());
    world::vegetation::Load();
    ASSERT_EQ(game::crowns::Rules().size(), 1u);
    // A fences document of pack b, the later, claimed after the plants: their crown leaves the engine.
    const std::string fences = (directory / "datapacks/b/gameplay/visuals/fences.json").string();
    EXPECT_EQ(stand_ins::Claim("fences", fences, std::vector{RuleOver("textures/atlas", {0.25f, 0.25f, 0.5f, 0.5f})}), std::vector<bool>{true});
    EXPECT_TRUE(game::crowns::Rules().empty()) << "pack a's plant left out for pack b's fence";
    // And given back when the fences claim nothing.
    stand_ins::Claim("fences", {}, {});
    EXPECT_EQ(game::crowns::Rules().size(), 1u);
}

TEST_F(DataStandIns, APacksRuleWinsOverTheDatasOwnAndIsOnlyLogged) {
    Packs(nlohmann::json::array(), nlohmann::json::array({Row("textures/atlas", {0.0, 0.0, 0.5, 0.5})}));
    const std::string data_fences = (directory / "data/gameplay/visuals/fences.json").string();
    // The data's own fences first: pack b's plant over them is kept, the fence left out.
    std::vector<bool> told;
    ASSERT_EQ(stand_ins::Claim("fences", data_fences, std::vector{RuleOver("textures/atlas", {0.25f, 0.25f, 0.5f, 0.5f})},
                               [&](const std::vector<bool> &kept) { told = kept; }),
              std::vector<bool>{true});
    world::vegetation::Load();
    EXPECT_EQ(game::crowns::Rules().size(), 1u);
    EXPECT_EQ(told, std::vector<bool>{false}) << "the data's fences told";
    // And the other way round: pack b's plant first, the data's fences over it left out.
    stand_ins::Claim("fences", {}, {});
    world::vegetation::Load();
    ASSERT_EQ(game::crowns::Rules().size(), 1u);
    EXPECT_EQ(stand_ins::Claim("fences", data_fences, std::vector{RuleOver("textures/atlas", {0.25f, 0.25f, 0.5f, 0.5f})}), std::vector<bool>{false});
    EXPECT_TRUE(mod_report::Entries().empty()) << "a pack in place of the data's own is what packs are for";
}

TEST_F(DataStandIns, EveryRuleLeftOutIsSaidOnce) {
    // Pack a's two crowns, both under one fence of pack b claimed after them: both left out, each said.
    Packs(nlohmann::json::array({Row("textures/atlas", {0.0, 0.0, 0.25, 0.5}), Row("textures/atlas", {0.25, 0.0, 0.5, 0.5})}), nlohmann::json::array());
    world::vegetation::Load();
    ASSERT_EQ(game::crowns::Rules().size(), 2u);
    const std::string b_fences = (directory / "datapacks/b/gameplay/visuals/fences.json").string();
    EXPECT_EQ(stand_ins::Claim("fences", b_fences, std::vector{RuleOver("textures/atlas", {0.0f, 0.0f, 0.5f, 0.5f})}), std::vector<bool>{true});
    EXPECT_TRUE(game::crowns::Rules().empty());
    EXPECT_EQ(Of(mod_report::Kind::Conflict).size(), 2u) << "one for each crown";

    // Two fences of pack b over one crown of pack a: the crown said once.
    mod_report::Clear();
    stand_ins::ForgetClaims();
    Packs(nlohmann::json::array({Row("textures/atlas", {0.0, 0.0, 0.5, 0.5})}), nlohmann::json::array());
    world::vegetation::Load();
    EXPECT_EQ(stand_ins::Claim("fences", b_fences,
                               std::vector{RuleOver("textures/atlas", {0.0f, 0.0f, 0.25f, 0.5f}), RuleOver("textures/atlas", {0.25f, 0.0f, 0.5f, 0.5f})}),
              (std::vector<bool>{true, true}));
    EXPECT_EQ(Of(mod_report::Kind::Conflict).size(), 1u);
}

TEST_F(DataStandIns, ARuleLosesOnlyToARuleThatIsKept) {
    // a < b < c: c's sign over b's fence, b's fence over a's crown, c's sign clear of a's crown. b's fence is left out, so a's crown stays.
    Packs(nlohmann::json::array({Row("textures/atlas", {0.0, 0.0, 0.3, 0.5})}), nlohmann::json::array(), 1);
    world::vegetation::Load();
    std::vector<bool> fences_told;
    const std::string b_fences = (directory / "datapacks/b/gameplay/visuals/fences.json").string();
    EXPECT_EQ(stand_ins::Claim("fences", b_fences, std::vector{RuleOver("textures/atlas", {0.2f, 0.0f, 0.6f, 0.5f})},
                               [&](const std::vector<bool> &kept) { fences_told = kept; }),
              std::vector<bool>{true});
    EXPECT_TRUE(game::crowns::Rules().empty()) << "b's fence over a's crown";
    const std::string c_signs = (directory / "datapacks/c/gameplay/visuals/signs.json").string();
    EXPECT_EQ(stand_ins::Claim("signs", c_signs, std::vector{RuleOver("textures/atlas", {0.4f, 0.0f, 0.8f, 0.5f})}), std::vector<bool>{true});
    EXPECT_EQ(fences_told, std::vector<bool>{false});
    EXPECT_EQ(game::crowns::Rules().size(), 1u) << "a's crown back: what beat it is left out itself";
}

TEST_F(DataStandIns, ARuleLeftOutByOneGivenBackIsSaid) {
    // a < b < c < d: c's sign over b's fence over a's crown; then d's post over c's sign. The fence comes back and takes the crown's region.
    Packs(nlohmann::json::array({Row("textures/atlas", {0.0, 0.0, 0.3, 0.5})}), nlohmann::json::array(), 2);
    world::vegetation::Load();
    stand_ins::Claim("fences", (directory / "datapacks/b/gameplay/visuals/fences.json").string(), std::vector{RuleOver("textures/atlas", {0.2f, 0.0f, 0.6f, 0.5f})});
    stand_ins::Claim("signs", (directory / "datapacks/c/gameplay/visuals/signs.json").string(), std::vector{RuleOver("textures/atlas", {0.4f, 0.0f, 0.8f, 0.5f})});
    ASSERT_EQ(game::crowns::Rules().size(), 1u) << "the fence left out, so the crown kept";
    mod_report::Clear();
    stand_ins::Claim("posts", (directory / "datapacks/d/gameplay/visuals/posts.json").string(), std::vector{RuleOver("textures/atlas", {0.7f, 0.0f, 0.9f, 0.5f})});
    EXPECT_TRUE(game::crowns::Rules().empty()) << "the fence back over the crown";
    const auto conflicts = Of(mod_report::Kind::Conflict);
    ASSERT_EQ(conflicts.size(), 2u) << "the sign left out for the post, and the crown for the fence";
    EXPECT_TRUE(std::ranges::any_of(conflicts, [](const mod_report::Entry &entry) { return entry.source.find("fences.json") != std::string::npos; }));
}

TEST_F(DataStandIns, OnePacksOwnTwoKindsAreAProblemAndTheFirstClaimKeeps) {
    Packs(nlohmann::json::array({Row("textures/atlas", {0.0, 0.0, 0.5, 0.5}), Row("textures/atlas", {0.5, 0.5, 1.0, 1.0})}), nlohmann::json::array());
    world::vegetation::Load();
    const std::string a_fences = (directory / "datapacks/a/gameplay/visuals/fences.json").string();
    EXPECT_EQ(stand_ins::Claim("fences", a_fences, std::vector{RuleOver("textures/atlas", {0.25f, 0.25f, 0.5f, 0.5f})}), std::vector<bool>{false});
    ASSERT_EQ(game::crowns::Rules().size(), 2u) << "the plants claimed first";
    const auto problems = Of(mod_report::Kind::Problem);
    ASSERT_EQ(problems.size(), 1u);
    EXPECT_EQ(problems[0].source, a_fences);
    EXPECT_TRUE(Of(mod_report::Kind::Conflict).empty());
}

TEST_F(DataStandIns, AKindToldOfAChangeKeepsItsOtherRules) {
    // Pack a's two crowns; pack b's fence over the first only: the second stays drawn, and the first comes back with the fence gone.
    Packs(nlohmann::json::array({Row("textures/atlas", {0.0, 0.0, 0.5, 0.5}), Row("textures/atlas", {0.5, 0.5, 1.0, 1.0})}), nlohmann::json::array());
    world::vegetation::Load();
    const std::string b_fences = (directory / "datapacks/b/gameplay/visuals/fences.json").string();
    stand_ins::Claim("fences", b_fences, std::vector{RuleOver("textures/atlas", {0.0f, 0.0f, 0.25f, 0.25f})});
    ASSERT_EQ(game::crowns::Rules().size(), 1u);
    EXPECT_FLOAT_EQ(game::crowns::Rules()[0].region[0], 0.5f) << "the second crown";
    stand_ins::Claim("fences", {}, {});
    EXPECT_EQ(game::crowns::Rules().size(), 2u);
}

TEST_F(DataStandIns, ARefusedDocumentClaimsNothing) {
    // Pack b, the later, overlaps itself and is refused whole; pack a's document is read instead and claims its region alone.
    Packs(nlohmann::json::array({Row("textures/atlas", {0.5, 0.5, 1.0, 1.0})}),
          nlohmann::json::array({Row("textures/atlas", {0.0, 0.0, 0.5, 0.5}), Row("textures/atlas", {0.25, 0.25, 0.75, 0.75})}));
    world::vegetation::Load();
    ASSERT_EQ(game::crowns::Rules().size(), 1u);
    EXPECT_FLOAT_EQ(game::crowns::Rules()[0].region[0], 0.5f) << "pack a's";
    EXPECT_EQ(stand_ins::Claim("fences", "fences.json", std::vector{RuleOver("textures/atlas", {0.0f, 0.0f, 0.5f, 0.5f})}), std::vector<bool>{true})
        << "pack b's refused regions aren't claimed";
    EXPECT_EQ(stand_ins::Claim("fences", "fences.json", std::vector{RuleOver("textures/atlas", {0.5f, 0.5f, 1.0f, 1.0f})}), std::vector<bool>{false})
        << "pack a's are";
}

TEST_F(DataStandIns, VegetationClaimsItsRegionsAndDropsThemWithoutADocument) {
    Packs(nlohmann::json::array({Row("textures/atlas", {0.0, 0.0, 0.5, 0.5})}), nlohmann::json::array());
    world::vegetation::Load();
    ASSERT_EQ(game::crowns::Rules().size(), 1u);
    EXPECT_EQ(stand_ins::Claim("fences", "fences.json", std::vector{RuleOver("textures/atlas", {0.0f, 0.0f, 0.5f, 0.5f})}), std::vector<bool>{false});
    datapacks::Clear();
    world::vegetation::Load();
    EXPECT_TRUE(game::crowns::Rules().empty());
    EXPECT_EQ(stand_ins::Claim("fences", "fences.json", std::vector{RuleOver("textures/atlas", {0.0f, 0.0f, 0.5f, 0.5f})}), std::vector<bool>{true})
        << "no vegetation document: its claims gone";
}

} // namespace dc::test
