// Combat actions (combat/actions.hpp): an action's events placed at its first frame, their windows as retail's code compared, and the
// game's own document holding retail's attacks, shots, sounds, trails, moves, leaps, shakes and wear, frame for frame.

#include <gtest/gtest.h>

#include <array>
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

std::vector<const Event *> At(Character character, float time, const std::map<int, float> &starts, bool aimed = false) {
    return dc::combat::ActiveEvents(character, aimed, time, [&](int action) -> std::optional<float> {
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

// An event may start just after `after`; an aimed view's events are its own track, placed by its own key table; Ruby's charge is a
// condition the game reads as it plays them.
TEST(CombatActions, AfterAndTheAimedView) {
    std::string why;
    ASSERT_TRUE(dc::combat::LoadActionsText(R"({"schema_version": 2, "kind": "combat_actions", "characters": {
        "xiao": {"actions": [{"action": 13, "events": [{"type": "shot", "shot": "pebble", "after": 0, "until": 1, "point": "eff30", "speed": 5}]}],
                 "aimed_actions": [{"action": 13, "events": [{"type": "wear", "after": 1, "until": 1.5, "amount": 1}]}]},
        "ruby": {"actions": [{"action": 16, "events": [{"type": "end_charge_glow", "from": 11, "until": 12.5, "charge": "full"}]}]}}})",
                                            &why))
        << why;
    EXPECT_TRUE(At(Character::Xiao, 251.0f, {{13, 251.0f}}).empty()) << "not at after itself";
    ASSERT_EQ(At(Character::Xiao, 251.5f, {{13, 251.0f}}).size(), 1u);
    EXPECT_EQ(At(Character::Xiao, 251.5f, {{13, 251.0f}})[0]->shot, dc::combat::Shot::Pebble);
    EXPECT_TRUE(At(Character::Xiao, 251.5f, {{13, 251.0f}}, true).empty()) << "the aimed view's track is its own";
    ASSERT_EQ(At(Character::Xiao, 21.25f, {{13, 20.0f}}, true).size(), 1u);
    EXPECT_EQ(At(Character::Xiao, 21.25f, {{13, 20.0f}}, true)[0]->type, Event::Type::Wear);
    ASSERT_EQ(At(Character::Ruby, 216.0f, {{16, 205.0f}}).size(), 1u);
    EXPECT_EQ(At(Character::Ruby, 216.0f, {{16, 205.0f}})[0]->charge, dc::combat::Charge::Full);
}

