// Combat actions (combat/actions.hpp): an action's events placed at its first frame, their windows as retail's code compared, and the
// game's own document holding retail's attacks and sounds, frame for frame.

#include <gtest/gtest.h>

#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "combat/actions.hpp"

namespace {

using dc::combat::Character;
using dc::combat::Event;

std::string Shipped() {
    std::ifstream file(std::filesystem::path(__FILE__).parent_path().parent_path().parent_path() / "gameplay/combat/actions.json");
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

std::vector<const Event *> At(Character character, float time, const std::map<int, float> &starts) {
    return dc::combat::ActiveEvents(character, time, [&](int action) -> std::optional<float> {
        const auto found = starts.find(action);
        return found == starts.end() ? std::nullopt : std::optional(found->second);
    });
}

} // namespace

// An event's frames are its action's, from where the key table starts it: inclusive to `to`, short of `until`; an action the character
// hasn't plays nothing.
TEST(CombatActions, EventsArePlacedAtTheirActionsStart) {
    std::string why;
    ASSERT_TRUE(dc::combat::LoadActionsText(R"({"schema_version": 2, "kind": "combat_actions", "characters": {"toan": {"actions": [
        {"action": 4, "name": "swing", "events": [
            {"type": "attack", "from": 5, "to": 8, "points": ["dcol1"], "radius": 2.8, "attack": 0, "knockback": {"speed": 1.2, "decay": 0.2}},
            {"type": "sound", "from": 5, "until": 5.3, "sound": 400}]},
        {"action": 9, "events": [{"type": "sound", "from": 0, "to": 1, "sound": 1}]}]}}})",
                                            &why))
        << why;
    const std::map<int, float> starts = {{4, 820.0f}};
    EXPECT_TRUE(At(Character::Toan, 824.9f, starts).empty());
    const auto at = At(Character::Toan, 825.0f, starts);
    ASSERT_EQ(at.size(), 2u);
    EXPECT_EQ(at[0]->type, Event::Type::Attack);
    EXPECT_EQ(at[0]->radius, 2.8f);
    EXPECT_EQ(at[0]->knockback->speed, 1.2f);
    EXPECT_EQ(at[1]->sound, 400);
    EXPECT_EQ(At(Character::Toan, 828.0f, starts).size(), 1u) << "the attack to its last frame, included";
    EXPECT_TRUE(At(Character::Toan, 828.01f, starts).empty());
    EXPECT_EQ(At(Character::Toan, 825.29f, starts).size(), 2u);
    EXPECT_EQ(At(Character::Toan, 825.3f, starts).size(), 1u) << "the sound short of its until";
    EXPECT_TRUE(At(Character::Xiao, 825.0f, starts).empty());
}

// What isn't an actions' document is refused whole.
TEST(CombatActions, WhatIsntOneIsRefused) {
    for (const char *bad : {R"({"schema_version": 2, "kind": "combat_actions", "characters": {"tron": {"actions": []}}})",
                            R"({"schema_version": 2, "kind": "combat_actions", "characters": {"toan": {"actions": [{"events": []}]}}})",
                            R"({"schema_version": 2, "kind": "combat_actions", "characters": {"toan": {"actions": [{"action": 1, "events": [
                                {"type": "attack", "from": 5, "to": 4, "points": ["dcol1"], "radius": 1}]}]}}})",
                            R"({"schema_version": 2, "kind": "combat_actions", "characters": {"toan": {"actions": [{"action": 1, "events": [
                                {"type": "attack", "from": 1, "to": 4, "points": [], "radius": 1}]}]}}})",
                            R"({"schema_version": 2, "kind": "combat_actions", "characters": {"toan": {"actions": [{"action": 1, "events": [
                                {"type": "kick", "from": 1, "to": 4}]}]}}})",
                            R"({"schema_version": 2, "kind": "combat_actions", "characters": {"toan": {"actions": [{"action": 256, "events": []}]}}})",
                            R"({"schema_version": 2, "kind": "combat_actions", "characters": {"toan": {"actions": [{"action": 1, "events": [
                                {"type": "attack", "from": 1, "to": 4, "points": ["dcol1"], "radius": 1e39}]}]}}})",
                            R"({"schema_version": 2, "kind": "combat_actions", "characters": {"toan": {"actions": [{"action": 1, "events": [
                                {"type": "attack", "from": 1, "to": 4, "points": ["dcol1"], "radius": 1, "damage": 1e10}]}]}}})",
                            R"({"schema_version": 2, "kind": "combat_actions", "characters": {"toan": {"actions": [{"action": 1, "events": [
                                {"type": "attack", "from": 1, "to": 4, "points": ["dcol1"], "radius": 1, "attack": 10}]}]}}})",
                            R"({"schema_version": 2, "kind": "combat_actions", "characters": {"toan": {"actions": [{"action": 1, "events": [
                                {"type": "sound", "from": 1, "to": 4, "until": 5, "sound": 1}]}]}}})",
                            R"({"schema_version": 2, "kind": "combat_actions", "characters": {"toan": {"actions": [{"action": 1, "events": [
                                {"type": "sound", "from": 1, "to": 4, "sound": 1e20}]}]}}})",
                            R"({"schema_version": 1, "kind": "combat_actions", "characters": {}})"}) {
        std::string why;
        EXPECT_FALSE(dc::combat::LoadActionsText(bad, &why)) << bad;
        EXPECT_FALSE(why.empty());
    }
}

