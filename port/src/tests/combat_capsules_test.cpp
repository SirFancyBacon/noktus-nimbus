// Capsules (combat/shapes.hpp, docs/COMBAT_ACTIONS.md "Capsules"): the nearest points of segments; the hit table testing a capsule as
// its sphere nearest what it tests, and a sphere as retail's; and the documents that give them.

#include <gtest/gtest.h>

#include <memory>
#include <string>

#include "collisiondata.hpp"
#include "combat/actions.hpp"
#include "combat/monsters.hpp"
#include "combat/shapes.hpp"
#include "enemies/species.hpp"

namespace {

using dc::combat::shapes::NearestOnSegment;
using dc::combat::shapes::NearestOnSegments;
using dc::game::CCollisionData;

// An empty table with one record: a sphere at `at` of `radius` that hits monsters (and with `mask` 1 the player).
std::unique_ptr<CCollisionData> Table(float *at, float radius, int mask = 2) {
    auto table = std::make_unique<CCollisionData>();
    for (int &active : table->active) {
        active = 0;
    }
    EXPECT_EQ(table->Set(at, 10, 1, radius, 0.0f, mask, 2, 0, 0), 0);
    return table;
}

} // namespace

TEST(CombatCapsules, NearestOnASegment) {
    const float a[3] = {0, 0, 0}, b[3] = {10, 0, 0};
    float       out[3];
    const float beside[3] = {4, 3, 0};
    NearestOnSegment(a, b, beside, out);
    EXPECT_FLOAT_EQ(out[0], 4.0f);
    EXPECT_FLOAT_EQ(out[1], 0.0f);
    const float past[3] = {15, 1, 0};
    NearestOnSegment(a, b, past, out);
    EXPECT_EQ(out[0], 10.0f) << "clamped to its end, which is copied as it is";
    NearestOnSegment(a, a, past, out);
    EXPECT_EQ(out[0], 0.0f) << "no length: its end";
}

TEST(CombatCapsules, NearestOfTwoSegments) {
    // Crossing at right angles, one above the other.
    const float a1[3] = {-5, 2, 0}, b1[3] = {5, 2, 0}, a2[3] = {0, 0, -5}, b2[3] = {0, 0, 5};
    float       on1[3], on2[3];
    NearestOnSegments(a1, b1, a2, b2, on1, on2);
    EXPECT_FLOAT_EQ(on1[0], 0.0f);
    EXPECT_FLOAT_EQ(on1[1], 2.0f);
    EXPECT_FLOAT_EQ(on2[2], 0.0f);
    // Parallel: some pair a distance apart.
    const float c1[3] = {0, 3, 0}, d1[3] = {10, 3, 0}, c2[3] = {2, 0, 0}, d2[3] = {6, 0, 0};
    NearestOnSegments(c1, d1, c2, d2, on1, on2);
    EXPECT_FLOAT_EQ(on1[1] - on2[1], 3.0f);
    EXPECT_FLOAT_EQ(on1[0], on2[0]);
    // Points: themselves.
    NearestOnSegments(a1, a1, b1, b1, on1, on2);
    EXPECT_EQ(on1[0], -5.0f);
    EXPECT_EQ(on2[0], 5.0f);
}

// A sphere's record tests as retail's; a capsule reaches what its length passes, which its ends' spheres don't.
TEST(CombatCapsules, MonstersBodiesAndCapsules) {
    float      hilt[4] = {0, 10, 0, 1}, tip[4] = {20, 10, 0, 1};
    auto       table = Table(hilt, 2.0f);
    float      body[4] = {10, 10, 3, 1};
    EXPECT_EQ(table->FindMonsterHit(body, 1.5f), -1) << "a sphere at the hilt doesn't reach";
    table->SetEnd(0, tip);
    EXPECT_EQ(table->FindMonsterHit(body, 1.5f), 0) << "the blade between does";
    EXPECT_EQ(table->FindMonsterHit(body, 0.5f), -1) << "3 away, radii 2 and 0.5";
    // A body capsule meeting it: an upright one beside the blade's middle.
    float low[4] = {10, 0, 3.5f, 1}, high[4] = {10, 30, 3.5f, 1};
    EXPECT_EQ(table->FindMonsterHit(low, 1.0f), -1);
    EXPECT_EQ(table->FindMonsterHit(low, 1.6f, high), 0);
    float nearest[4];
    table->NearestPoint(0, body, nearest);
    EXPECT_FLOAT_EQ(nearest[0], 10.0f);
}