// A body's pivot: its joint, the most it tilts and its level, those two by default 30 degrees and retail's lock-on height.
TEST(CombatActions, ABodysPivot) {
    std::string why;
    ASSERT_TRUE(dc::combat::LoadActionsText(R"({"schema_version": 2, "kind": "combat_actions", "characters": {
        "toan": {"body": {"height": 16, "pivot": {"point": "jnt2_1"}}},
        "goro": {"body": {"height": 16, "pivot": {"point": "jnt4_1", "most": 20, "level": -3}}}}})",
                                            &why))
        << why;
    const auto toan = dc::combat::BodyOf(Character::Toan);
    ASSERT_TRUE(toan && toan->pivot);
    EXPECT_EQ(toan->pivot->point, "jnt2_1");
    EXPECT_EQ(toan->pivot->most, 30.0f);
    EXPECT_EQ(toan->pivot->level, 8.0f);
    const auto goro = dc::combat::BodyOf(Character::Goro);
    EXPECT_EQ(goro->pivot->most, 20.0f);
    EXPECT_EQ(goro->pivot->level, -3.0f);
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
                            R"({"schema_version": 2, "kind": "combat_actions", "characters": {"toan": {"actions": [{"action": 1, "events": [
                                {"type": "sound", "from": 1, "after": 1, "to": 4, "sound": 1}]}]}}})",
                            R"({"schema_version": 2, "kind": "combat_actions", "characters": {"toan": {"actions": [{"action": 1, "events": [
                                {"type": "sound", "to": 4, "sound": 1}]}]}}})",
                            R"({"schema_version": 2, "kind": "combat_actions", "characters": {"toan": {"actions": [], "aimed_actions": []}}})",
                            R"({"schema_version": 2, "kind": "combat_actions", "characters": {"toan": {"actions": [{"action": 1, "events": [
                                {"type": "wear", "from": 1, "to": 4, "amount": 1, "charge": "full"}]}]}}})",
                            R"({"schema_version": 2, "kind": "combat_actions", "characters": {"ruby": {"actions": [{"action": 1, "events": [
                                {"type": "wear", "from": 1, "to": 4, "amount": 1, "charge": "most"}]}]}}})",
                            R"({"schema_version": 2, "kind": "combat_actions", "characters": {"toan": {"actions": [{"action": 1, "events": [
                                {"type": "trail", "from": 1, "to": 4, "hold": 8, "fade": 0, "fade_out": 64}]}]}}})",
                            R"({"schema_version": 2, "kind": "combat_actions", "characters": {"toan": {"actions": [{"action": 1, "events": [
                                {"type": "trail", "from": 1, "to": 4, "hold": 8.5, "fade": 32, "fade_out": 64}]}]}}})",
                            R"({"schema_version": 2, "kind": "combat_actions", "characters": {"toan": {"actions": [{"action": 1, "events": [
                                {"type": "move", "from": 1, "to": 4, "power": 1e9, "decay": 0}]}]}}})",
                            R"({"schema_version": 2, "kind": "combat_actions", "characters": {"toan": {"actions": [{"action": 1, "events": [
                                {"type": "shake", "from": 1, "to": 4, "height": 2, "decay": 0.1, "frames": 1e6}]}]}}})",
                            R"({"schema_version": 2, "kind": "combat_actions", "characters": {"toan": {"actions": [{"action": 1, "events": [
                                {"type": "leap", "from": 1, "to": 4, "gravity": 0, "frames": 40}]}]}}})",
                            R"({"schema_version": 2, "kind": "combat_actions", "characters": {"toan": {"actions": [{"action": 1, "events": [
                                {"type": "shot", "shot": "arrow", "from": 1, "to": 4}]}]}}})",
                            R"({"schema_version": 2, "kind": "combat_actions", "characters": {"toan": {"actions": [{"action": 1, "events": [
                                {"type": "shot", "shot": "pebble", "from": 1, "to": 4, "speed": 5}]}]}}})",
                            R"({"schema_version": 2, "kind": "combat_actions", "characters": {"toan": {"actions": [{"action": 1, "events": [
                                {"type": "shot", "shot": "spell", "from": 1, "to": 4}]}]}}})",
                            R"({"schema_version": 2, "kind": "combat_actions", "characters": {"ruby": {"actions": [{"action": 1, "events": [
                                {"type": "shot", "shot": "spell", "from": 1, "to": 4, "twin": "yes"}]}]}}})",
                            R"({"schema_version": 2, "kind": "combat_actions", "characters": {"goro": {"actions": [{"action": 1, "events": [
                                {"type": "end_charge_glow", "from": 1, "to": 4}]}]}}})",
                            R"({"schema_version": 2, "kind": "combat_actions", "characters": {"toan": {"actions": [{"action": 1, "events": [
                                {"type": "attack", "from": 1, "to": 4, "points": ["dcol1"], "radius": 1, "knockback": {"speed": 1e9, "decay": 0}}]}]}}})",
                            R"({"schema_version": 2, "kind": "combat_actions", "characters": {"toan": {"actions": [{"action": 1, "events": [
                                {"type": "sound", "from": 1, "to": 4, "in_action": 1, "sound": 1}]}]}}})",
                            R"({"schema_version": 2, "kind": "combat_actions", "characters": {"toan": {"body": {"height": 0}}}})",
                            R"({"schema_version": 2, "kind": "combat_actions", "characters": {"toan": {"body": {"height": 16, "radius": 1000}}}})",
                            R"({"schema_version": 2, "kind": "combat_actions", "characters": {"toan": {"body": {"height": 16, "pivot": {"most": 30}}}}})",
                            R"({"schema_version": 2, "kind": "combat_actions", "characters": {"toan": {"body": {"height": 16, "pivot": {"point": "jnt2_1", "most": 90}}}}})",
                            R"({"schema_version": 1, "kind": "combat_actions", "characters": {}})"}) {
        std::string why;
        EXPECT_FALSE(dc::combat::LoadActionsText(bad, &why)) << bad;
        EXPECT_FALSE(why.empty());
    }
}