// The game's own document is retail's attacks and sounds (charakey.cpp's before the document), at every moment of the three melee
// characters' timelines: the same events in the same order, the same spheres, damage scales, attack numbers, knockback and sounds. The
// actions' starts are the characters' key tables (DC_MODEL_DATA, data set up from the disc; dun/mainchara/<model>.game.json).
TEST(CombatActions, TheGamesDocumentIsRetails) {
    const char *root = std::getenv("DC_MODEL_DATA");
    if (root == nullptr) {
        GTEST_SKIP() << "Set DC_MODEL_DATA to data set up from the disc, for the characters' key tables";
    }
    std::string why;
    ASSERT_TRUE(dc::combat::LoadActionsText(Shipped(), &why)) << why;
    struct Retail {
        bool             sound = false;
        float            from = 0, to = 0;
        bool             until = false;
        std::vector<std::string> points;
        float            radius = 0, damage = 1;
        int              attack = 0;
        std::optional<std::pair<float, float>> knockback;
        int              id = 0;
    };
    const auto attack = [](float from, float to, std::vector<std::string> points, float radius, float damage, int kind,
                           std::optional<std::pair<float, float>> knockback) {
        return Retail{false, from, to, false, std::move(points), radius, damage, kind, knockback, 0};
    };
    const auto sound = [](float from, float to, int id, bool until = false) { return Retail{true, from, to, until, {}, 0, 1, 0, {}, id}; };
    // Retail's, in its code's order: every attack, then every sound.
    const std::map<std::string, std::pair<Character, std::vector<Retail>>> retail = {
        {"c01d",
         {Character::Toan,
          {attack(825, 828.0f, {"dcol1"}, 2.8f, 1, 0, {{1.2f, 0.2f}}), attack(833, 835, {"dcol1"}, 5.3f, 1, 0, {{1.2f, 0.2f}}),
           attack(842, 844.0f, {"dcol1"}, 6.2f, 1, 0, {{1.5f, 0.3f}}), attack(851, 854, {"dcol1"}, 6.2f, 1, 0, {{2.0f, 0.4f}}),
           attack(862, 866, {"dcol1"}, 6.2f, 1.8f, 0, {{3.0f, 0.3f}}), attack(193.0f, 196.0f, {"dcol1"}, 6.0f, 1.5f, 2, {{3.0f, 0.3f}}),
           attack(720.0f, 722, {"dcol1"}, 12.0f, 1.5f, 3, {{3.0f, 0.3f}}), sound(825, 825.3f, 0x190), sound(833, 833.3f, 0x191),
           sound(842, 842.3f, 0x190), sound(852.0f, 852.3f, 0x190), sound(864.0f, 864.3f, 0x191), sound(193.0f, 193.3f, 0x191),
           sound(717, 717.3f, 0x191), sound(825, 825.3f, 0x1A4), sound(833, 833.3f, 0x1A5), sound(842, 842.3f, 0x1A5),
           sound(852.0f, 852.3f, 0x1A4), sound(864.0f, 864.3f, 0x1A6)}}},
        {"c10b",
         {Character::Ungaga,
          {attack(674, 677, {"dcol0", "dcol1"}, 6.0f, 1, 0, {{1.2f, 0.1f}}), attack(686, 692.0f, {"dcol0", "dcol1"}, 6.0f, 1, 0, {{1.5f, 0.1f}}),
           attack(700.0f, 704.0f, {"dcol0", "dcol1"}, 6.0f, 1, 0, {{2.0f, 0.1f}}), sound(675, 675.3f, 0x1A4), sound(687, 687.3f, 0x1A5),
           sound(700.0f, 700.3f, 0x1A5)}}},
        {"c06b",
         {Character::Goro,
          {attack(99.0f, 102.0f, {"dcol0"}, 5.0f, 1, 0, {{2.5f, 0.1f}}), attack(462.0f, 482.0f, {"dcol0"}, 5.0f, 1.5f, 1, std::nullopt),
           sound(98.0f, 98.3f, 420, true), sound(471, 471.4f, 421, true), sound(471, 471.4f, 402, true), sound(478.0f, 478.4f, 402, true),
           sound(481, 481.4f, 403, true)}}},
    };
    for (const auto &[model, entry] : retail) {
        const auto &[character, events] = entry;
        std::ifstream  file(std::filesystem::path(root) / std::format("dun/mainchara/{}.game.json", model));
        const auto     document = nlohmann::json::parse(file);
        std::map<int, float> starts;
        int                  number = 0;
        for (const auto &command : document.at("profiles").at("base").at("commands")) {
            if (command.at("command") == "KEY") {
                starts[number++] = command.at("args").at(1).at("value").get<float>();
            }
        }
        ASSERT_FALSE(starts.empty()) << model;
        // Every moment a window opens or closes, a hair either side, and a tenth of a frame apart along the whole timeline.
        std::vector<float> moments;
        for (const Retail &event : events) {
            for (const float at : {event.from, event.to}) {
                moments.insert(moments.end(), {at, std::nextafter(at, 0.0f), std::nextafter(at, 2000.0f)});
            }
        }
        for (int tenth = 0; tenth < 10000; tenth++) {
            moments.push_back(static_cast<float>(tenth) / 10.0f);
        }
        std::size_t checked = 0;
        for (const float time : moments) {
            std::vector<const Retail *> expected;
            for (const bool sounds : {false, true}) {
                for (const Retail &event : events) {
                    if (event.sound == sounds && time >= event.from && (event.until ? time < event.to : time <= event.to)) {
                        expected.push_back(&event);
                    }
                }
            }
            const auto got = At(character, time, starts);
            // The document keeps an action's sounds with its attack; the attacks and the sounds each come in retail's order.
            std::vector<const Event *> attacks, sounds;
            for (const Event *event : got) {
                (event->type == Event::Type::Sound ? sounds : attacks).push_back(event);
            }
            std::vector<const Event *> ordered = attacks;
            ordered.insert(ordered.end(), sounds.begin(), sounds.end());
            ASSERT_EQ(ordered.size(), expected.size()) << model << " at " << time;
            for (std::size_t i = 0; i < ordered.size(); i++) {
                const Event  &mine = *ordered[i];
                const Retail &theirs = *expected[i];
                EXPECT_EQ(mine.type == Event::Type::Sound, theirs.sound) << model << " at " << time;
                if (theirs.sound) {
                    EXPECT_EQ(mine.sound, theirs.id) << model << " at " << time;
                    continue;
                }
                EXPECT_EQ(mine.points, theirs.points) << model << " at " << time;
                EXPECT_EQ(mine.radius, theirs.radius) << model << " at " << time;
                EXPECT_EQ(mine.damage, theirs.damage) << model << " at " << time;
                EXPECT_EQ(mine.attack, theirs.attack) << model << " at " << time;
                ASSERT_EQ(mine.knockback.has_value(), theirs.knockback.has_value()) << model << " at " << time;
                if (theirs.knockback) {
                    EXPECT_EQ(mine.knockback->speed, theirs.knockback->first) << model << " at " << time;
                    EXPECT_EQ(mine.knockback->decay, theirs.knockback->second) << model << " at " << time;
                }
            }
            checked++;
        }
        EXPECT_GT(checked, 10000u) << model;
    }
}
