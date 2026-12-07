// Monsters' combat spheres by document (combat/monsters.hpp) and the script walk their export reads them by
// (convert/model_scripts.hpp, ProgramExtensionCalls): a document's lists, its limits, its entry written back as read; and a compiled
// script's extension calls found in its programs' order with their constants folded.

#include <gtest/gtest.h>

#include <cstdint>
#include <cstring>
#include <set>
#include <string>
#include <vector>

#include "combat/monsters.hpp"
#include "enemies/species.hpp"
#include "model_scripts.hpp"

namespace {

using noktus::convert::ScriptConstant;

// A compiled script of two functions: program 1's, and one it calls twice. The header and the program table, then the code, its string
// and the functions' blocks (each the code's offset of its first instruction, then its frame).
std::vector<unsigned char> Script() {
    constexpr std::int32_t kCode = 36; // after the 28-byte header and the one program entry
    const auto             bits = [](float value) {
        std::int32_t out = 0;
        std::memcpy(&out, &value, sizeof out);
        return out;
    };
    constexpr std::int32_t kProgramBytes = 22 * 12, kCalledBytes = 5 * 12;
    constexpr std::int32_t kString = kProgramBytes + kCalledBytes, kCalledBlock = kString + 8, kProgramBlock = kCalledBlock + 16;
    const std::vector<std::int32_t> code = {
        // A damage sphere: its number, then its arguments as pushed.
        3, 1, 131, 3, 3, kString, 3, 2, bits(2.5f), 3, 1, 10, 3, 2, bits(20.5f), 21, 5, 0,
        // Its parameters: flags 0 | 1024, kind -(-3).
        3, 1, 132, 3, 1, 120, 3, 1, 0, 3, 1, 1024, 25, 0, 0, 3, 1, -3, 11, 0, 0, 21, 4, 0,
        // The function, called twice.
        19, 0, kCalledBlock, 19, 0, kCalledBlock,
        // A move sphere whose name is a variable's, a conditional jump to the next instruction, the end.
        3, 1, 136, 1, 0, 0, 3, 2, bits(5.0f), 21, 3, 0, 17, 21 * 12, 0, 15, 0, 0,
        // The called function: a guard window.
        3, 1, 244, 3, 2, bits(2.0f), 3, 2, bits(18.0f), 21, 3, 0, 15, 0, 0};
    std::vector<unsigned char> bytes(kCode, 0);
    std::memcpy(bytes.data(), "STB", 4);
    const auto word = [&](std::size_t at, std::int32_t value) { std::memcpy(bytes.data() + at, &value, 4); };
    word(4, kCode + kProgramBlock);
    word(8, kCode);
    word(12, 28);
    word(16, 1);
    word(28, 1);
    word(32, kCode + kProgramBlock);
    const auto append = [&](const std::vector<std::int32_t> &words) {
        const std::size_t at = bytes.size();
        bytes.resize(at + words.size() * 4);
        std::memcpy(bytes.data() + at, words.data(), words.size() * 4);
    };
    append(code);
    const char name[8] = "dcol0";
    bytes.insert(bytes.end(), name, name + 8);
    append({kProgramBytes, 0, 0, 0}); // the called function's block
    append({0, 0, 0, 0});             // program 1's
    return bytes;
}

// A script whose program 1 calls a function that calls itself after a guard window; or, with `bad`, calls past the script's end.
std::vector<unsigned char> Recursive(bool bad) {
    constexpr std::int32_t kCode = 36;
    constexpr std::int32_t kProgramBytes = 2 * 12, kCalledBytes = 6 * 12;
    constexpr std::int32_t kCalledBlock = kProgramBytes + kCalledBytes, kProgramBlock = kCalledBlock + 16;
    float                  one = 1.0f, two = 2.0f;
    std::int32_t           one_bits = 0, two_bits = 0;
    std::memcpy(&one_bits, &one, 4);
    std::memcpy(&two_bits, &two, 4);
    const std::vector<std::int32_t> code = {19, 0, bad ? 100000 : kCalledBlock, 15, 0, 0,
                                            3, 1, 244, 3, 2, one_bits, 3, 2, two_bits, 21, 3, 0, 19, 0, kCalledBlock, 15, 0, 0};
    std::vector<unsigned char> bytes(kCode, 0);
    std::memcpy(bytes.data(), "STB", 4);
    const auto word = [&](std::size_t at, std::int32_t value) { std::memcpy(bytes.data() + at, &value, 4); };
    word(4, kCode + kProgramBlock);
    word(8, kCode);
    word(12, 28);
    word(16, 1);
    word(28, 1);
    word(32, kCode + kProgramBlock);
    const auto append = [&](const std::vector<std::int32_t> &words) {
        const std::size_t at = bytes.size();
        bytes.resize(at + words.size() * 4);
        std::memcpy(bytes.data() + at, words.data(), words.size() * 4);
    };
    append(code);
    append({kProgramBytes, 0, 0, 0});
    append({0, 0, 0, 0});
    return bytes;
}

} // namespace