// The game's own document is retail's timing (charakey.cpp's and dun/gameloop.cpp's before the document), at every moment of the
// characters' timelines, in both views and either charge: the same events, each kind in retail's order (the fights check the order across
// kinds, tools/harness/fight.py), with the same spheres (Toan's made capsules along his blade, the one drift), damage scales, attack
// numbers, knockback, sounds, trails, moves, leaps, shakes, shots and wear. The actions' starts are the characters' key tables (DC_MODEL_DATA, data set up from the disc;
// dun/mainchara/<model>.game.json, its base profile, and hand_up for the aimed view's hands).
TEST(CombatActions, TheGamesDocumentIsRetails) {
    const char *root = std::getenv("DC_MODEL_DATA");
    if (root == nullptr) {
        GTEST_SKIP() << "Set DC_MODEL_DATA to data set up from the disc, for the characters' key tables";
    }
    std::string why;
    ASSERT_TRUE(dc::combat::LoadActionsText(Shipped(), &why)) << why;
    using Type = Event::Type;
    using dc::combat::Charge;
    using dc::combat::Shot;
    struct Retail {
        Type                                    type = Type::Attack;
        float                                   from = 0, to = 0;
        bool                                    after = false, until = false;
        bool                                    in_action = false;
        Charge                                  charge = Charge::Any;
        std::vector<std::string>                points = {};
        std::vector<std::array<std::string, 2>> capsules = {};
        float                                   radius = 0, damage = 1;
        int                                     attack = 0;
        std::optional<std::pair<float, float>>  knockback = {};
        int                                     sound = 0;
        int                                     hold = 0;
        float                                   fade = 0, fade_out = 0, power = 0, power_decay = 0, shake = 0, shake_decay = 0;
        int                                     shake_frames = 0;
        float                                   gravity = 0, leap_frames = 0, wear = 0;
        Shot                                    shot = Shot::Pebble;
        float                                   speed = 0;
        bool                                    twin = false;
    };
    const auto attack = [](float from, float to, std::vector<std::string> points, float radius, float damage, int kind,
                           std::optional<std::pair<float, float>> knockback) {
        return Retail{.from = from, .to = to, .points = std::move(points), .radius = radius, .damage = damage, .attack = kind, .knockback = knockback};
    };
    // Toan's: retail's sphere at the blade's tip, made the capsule from its hilt to its tip at the same radius (the owner's drift,
    // 2026-12-07, docs/COMBAT_ACTIONS.md "Capsules"): it reaches all the sphere did, and what the blade passes through.
    const auto blade = [&](float from, float to, float radius, float damage, int kind, std::optional<std::pair<float, float>> knockback) {
        Retail event = attack(from, to, {}, radius, damage, kind, knockback);
        event.capsules = {{"dcol0", "dcol1"}};
        return event;
    };
    const auto sound = [](float from, float to, int id, bool until = false) {
        return Retail{.type = Type::Sound, .from = from, .to = to, .until = until, .sound = id};
    };
    const auto trail = [](float from, float to, int hold, float fade, float fade_out) {
        return Retail{.type = Type::Trail, .from = from, .to = to, .hold = hold, .fade = fade, .fade_out = fade_out};
    };
    const auto move = [](float from, float to, float power, float decay) {
        return Retail{.type = Type::Move, .from = from, .to = to, .power = power, .power_decay = decay};
    };
    const auto shake = [](float from, float to, float height, float decay, int frames) {
        return Retail{.type = Type::Shake, .from = from, .to = to, .until = true, .shake = height, .shake_decay = decay, .shake_frames = frames};
    };
    // A window as retail's code wrote it, and a charge.
    const auto at = [](Retail event, bool after, bool until, Charge charge = Charge::Any) {
        event.after = after;
        event.until = until;
        event.charge = charge;
        return event;
    };
    // Retail ran it inside its action's block (`if (BtActStatus.action_no == N)`): only while the logic is in that action.
    const auto gated = [](Retail event) {
        event.in_action = true;
        return event;
    };
    const auto wear = [](float from, float to, float amount) { return Retail{.type = Type::Wear, .from = from, .to = to, .wear = amount}; };
    const auto spell = [](float from, float to, float damage, bool twin) {
        return Retail{.type = Type::Shot, .from = from, .to = to, .damage = damage, .shot = Shot::Spell, .twin = twin};
    };
    const auto glow = [](float from, float to) { return Retail{.type = Type::EndChargeGlow, .from = from, .to = to}; };
    const auto xiao = [&](float after, float until, float speed) {
        std::vector<Retail> events{at(sound(after, until, 401), true, true), at(sound(after, until, 421), true, true),
                                   at(Retail{.type = Type::Shot, .from = after, .to = until, .points = {"eff30"}, .shot = Shot::Pebble,
                                             .speed = speed},
                                      true, true),
                                   at(wear(after, until, 1.0f), true, true)};
        for (Retail &event : events) {
            event = gated(event);
        }
        return events;
    };
    const auto ruby = [&](float full_until) {
        std::vector<Retail> events{
            at(spell(128.0f, 128.3f, 1.0f, false), false, true), at(wear(128.0f, 128.3f, 0.8f), false, true),
            at(sound(128.0f, 128.3f, 400), false, true), at(sound(128.0f, 128.3f, 420), false, true),
            at(glow(216.0f, 217.5f), false, true, Charge::Full), at(spell(216.0f, full_until, 2.2f, true), false, true, Charge::Full),
            at(wear(216.0f, full_until, 1.8f), false, true, Charge::Full), at(sound(216.0f, full_until, 400), false, true, Charge::Full),
            at(sound(216.0f, full_until, 422), false, true, Charge::Full), at(glow(216.5f, 217.5f), false, true, Charge::Short),
            at(spell(216.5f, 216.9f, 1.5f, false), false, true, Charge::Short), at(wear(216.5f, 216.9f, 1.2f), false, true, Charge::Short),
            at(sound(216.5f, 216.9f, 400), false, true, Charge::Short), at(sound(216.5f, 216.9f, 422), false, true, Charge::Short)};
        for (Retail &event : events) {
            event = gated(event);
        }
        return events;
    };
    struct Track {
        std::string         model;
        bool                aimed;
        Character           character;
        std::vector<Retail> events;
    };
    const std::vector<Track> retail = {
        {"c01d",
         false,
         Character::Toan,
         {blade(825, 828.0f, 2.8f, 1, 0, {{1.2f, 0.2f}}), blade(833, 835, 5.3f, 1, 0, {{1.2f, 0.2f}}),
          blade(842, 844.0f, 6.2f, 1, 0, {{1.5f, 0.3f}}), blade(851, 854, 6.2f, 1, 0, {{2.0f, 0.4f}}),
          blade(862, 866, 6.2f, 1.8f, 0, {{3.0f, 0.3f}}), blade(193.0f, 196.0f, 6.0f, 1.5f, 2, {{3.0f, 0.3f}}),
          blade(720.0f, 722, 12.0f, 1.5f, 3, {{3.0f, 0.3f}}), sound(825, 825.3f, 0x190), sound(833, 833.3f, 0x191),
          sound(842, 842.3f, 0x190), sound(852.0f, 852.3f, 0x190), sound(864.0f, 864.3f, 0x191), sound(193.0f, 193.3f, 0x191),
          sound(717, 717.3f, 0x191), sound(825, 825.3f, 0x1A4), sound(833, 833.3f, 0x1A5), sound(842, 842.3f, 0x1A5),
          sound(852.0f, 852.3f, 0x1A4), sound(864.0f, 864.3f, 0x1A6), gated(move(820.0f, 820.5f, 0.17f, 0.0f)),
          gated(trail(824.0f, 825, 8, 32.0f, 64.0f)), gated(trail(832.0f, 833, 0xA, 32.0f, 32.0f)), gated(trail(841, 841.5f, 8, 32.0f, 64.0f)),
          gated(trail(849, 849.5f, 0xA, 32.0f, 32.0f)), gated(move(867.5f, 868.0f, 0.0f, 0.0f)), gated(trail(861, 861.5f, 0xE, 24.0f, 32.0f)),
          gated(trail(720.0f, 720.5f, 0x1E, 28.0f, 16.0f)),
          gated(at(Retail{.type = Type::Leap, .from = 187.0f, .to = 188.0f, .gravity = 0.1f, .leap_frames = 40.0f}, false, true))}},
        {"c10b",
         false,
         Character::Ungaga,
         {attack(674, 677, {"dcol0", "dcol1"}, 6.0f, 1, 0, {{1.2f, 0.1f}}), attack(686, 692.0f, {"dcol0", "dcol1"}, 6.0f, 1, 0, {{1.5f, 0.1f}}),
          attack(700.0f, 704.0f, {"dcol0", "dcol1"}, 6.0f, 1, 0, {{2.0f, 0.1f}}), sound(675, 675.3f, 0x1A4), sound(687, 687.3f, 0x1A5),
          sound(700.0f, 700.3f, 0x1A5), trail(674, 674.5f, 0x10, 16.0f, 64.0f), trail(686, 686.5f, 0x10, 16.0f, 64.0f),
          trail(699, 699.5f, 0x10, 16.0f, 64.0f), gated(move(679, 679.5f, 0.25f, 0.0f)), gated(move(699, 699.5f, 0.0f, 0.0f))}},
        {"c06b",
         false,
         Character::Goro,
         {attack(99.0f, 102.0f, {"dcol0"}, 5.0f, 1, 0, {{2.5f, 0.1f}}), attack(462.0f, 482.0f, {"dcol0"}, 5.0f, 1.5f, 1, std::nullopt),
          sound(98.0f, 98.3f, 420, true), sound(471, 471.4f, 421, true), sound(471, 471.4f, 402, true), sound(478.0f, 478.4f, 402, true),
          sound(481, 481.4f, 403, true),
          at(Retail{.type = Type::Shot, .from = 482.0f, .to = 482.4f, .points = {"dcol0"}, .damage = 1.2f, .knockback = {{2.5f, 0.1f}},
                    .shot = Shot::Shockwave},
             false, true),
          shake(482.0f, 482.4f, 8.0f, 0.1f, 30), shake(103.0f, 103.4f, 2.0f, 0.01f, 20), gated(move(94.5f, 95.0f, 0.25f, 0.01f))}},
        {"c04b", false, Character::Xiao, xiao(251.0f, 252.0f, 5.0f)},
        {"c04b", true, Character::Xiao, xiao(21.0f, 21.5f, 3.5f)},
        {"c05a", false, Character::Ruby, ruby(216.4f)},
        {"c05a", true, Character::Ruby, ruby(216.3f)},
    };
    const auto same = [](const Event &mine, const Retail &theirs) {
        if (mine.type != theirs.type || mine.charge != theirs.charge || mine.in_action != theirs.in_action) {
            return false;
        }
        switch (theirs.type) {
            case Type::Attack:
                return mine.points == theirs.points && mine.capsules == theirs.capsules && mine.radius == theirs.radius && mine.damage == theirs.damage &&
                       mine.attack == theirs.attack && mine.knockback.has_value() == theirs.knockback.has_value() &&
                       (!theirs.knockback ||
                        (mine.knockback->speed == theirs.knockback->first && mine.knockback->decay == theirs.knockback->second));
            case Type::Sound:
                return mine.sound == theirs.sound;
            case Type::Trail:
                return mine.hold == theirs.hold && mine.fade == theirs.fade && mine.fade_out == theirs.fade_out;
            case Type::Move:
                return mine.power == theirs.power && mine.power_decay == theirs.power_decay;
            case Type::Shake:
                return mine.shake == theirs.shake && mine.shake_decay == theirs.shake_decay && mine.shake_frames == theirs.shake_frames;
            case Type::Leap:
                return mine.gravity == theirs.gravity && mine.leap_frames == theirs.leap_frames;
            case Type::Wear:
                return mine.wear == theirs.wear;
            case Type::Shot:
                return mine.shot == theirs.shot && mine.points == theirs.points && mine.damage == theirs.damage && mine.speed == theirs.speed &&
                       mine.twin == theirs.twin && mine.knockback.has_value() == theirs.knockback.has_value() &&
                       (!theirs.knockback ||
                        (mine.knockback->speed == theirs.knockback->first && mine.knockback->decay == theirs.knockback->second));
            case Type::EndChargeGlow:
                return true;
            case Type::Armor:
            case Type::Invincible:
                return false; // the port's own (docs/COMBAT_FRAMEWORK.md, "Armour"): retail's tracks hold none
        }
        return false;
    };
    for (const Track &track : retail) {
        const std::string name = std::format("{}{}", track.model, track.aimed ? " aimed" : "");
        std::ifstream     file(std::filesystem::path(root) / std::format("dun/mainchara/{}.game.json", track.model));
        const auto        document = nlohmann::json::parse(file);
        std::map<int, float> starts;
        int                  number = 0;
        for (const auto &command : document.at("profiles").at(track.aimed ? "hand_up" : "base").at("commands")) {
            if (command.at("command") == "KEY") {
                starts[number++] = command.at("args").at(1).at("value").get<float>();
            }
        }
        ASSERT_FALSE(starts.empty()) << name;
        // Every moment a window opens or closes, a hair either side, and a tenth of a frame apart along the whole timeline.
        std::vector<float> moments;
        for (const Retail &event : track.events) {
            for (const float edge : {event.from, event.to}) {
                moments.insert(moments.end(), {edge, std::nextafter(edge, 0.0f), std::nextafter(edge, 2000.0f)});
            }
        }
        for (int tenth = 0; tenth < 10000; tenth++) {
            moments.push_back(static_cast<float>(tenth) / 10.0f);
        }
        std::size_t checked = 0;
        for (const float time : moments) {
            for (const bool full : {false, true}) {
                const auto plays = [&](Charge charge) { return charge == Charge::Any || (charge == Charge::Full) == full; };
                const auto got = At(track.character, time, starts, track.aimed);
                for (const Type type : {Type::Attack, Type::Sound, Type::Trail, Type::Move, Type::Shake, Type::Leap, Type::Wear, Type::Shot,
                                        Type::EndChargeGlow}) {
                    std::vector<const Retail *> expected;
                    for (const Retail &event : track.events) {
                        if (event.type == type && plays(event.charge) && (event.after ? time > event.from : time >= event.from) &&
                            (event.until ? time < event.to : time <= event.to)) {
                            expected.push_back(&event);
                        }
                    }
                    std::vector<const Event *> mine;
                    for (const Event *event : got) {
                        if (event->type == type && plays(event->charge)) {
                            mine.push_back(event);
                        }
                    }
                    ASSERT_EQ(mine.size(), expected.size()) << name << " at " << time << (full ? " charged" : "");
                    for (std::size_t i = 0; i < mine.size(); i++) {
                        EXPECT_TRUE(same(*mine[i], *expected[i])) << name << " at " << time << " event " << i;
                    }
                }
            }
            checked++;
        }
        EXPECT_GT(checked, 10000u) << name;
    }
    // The bodies: retail's heights, and its line (radius 0).
    const std::array<float, 6> heights = {16.0f, 14.0f, 16.0f, 16.0f, 18.0f, 15.0f};
    for (int character = 0; character < 6; character++) {
        const auto body = dc::combat::BodyOf(static_cast<Character>(character));
        ASSERT_TRUE(body.has_value()) << character;
        EXPECT_EQ(body->height, heights[static_cast<std::size_t>(character)]) << character;
        EXPECT_EQ(body->radius, 0.0f) << character;
    }
    // The pivots (the owner's addition, 2026-12-07): the melee characters' chests, from retail's lock-on height; Xiao keeps retail's
    // own look, Ruby and Osmond aim their shots.
    const std::array<const char *, 6> pivots = {"jnt2_1", nullptr, "jnt4_1", nullptr, "jnt27_1", nullptr};
    for (int character = 0; character < 6; character++) {
        const auto body = dc::combat::BodyOf(static_cast<Character>(character));
        const char *joint = pivots[static_cast<std::size_t>(character)];
        ASSERT_EQ(body->pivot.has_value(), joint != nullptr) << character;
        if (joint != nullptr) {
            EXPECT_EQ(body->pivot->point, joint);
            EXPECT_EQ(body->pivot->most, 30.0f);
            EXPECT_EQ(body->pivot->level, 8.0f);
        }
    }
    // The logic retail timed by its frames, now from its action's start (game/action_events.hpp, InAction): Goro's charge from his
    // swing's 95 to 95.5, Ruby's from her spell's 126 to short of 126.3.
    std::ifstream goro(std::filesystem::path(root) / "dun/mainchara/c06b.game.json");
    std::ifstream ruby_file(std::filesystem::path(root) / "dun/mainchara/c05a.game.json");
    std::ifstream ruby_hands(std::filesystem::path(root) / "dun/mainchara/c05a.game.json");
    const auto    start = [](std::ifstream &file, int action, const char *profile = "base") {
        int number = 0;
        for (const auto &command : nlohmann::json::parse(file).at("profiles").at(profile).at("commands")) {
            if (command.at("command") == "KEY" && number++ == action) {
                return command.at("args").at(1).at("value").get<float>();
            }
        }
        return -1.0f;
    };
    const float goro_swing = start(goro, 36);
    EXPECT_EQ(dc::combat::Placed(goro_swing, 5.0), 95.0f);
    EXPECT_EQ(dc::combat::Placed(goro_swing, 5.5), 95.5f);
    const float ruby_spell = start(ruby_file, 11);
    EXPECT_EQ(dc::combat::Placed(ruby_spell, 6.0), 126.0f);
    EXPECT_EQ(dc::combat::Placed(ruby_spell, 6.3), 126.3f);
    // Her charge starts in the aimed view too, its hands' time against the same 126 retail compared with.
    const float ruby_hands_spell = start(ruby_hands, 11, "hand_up");
    EXPECT_EQ(dc::combat::Placed(ruby_hands_spell, 6.0), 126.0f);
    EXPECT_EQ(dc::combat::Placed(ruby_hands_spell, 6.3), 126.3f);
}