// The player's upright body: a capsule tests as its sphere nearest the body's axis, a sphere as retail's.
TEST(CombatCapsules, ThePlayersBody) {
    float from[4] = {-10, 8, 0, 1}, to[4] = {10, 8, 0, 1};
    auto  table = Table(from, 1.0f, 1);
    float feet[4] = {0, 0, 0.5f, 1};
    EXPECT_EQ(table->CheckHitUser(feet, 1, 16.0f), -1) << "a sphere 10 away";
    table->SetEnd(0, to);
    EXPECT_EQ(table->CheckHitUser(feet, 1, 16.0f), 0) << "the capsule across the body at its middle";
    EXPECT_EQ(table->CheckHitUser(feet, 1, 6.0f), -1) << "passing above a shorter body (its top 6, the capsule 7 to 9)";
    float aside[4] = {0, 0, 3, 1};
    EXPECT_EQ(table->CheckHitUser(aside, 1, 16.0f), -1) << "3 to the side, the capsule's radius 1";
    EXPECT_EQ(table->CheckHitUser(aside, 1, 16.0f, 2.5f), 0) << "a body 2.5 around";
    // Across, above the head: its nearest sphere's height decides.
    float over_from[4] = {-10, 17.5f, 0, 1}, over_to[4] = {10, 17.5f, 0, 1};
    auto  over = Table(over_from, 1.0f, 1);
    over->SetEnd(0, over_to);
    EXPECT_EQ(over->CheckHitUser(feet, 1, 16.0f), -1) << "16.5 to 18.5, the head at 16";
    EXPECT_EQ(over->CheckHitUser(feet, 1, 17.0f), 0) << "a head at 17 reaches it";
}

// The monsters' document: `capsule` in place of `point`, written back as read.
TEST(CombatCapsules, AMonstersDocumentsCapsules) {
    const std::string id = dc::enemies::SpeciesId(0);
    const auto document = [&](const std::string &body) {
        return R"({"schema_version": 2, "kind": "combat_monsters", "monsters": {")" + id + R"(": {"body": [)" + body + "]}}}";
    };
    std::string why;
    ASSERT_TRUE(dc::combat::monsters::LoadMonstersText(document(R"({"capsule": ["bcol0", "bcol1"], "radius": 3})"), &why)) << why;
    const auto *species = dc::combat::monsters::Find(0);
    ASSERT_NE(species, nullptr);
    EXPECT_EQ((*species->body)[0].point, "bcol0");
    EXPECT_EQ((*species->body)[0].end, "bcol1");
    const nlohmann::json written = dc::combat::monsters::ToJson(*species);
    EXPECT_EQ(written["body"][0]["capsule"], nlohmann::json({"bcol0", "bcol1"}));
    EXPECT_FALSE(written["body"][0].contains("point"));
    EXPECT_FALSE(dc::combat::monsters::LoadMonstersText(document(R"({"capsule": ["bcol0"], "radius": 3})"))) << "two ends";
    EXPECT_FALSE(dc::combat::monsters::LoadMonstersText(document(R"({"point": "a", "capsule": ["a", "b"], "radius": 3})"))) << "one or the other";
}

// The actions' document: an attack's `capsules`, pairs of the weapon's points, with or without spheres.
TEST(CombatCapsules, AnActionsCapsules) {
    std::string why;
    ASSERT_TRUE(dc::combat::LoadActionsText(R"({"schema_version": 2, "kind": "combat_actions", "characters": {"toan": {"actions": [
        {"action": 4, "events": [{"type": "attack", "from": 5, "to": 8, "capsules": [["dcol0", "dcol1"]], "radius": 2.8}]}]}}})",
                                            &why))
        << why;
    const auto events = dc::combat::ActiveEvents(dc::combat::Character::Toan, false, 825.0f, [](int) { return std::optional(820.0f); });
    ASSERT_EQ(events.size(), 1u);
    EXPECT_TRUE(events[0]->points.empty());
    ASSERT_EQ(events[0]->capsules.size(), 1u);
    EXPECT_EQ(events[0]->capsules[0][1], "dcol1");
    EXPECT_FALSE(dc::combat::LoadActionsText(R"({"schema_version": 2, "kind": "combat_actions", "characters": {"toan": {"actions": [
        {"action": 4, "events": [{"type": "attack", "from": 5, "to": 8, "capsules": [["dcol0"]], "radius": 2.8}]}]}}})"));
    EXPECT_FALSE(dc::combat::LoadActionsText(R"({"schema_version": 2, "kind": "combat_actions", "characters": {"toan": {"actions": [
        {"action": 4, "events": [{"type": "attack", "from": 5, "to": 8, "radius": 2.8}]}]}}})"))
        << "neither points nor capsules";
}
