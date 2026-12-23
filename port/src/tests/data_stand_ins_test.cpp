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
// for which region of a picture, two documents claiming one region said and the later left out.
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

    // Packs a and b, b the later, each holding vegetation.json with these rows (none where empty).
    void Packs(const nlohmann::json &a_rows, const nlohmann::json &b_rows) const {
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
        std::ofstream(directory / "datapacks/datapacks.json") << R"({"schema_version":1,"load_order":["a","b"]})";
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

TEST_F(DataStandIns, TwoPacksClaimingOneRegionAreAConflict) {
    Packs(nlohmann::json::array(), nlohmann::json::array({Row("textures/atlas", {0.0, 0.0, 0.5, 0.5})}));
    // No second kind is built yet: a fences document of pack a is stood in for by its claim, taken first as an earlier kind's would be.
    const std::string fences = (directory / "datapacks/a/gameplay/visuals/fences.json").string();
    ASSERT_EQ(stand_ins::Claim("fences", fences, std::vector{RuleOver("textures/atlas", {0.25f, 0.25f, 0.5f, 0.5f})}), std::vector<bool>{true});
    world::vegetation::Load();
    EXPECT_TRUE(game::crowns::Rules().empty()) << "pack b's plant left out: pack a's fences stand in for its region";
    const auto conflicts = Of(mod_report::Kind::Conflict);
    ASSERT_EQ(conflicts.size(), 1u);
    EXPECT_EQ(conflicts[0].source, fences) << "the one kept is the winner";
    ASSERT_EQ(conflicts[0].values.size(), 2u);
    EXPECT_EQ(conflicts[0].values[0].value, R"("props/fence.glb")");
    EXPECT_NE(conflicts[0].values[0].source.find("vegetation.json"), std::string::npos);
    EXPECT_EQ(conflicts[0].part, "textures/atlas region 0, 0, 0.5, 0.5");
    EXPECT_TRUE(Of(mod_report::Kind::Problem).empty());
}

TEST_F(DataStandIns, APacksDocumentAgainstTheDatasOwnIsAProblemNotAConflict) {
    Packs(nlohmann::json::array(), nlohmann::json::array({Row("textures/atlas", {0.0, 0.0, 0.5, 0.5})}));
    // The data's own fences (no pack's) first: pack b's plant over them is left out, said as a problem.
    ASSERT_EQ(stand_ins::Claim("fences", (directory / "data/gameplay/visuals/fences.json").string(),
                               std::vector{RuleOver("textures/atlas", {0.25f, 0.25f, 0.5f, 0.5f})}),
              std::vector<bool>{true});
    world::vegetation::Load();
    EXPECT_TRUE(game::crowns::Rules().empty());
    EXPECT_TRUE(Of(mod_report::Kind::Conflict).empty());
    EXPECT_EQ(Of(mod_report::Kind::Problem).size(), 1u);
    // And the other way round: pack b's plant first, the data's fences over it.
    mod_report::Clear();
    stand_ins::Claim("fences", {}, {});
    world::vegetation::Load();
    ASSERT_EQ(game::crowns::Rules().size(), 1u);
    EXPECT_EQ(stand_ins::Claim("fences", (directory / "data/gameplay/visuals/fences.json").string(),
                               std::vector{RuleOver("textures/atlas", {0.25f, 0.25f, 0.5f, 0.5f})}),
              std::vector<bool>{false});
    EXPECT_TRUE(Of(mod_report::Kind::Conflict).empty());
    EXPECT_EQ(Of(mod_report::Kind::Problem).size(), 1u);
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