// Each extension call named, its arguments as pushed and folded (or'ed, negated), the called function walked where it's called, in
// program order.
TEST(CombatMonsters, AScriptsCallsAreFoundWithTheirConstants) {
    const std::vector<unsigned char> bytes = Script();
    const noktus::convert::ExtensionCalls calls = noktus::convert::ProgramExtensionCalls(bytes, {131, 132, 136, 244});
    ASSERT_EQ(calls.calls.size(), 5u);
    EXPECT_EQ(calls.calls[0].extension, 131);
    EXPECT_EQ(calls.calls[0].program, 1);
    ASSERT_EQ(calls.calls[0].args.size(), 4u);
    EXPECT_EQ(calls.calls[0].args[0].text, "dcol0");
    EXPECT_EQ(calls.calls[0].args[1].number, 2.5f);
    EXPECT_EQ(calls.calls[0].args[2].kind, ScriptConstant::Kind::Integer);
    EXPECT_EQ(calls.calls[0].args[2].integer, 10);
    EXPECT_EQ(calls.calls[0].args[3].number, 20.5f);
    EXPECT_EQ(calls.calls[1].extension, 132);
    ASSERT_EQ(calls.calls[1].args.size(), 3u);
    EXPECT_EQ(calls.calls[1].args[1].integer, 1024) << "0 | 1024";
    EXPECT_EQ(calls.calls[1].args[2].integer, 3) << "-(-3)";
    EXPECT_EQ(calls.calls[2].extension, 244);
    EXPECT_EQ(calls.calls[2].args[1].number, 18.0f);
    EXPECT_EQ(calls.calls[3].extension, 244) << "the function called twice gives its calls twice";
    EXPECT_EQ(calls.calls[4].extension, 136);
    EXPECT_EQ(calls.calls[4].args[0].kind, ScriptConstant::Kind::Unknown) << "a variable's value isn't a constant";
    EXPECT_EQ(calls.branched, std::set<std::int32_t>{1});
}

// A document's lists by species, what it may hold, and its entry written back as it was read.
TEST(CombatMonsters, ADocumentsSpecies) {
    const std::string id = dc::enemies::SpeciesId(0);
    ASSERT_FALSE(id.empty());
    const std::string document = R"({"schema_version": 2, "kind": "combat_monsters", "monsters": {")" + id + R"(": {
        "attacks": [{"action": 13, "name": "attack_1_slash", "after": 7, "until": 10, "point": "dcol0", "radius": 9, "damage": 120, "flags": 512, "kind": 2}],
        "body": [{"point": "bcol0", "radius": 5}, {"point": "bcol1", "radius": 2.8, "action": 3, "after": 0, "to": 4.5, "damage_taken": {"goro": 50}}],
        "guard": [{"action": 5, "from": 2, "to": 18}]}}})";
    std::string why;
    ASSERT_TRUE(dc::combat::monsters::LoadMonstersText(document, &why)) << why;
    const dc::combat::monsters::Species *species = dc::combat::monsters::Find(0);
    ASSERT_NE(species, nullptr);
    EXPECT_EQ(dc::combat::monsters::Find(1), nullptr);
    ASSERT_TRUE(species->attacks && species->body && species->guard);
    EXPECT_FALSE(species->move) << "a list left out keeps the script's";
    EXPECT_EQ((*species->attacks)[0].damage, 120);
    EXPECT_FALSE((*species->body)[0].action) << "no window: always";
    EXPECT_EQ((*species->body)[1].radius, 2.8f);
    EXPECT_EQ((*species->body)[1].damage_taken[2], 50);
    EXPECT_EQ((*species->body)[1].damage_taken[0], 100);
    // Written back, it reads as the same.
    const dc::combat::monsters::Species read = *species;
    const nlohmann::json again = {{"schema_version", 2}, {"kind", "combat_monsters"}, {"monsters", {{id, dc::combat::monsters::ToJson(read)}}}};
    ASSERT_TRUE(dc::combat::monsters::LoadMonstersText(again.dump(), &why)) << why;
    EXPECT_EQ(dc::combat::monsters::ToJson(*dc::combat::monsters::Find(0)), dc::combat::monsters::ToJson(read));
    EXPECT_EQ(dc::combat::monsters::ToJson(read)["body"][1]["radius"], 2.8) << "a float written as its shortest number";

    const auto refused = [&](const std::string &entry) {
        return !dc::combat::monsters::LoadMonstersText(R"({"schema_version": 2, "kind": "combat_monsters", "monsters": {")" + id + R"(": )" + entry +
                                                       "}}");
    };
    EXPECT_TRUE(refused(R"({"attacks": [{"action": 1, "after": 0, "until": 1, "point": "a", "radius": 0, "damage": 1}]})")) << "radius 0";
    EXPECT_TRUE(refused(R"({"attacks": [{"action": 1, "after": 2, "until": 1, "point": "a", "radius": 1, "damage": 1}]})")) << "backwards";
    EXPECT_TRUE(refused(R"({"guard": [{"action": 1, "from": 0.5, "to": 2}]})")) << "a guard's frames are whole";
    EXPECT_TRUE(refused(R"({"guard": [{"action": 1, "from": 0, "to": 1}, {"action": 1, "from": 0, "to": 1}, {"action": 1, "from": 0, "to": 1},
                                      {"action": 1, "from": 0, "to": 1}]})"))
        << "three guards at most";
    EXPECT_TRUE(refused(R"({"body": [{"point": "a", "radius": 1, "action": 1}]})")) << "a window needs after and to";
    EXPECT_TRUE(refused(R"({"body": [{"point": "a", "radius": 1, "damage_taken": {"tron": 5}}]})"));
    EXPECT_TRUE(!dc::combat::monsters::LoadMonstersText(R"({"schema_version": 2, "kind": "combat_monsters", "monsters": {"vanilla:nobody": {}}})"));
}

// A crafted script can't make the walk run on: a function calling itself is walked once and its program marked, and a call past the end
// is refused.
TEST(CombatMonsters, ACraftedScriptIsBounded) {
    const noktus::convert::ExtensionCalls calls = noktus::convert::ProgramExtensionCalls(Recursive(false), {244});
    ASSERT_EQ(calls.calls.size(), 1u);
    EXPECT_EQ(calls.branched, std::set<std::int32_t>{1});
    EXPECT_ANY_THROW(noktus::convert::ProgramExtensionCalls(Recursive(true), {244}));
}

