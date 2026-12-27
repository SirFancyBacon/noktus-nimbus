#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <filesystem>
#include <format>
#include <fstream>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "itemdata.hpp"
#include "platform/mod_report.hpp"
#include "quest/framework.hpp"
#include "script/host.hpp"
#include "script/state.hpp"
#include "shop/hooks.hpp"
#include "tests/data_fixture.hpp"
#include "tests/stub_game.hpp"

// Scripts' state kept in saves (script/state.hpp; docs/SCRIPTING.md, "State in saves"): game.save.* on each pack's own store, which
// goes into the save as a chunk and comes back as one loads.
namespace dc::test {

namespace {

constexpr std::size_t kBig = 200 * 1024;

class ScriptState : public ::testing::Test {
protected:
    StubGame                 game;
    std::vector<std::string> printed;
    script::Host             host{Limits(), [this](std::string_view pack, std::string_view text) { printed.push_back(std::format("{}: {}", pack, text)); }};

    static script::Limits Limits() {
        script::Limits limits;
        limits.pack_ms = 60000.0;
        limits.total_ms = 60000.0;
        limits.start_ms = 60000.0;
        return limits;
    }

    void SetUp() override {
        platform::mod_report::Clear();
        script::LoadStateChunk(nullptr);
        quest::SetGame(&game);
    }

    void TearDown() override {
        quest::SetGame(nullptr);
        script::CloseStores();
        script::CloseProfiles();
        platform::mod_report::Clear();
    }

    void Add(std::string_view pack, std::string_view source) {
        ASSERT_TRUE(host.AddPack(pack, std::format("{}/scripts/main.luau", pack), source, pack)) << platform::mod_report::Entries().back().message;
    }
};

} // namespace

TEST_F(ScriptState, APlayersStoreLastsAcrossSavesAndIsWrittenOnlyWhenAsked) {
    const std::filesystem::path dir = datafix::TempDir("script_profile");
    const std::filesystem::path file = dir / "script_profile.json";
    script::OpenProfiles(file);
    Add("a", R"(
        print(game.save.profile_set("seen", {count = 3, name = "Toan"}))
        print(game.save.profile_get("seen").count)
        print(game.save.profile_get("missing"))
    )");
    Add("b", R"(print(game.save.profile_get("seen")))");
    EXPECT_FALSE(std::filesystem::exists(file)) << "a call writes no file";
    script::CloseStores(); // the title: the save's stores close, the player's don't
    Add("c", R"(print(game.save.profile_set("title", true)))");
    ASSERT_TRUE(script::WriteProfiles());
    ASSERT_TRUE(std::filesystem::exists(file));
    EXPECT_EQ(printed, (std::vector<std::string>{"a: true", "a: 3", "a: nil", "b: nil", "c: true"}));

    script::OpenProfiles(file); // a later start
    printed.clear();
    Add("d", R"(print(game.save.profile_get("title")))");
    script::Host later(Limits(), [this](std::string_view pack, std::string_view text) { printed.push_back(std::format("{}: {}", pack, text)); });
    ASSERT_TRUE(later.AddPack("a", "a/scripts/main.luau", R"(local seen = game.save.profile_get("seen") print(seen.count, seen.name))", "a"));
    EXPECT_EQ(printed, (std::vector<std::string>{"d: nil", "a: 3\tToan"}));
    std::filesystem::remove_all(dir);
}

TEST_F(ScriptState, APlayersStoreHasItsOwnRoomAndAFileThatCantBeReadIsSetAside) {
    const std::filesystem::path dir = datafix::TempDir("script_profile_bad");
    const std::filesystem::path file = dir / "script_profile.json";
    for (const std::string_view bad : {std::string_view("{ not json"), std::string_view(R"({"schema_version": "1", "packs": {}})")}) {
        std::filesystem::create_directories(dir);
        std::ofstream(file) << bad;
        printed.clear();
        script::OpenProfiles(file);
        EXPECT_FALSE(std::filesystem::exists(file)) << bad;
        {
            std::ifstream aside(dir / "script_profile.json.unreadable"); // closed before the folder goes (Windows)
            EXPECT_EQ(std::string(std::istreambuf_iterator<char>(aside), {}), bad) << "kept for the player, beside it";
        }
        EXPECT_FALSE(platform::mod_report::Entries().empty()) << "said in the mod report";
        script::Host fresh(Limits(), [this](std::string_view pack, std::string_view text) { printed.push_back(std::format("{}: {}", pack, text)); });
        ASSERT_TRUE(fresh.AddPack("a", "a/scripts/main.luau", R"(
            print(game.save.profile_get("anything"))
            print(game.save.profile_set("big", string.rep("x", 40 * 1024)))
            print(game.save.profile_set("", 1))
        )",
                                  "a"));
        ASSERT_EQ(printed.size(), 3u);
        EXPECT_EQ(printed[0], "a: nil");
        EXPECT_EQ(printed[1], "a: nil\tgame.save.profile_set: the pack's player store would hold more than its 32 KiB\tfailed");
        EXPECT_TRUE(printed[2].starts_with("a: nil\tgame.save.profile_set takes a key")) << printed[2];
        platform::mod_report::Clear();
        std::filesystem::remove_all(dir); // each case its own: a second set aside would be .unreadable.2
    }
}

TEST_F(ScriptState, APacksStoreThatCantBeReadOrIsntLoadedStaysInTheFile) {
    const std::filesystem::path dir = datafix::TempDir("script_profile_kept");
    const std::filesystem::path file = dir / "script_profile.json";
    std::filesystem::create_directories(dir);
    std::ofstream(file) << R"({"schema_version": 1, "packs": {"z": {"seen": 4}, "broken": [1, 2], "a": {"gone": 1, "": 2}}})";
    script::OpenProfiles(file);
    Add("a", R"(
        print(game.save.profile_get("gone"))
        print(game.save.profile_set("gone", nil))
        print(game.save.profile_set("new", "x"))
    )");
    Add("broken", R"(print(game.save.profile_set("x", 1)))");
    ASSERT_TRUE(script::WriteProfiles());
    const nlohmann::json kept = nlohmann::json::parse(std::ifstream(file)); // closed before the folder goes (Windows)
    EXPECT_EQ(kept["packs"]["z"], nlohmann::json({
                                      {"seen", 4}
    }))
        << "a pack not loaded keeps its store";
    EXPECT_EQ(kept["packs"]["broken"], nlohmann::json({1, 2})) << "one that can't be read stays as it was";
    EXPECT_EQ(kept["packs"]["a"], nlohmann::json({
                                      {"new", "x"}
    }))
        << "nil takes a key away; a key no call names is left out";
    EXPECT_EQ(printed, (std::vector<std::string>{"a: 1", "a: true", "a: true",
                                                 "broken: nil\tgame.save.profile_set: the pack's player store in script_profile.json can't be read, and stays as it is\tfailed"}));
    std::filesystem::remove_all(dir);
}

TEST_F(ScriptState, APlayersStoreKeepsTheDeepestValueASetTakesAndSetsAsideADeeperFile) {
    const std::filesystem::path dir = datafix::TempDir("script_profile_deep");
    const std::filesystem::path file = dir / "script_profile.json";
    script::OpenProfiles(file);
    Add("a", R"(
        local deepest = 1
        for _ = 1, 32 do deepest = {deepest} end
        print(game.save.profile_set("deepest", deepest))
    )");
    ASSERT_TRUE(script::WriteProfiles());
    script::OpenProfiles(file);
    printed.clear();
    script::Host later(Limits(), [this](std::string_view pack, std::string_view text) { printed.push_back(std::format("{}: {}", pack, text)); });
    ASSERT_TRUE(later.AddPack("a", "a/scripts/main.luau", R"(
        local value = game.save.profile_get("deepest")
        for _ = 1, 32 do value = value[1] end
        print(value, game.save.profile_set("more", 1))
    )",
                              "a"));
    EXPECT_EQ(printed, (std::vector<std::string>{"a: 1\ttrue"})) << "32 tables deep comes back, and the pack's store isn't locked";

    std::string deeper = R"({"schema_version": 1, "packs": {"p": )";
    for (int i = 0; i < 40; i++) {
        deeper += "[";
    }
    deeper += "1";
    for (int i = 0; i < 40; i++) {
        deeper += "]";
    }
    deeper += "}}";
    std::ofstream(file, std::ios::trunc) << deeper;
    script::OpenProfiles(file);
    EXPECT_FALSE(std::filesystem::exists(file));
    EXPECT_TRUE(std::filesystem::exists(dir / "script_profile.json.unreadable"));
    std::ofstream(file) << "{ also bad";
    script::OpenProfiles(file);
    EXPECT_TRUE(std::filesystem::exists(dir / "script_profile.json.unreadable.2")) << "never replacing the first set aside";
    std::filesystem::remove_all(dir);
}

TEST_F(ScriptState, APlayersStoreThatCantBeWrittenSaysSo) {
    const std::filesystem::path dir = datafix::TempDir("script_profile_blocked");
    std::filesystem::create_directories(dir);
    std::ofstream(dir / "file") << "in the way";
    script::OpenProfiles(dir / "file" / "script_profile.json"); // its folder is a file
    Add("a", R"(print(game.save.profile_set("k", 1)))");
    EXPECT_FALSE(script::WriteProfiles());
    std::filesystem::remove_all(dir);
}

TEST_F(ScriptState, AHookHandlerKeepsNothingForThePlayer) {
    script::OpenProfiles({});
    Add("a", R"(
        game.hooks.add("vanilla:shop.price", function(price) print(game.save.profile_set("x", 1)) end)
    )");
    shop::ShopPrice price{.shop = "pack:shop", .item = game::ITEM_BREAD, .price = 30};
    shop::ShopPriceHook().Run(price);
    ASSERT_EQ(printed.size(), 1u);
    EXPECT_TRUE(printed[0].ends_with("phase_violation")) << printed[0];
}

TEST_F(ScriptState, ValuesAreKeptAndReadBackEachPackItsOwn) {
    Add("a", R"(
        print(game.save.set("progress", {floors = {1, 2, 3}, name = "Toan", done = false, gold = 12.5}))
        local kept = game.save.get("progress")
        print(kept.name, kept.done, kept.gold, #kept.floors, kept.floors[3])
        print(game.save.get("missing"))
        game.save.set("gone", 1)
        game.save.set("gone", nil)
        print(game.save.get("gone"))
    )");
    Add("b", R"(print(game.save.get("progress")))");
    ASSERT_EQ(printed.size(), 5u);
    EXPECT_EQ(printed[0], "a: true");
    EXPECT_EQ(printed[1], "a: Toan\tfalse\t12.5\t3\t3");
    EXPECT_EQ(printed[2], "a: nil");
    EXPECT_EQ(printed[3], "a: nil") << "nil takes a key away";
    EXPECT_EQ(printed[4], "b: nil") << "another pack's store isn't this one's";
}

TEST_F(ScriptState, OnlyWhatJsonHoldsIsKept) {
    Add("a", R"(
        local loop = {} loop.self = loop
        for _, value in ipairs({ function() end, 0/0, math.huge, {1, 2, x = 3}, loop }) do
            local ok, message = pcall(game.save.set, "bad", value)
            print(ok, message)
        end
        print(game.save.set(string.rep("k", 129), 1))
        print(game.save.set("big", string.rep("x", 128 * 1024)))
        print(game.save.get("bad"))
    )");
    ASSERT_EQ(printed.size(), 8u);
    EXPECT_TRUE(printed[0].starts_with("a: false\ta value kept is nil, true or false, a number, a string or a table, not a function")) << printed[0];
    EXPECT_TRUE(printed[1].contains("a finite number, not NaN"));
    EXPECT_TRUE(printed[2].contains("a finite number, not infinity"));
    EXPECT_TRUE(printed[3].contains("is a list (keys 1 to n, nothing else) or has string keys only"));
    EXPECT_TRUE(printed[4].contains("nests at most 32 deep (or holds itself)"));
    EXPECT_EQ(printed[5], "a: nil\tgame.save.set takes a key of 1 to 128 bytes of UTF-8 text\tinvalid_argument");
    EXPECT_EQ(printed[6], "a: nil\tgame.save.set: the pack's store would hold more than its 128 KiB\tfailed");
    EXPECT_EQ(printed[7], "a: nil") << "nothing refused was kept";
}

TEST_F(ScriptState, WhatWouldntComeBackAsItWasIsRefused) {
    Add("a", R"(
        local holed = {1, 2, 3} holed[2] = nil holed.n = 3
        print(pcall(game.save.set, "holed", holed))
        print(pcall(game.save.set, "bytes", "\255\254"))
        print(game.save.set("nested", {["a\0b"] = 1, ["a\0c"] = 2}))
        local back = game.save.get("nested")
        print(back["a\0b"], back["a\0c"])
    )");
    ASSERT_EQ(printed.size(), 4u);
    EXPECT_TRUE(printed[0].contains("is a list (keys 1 to n, nothing else) or has string keys only")) << "a list with a hole and a name";
    EXPECT_TRUE(printed[1].contains("a string kept is UTF-8 text"));
    EXPECT_EQ(printed[2], "a: true");
    EXPECT_EQ(printed[3], "a: 1\t2") << "a key with a zero byte in it, whole";
}

TEST_F(ScriptState, ThirtyTwoTablesDeepIsTheMost) {
    Add("a", R"(
        local function nest(n) local t = {leaf = "here"} for i = 2, n do t = {t} end return t end
        print(game.save.set("deepest", nest(32)))
        local back = game.save.get("deepest")
        for i = 2, 32 do back = back[1] end
        print(back.leaf)
        print(pcall(game.save.set, "deeper", nest(33)))
    )");
    ASSERT_EQ(printed.size(), 3u);
    EXPECT_EQ(printed[0], "a: true");
    EXPECT_EQ(printed[1], "a: here") << "all thirty-two tables come back";
    EXPECT_TRUE(printed[2].contains("nests at most 32 deep")) << printed[2];
}

TEST_F(ScriptState, AHugeValueStopsAsSoonAsItsTooBig) {
    // Small in Lua, vast as text: one string shared a hundred thousand times, and a table doubling thirty times over.
    Add("a", R"(
        local s = string.rep("x", 1000000)
        local wide = {} for i = 1, 100000 do wide[i] = s end
        print(game.save.set("wide", wide))
        local deep = {} for i = 1, 30 do deep = {a = deep, b = deep} end
        print(game.save.set("deep", deep))
    )");
    ASSERT_EQ(printed.size(), 2u);
    EXPECT_EQ(printed[0], "a: nil\tgame.save.set: the pack's store would hold more than its 128 KiB\tfailed");
    EXPECT_EQ(printed[1], "a: nil\tgame.save.set: the pack's store would hold more than its 128 KiB\tfailed");
}

TEST_F(ScriptState, AMigrationsListsAreChecked) {
    Add("a", R"(
        game.save.set("old", 1)
        print(game.save.migrate({from_version = 0, to_version = 1, delete = "old"}))
        print(game.save.migrate({from_version = 0, to_version = 1, delete = {old = true}}))
        print(game.save.migrate({from_version = 0, to_version = 1, set = 5}))
        print(game.save.migrate({from_version = 0, to_version = 1, set = {old = 2}, delete = {"old"}}))
        print(pcall(game.save.migrate, {from_version = 0, to_version = 1, set = {fine = 1, bad = function() end}}))
        print(game.save.version(), game.save.get("old"), game.save.get("fine"))
    )");
    ASSERT_EQ(printed.size(), 6u);
    EXPECT_EQ(printed[0], "a: nil\tgame.save.migrate: delete is a list of keys\tinvalid_argument");
    EXPECT_EQ(printed[1], "a: nil\tgame.save.migrate: delete is a list of keys\tinvalid_argument");
    EXPECT_EQ(printed[2], "a: nil\tgame.save.migrate: set is a table of keys and values\tinvalid_argument");
    EXPECT_EQ(printed[3], "a: nil\tgame.save.migrate: old is both set and deleted\tinvalid_argument");
    EXPECT_TRUE(printed[4].starts_with("a: false\t")) << printed[4];
    EXPECT_EQ(printed[5], "a: 0\t1\tnil") << "all or nothing: no version moved, nothing set or taken away";
}

TEST_F(ScriptState, AStoreMigratesOneVersionAtATimeAllOrNothing) {
    Add("a", R"(
        game.save.set("old", 1)
        game.save.set("kept", "yes")
        print(game.save.version())
        local m = game.save.migrate({from_version = 0, to_version = 1, delete = {"old"}, set = {new = {2}}})
        print(m.migrated, m.version, game.save.get("old"), game.save.get("new")[1], game.save.get("kept"))
        local again = game.save.migrate({from_version = 0, to_version = 1})
        print(again.migrated, again.version)
        print(game.save.migrate({from_version = 1, to_version = 3}))
        print(game.save.migrate({from_version = 2, to_version = 3}))
        print(game.save.version())
    )");
    ASSERT_EQ(printed.size(), 6u);
    EXPECT_EQ(printed[0], "a: 0");
    EXPECT_EQ(printed[1], "a: true\t1\tnil\t2\tyes");
    EXPECT_EQ(printed[2], "a: false\t1") << "already there";
    EXPECT_TRUE(printed[3].ends_with("invalid_argument")) << "one version at a time";
    EXPECT_EQ(printed[4], "a: nil\tgame.save.migrate: the store is at version 1, not 2\tfailed");
    EXPECT_EQ(printed[5], "a: 1");
}

TEST_F(ScriptState, TheStoresGoIntoTheSaveAndComeBack) {
    Add("a", R"(game.save.set("floor", 7) game.save.migrate({from_version = 0, to_version = 1}))");
    const std::optional<save::ExtensionChunk> chunk = script::SaveStateChunk();
    ASSERT_TRUE(chunk.has_value());
    EXPECT_EQ(std::string_view(chunk->tag.data(), 4), "SCPT");

    script::LoadStateChunk(nullptr); // a new game: every store empty
    EXPECT_FALSE(script::SaveStateChunk().has_value());
    printed.clear();
    Add("b", R"(print(game.save.get("floor")))");
    EXPECT_EQ(printed, (std::vector<std::string>{"b: nil"}));

    script::LoadStateChunk(&*chunk); // the save loaded again: pack a, run afresh, finds what it kept
    printed.clear();
    script::Host fresh(Limits(), [this](std::string_view pack, std::string_view text) { printed.push_back(std::format("{}: {}", pack, text)); });
    ASSERT_TRUE(fresh.AddPack("a", "a/scripts/main.luau", R"(print(game.save.get("floor"), game.save.version()))", "a"));
    EXPECT_EQ(printed, (std::vector<std::string>{"a: 7\t1"}));
    const std::optional<save::ExtensionChunk> again = script::SaveStateChunk();
    ASSERT_TRUE(again.has_value());
    EXPECT_EQ(again->payload, chunk->payload) << "a pack's store comes back as it was kept, whether it runs or not";

    save::ExtensionChunk unreadable = *chunk;
    unreadable.version = 99;
    script::LoadStateChunk(&unreadable);
    EXPECT_FALSE(script::SaveStateChunk().has_value()) << "a chunk it can't read starts every store empty";
}

TEST_F(ScriptState, APacksStoreStaysInTheSaveWhileThePackIsOff) {
    Add("a", R"(game.save.set("mine", "kept"))");
    const std::optional<save::ExtensionChunk> saved = script::SaveStateChunk();
    ASSERT_TRUE(saved.has_value());
    script::LoadStateChunk(&*saved);
    // The save played with only pack b on: a's store goes into the save again.
    script::Host only_b(Limits(), [](std::string_view, std::string_view) {});
    ASSERT_TRUE(only_b.AddPack("b", "b/scripts/main.luau", R"(game.save.set("theirs", 1))", "b"));
    const std::optional<save::ExtensionChunk> again = script::SaveStateChunk();
    ASSERT_TRUE(again.has_value());
    const std::string text(again->payload.begin(), again->payload.end());
    EXPECT_TRUE(text.contains("\"a\"") && text.contains("kept")) << text;
    EXPECT_TRUE(text.contains("\"b\"")) << text;
}

TEST_F(ScriptState, ASavesStoresThatCantBeReadStartEmpty) {
    const auto chunk = [](std::string_view text) {
        return save::ExtensionChunk{
            .tag = {'S', 'C', 'P', 'T'},
            .version = 1,
            .payload = std::vector<std::uint8_t>(text.begin(), text.end())
        };
    };
    const save::ExtensionChunk odd = chunk(R"({"a": {"version": "one", "values": {}}, "b": {"version": -3, "values": {}}, "c": {"version": 2, "values": {"k": 1}}})");
    script::LoadStateChunk(&odd);
    const std::optional<save::ExtensionChunk> kept = script::SaveStateChunk();
    ASSERT_TRUE(kept.has_value());
    const std::string text(kept->payload.begin(), kept->payload.end());
    EXPECT_FALSE(text.contains("\"a\""));
    EXPECT_FALSE(text.contains("\"b\""));
    EXPECT_TRUE(text.contains("\"c\""));
    const save::ExtensionChunk garbage = chunk("not json");
    script::LoadStateChunk(&garbage);
    EXPECT_FALSE(script::SaveStateChunk().has_value());
}

TEST_F(ScriptState, OnTheTitleNothingIsKeptOrRead) {
    Add("a", R"(
        game.save.set("anything", 1)
        game.save.migrate({from_version = 0, to_version = 1})
    )");
    script::CloseStores(); // back to the title
    game.in_play = false;
    printed.clear();
    script::Host title(Limits(), [this](std::string_view pack, std::string_view text) { printed.push_back(std::format("{}: {}", pack, text)); });
    ASSERT_TRUE(title.AddPack("a", "a/scripts/main.luau", R"(
        print(game.save.get("anything"), game.save.version())
        print(game.save.set("anything", 2))
        print(game.save.migrate({from_version = 0, to_version = 1}))
    )",
                              "a"));
    ASSERT_EQ(printed.size(), 3u);
    EXPECT_EQ(printed[0], "a: nil\t0");
    EXPECT_EQ(printed[1], "a: nil\tgame.save.set needs a save being played: not on the title, nor as the game starts\tphase_violation");
    EXPECT_EQ(printed[2], "a: nil\tgame.save.migrate needs a save being played: not on the title, nor as the game starts\tphase_violation");
    EXPECT_FALSE(script::SaveStateChunk().has_value()) << "the last save's stores are gone";
}

TEST_F(ScriptState, ALoadFromTheTitleCanMigrateAtOnce) {
    // The load's event arrives in the title's last frame, before play begins: the stores are the save's already.
    Add("a", R"(game.save.set("old", 1))");
    const std::optional<save::ExtensionChunk> saved = script::SaveStateChunk();
    ASSERT_TRUE(saved.has_value());
    script::CloseStores();
    game.in_play = false;
    script::LoadStateChunk(&*saved);
    printed.clear();
    script::Host title(Limits(), [this](std::string_view pack, std::string_view text) { printed.push_back(std::format("{}: {}", pack, text)); });
    ASSERT_TRUE(title.AddPack("a", "a/scripts/main.luau", R"(
        print(game.save.get("old"), game.save.version())
        local moved = game.save.migrate({from_version = 0, to_version = 1, set = {new = 2}, delete = {"old"}})
        print(moved.migrated, moved.version, game.save.get("new"))
    )",
                              "a"));
    ASSERT_EQ(printed.size(), 2u);
    EXPECT_EQ(printed[0], "a: 1\t0");
    EXPECT_EQ(printed[1], "a: true\t1\t2");
}

TEST_F(ScriptState, KeysAreUtf8AndPlainListsHaveNoHoles) {
    Add("a", R"(
        print(game.save.set("\255", 1))
        print(game.save.migrate({from_version = 0, to_version = 1, delete = {"\254"}}))
        print(pcall(game.save.set, "holed", {1, nil, 3}))
        print(game.save.set("whole", {1, false, 3}))
    )");
    ASSERT_EQ(printed.size(), 4u);
    EXPECT_EQ(printed[0], "a: nil\tgame.save.set takes a key of 1 to 128 bytes of UTF-8 text\tinvalid_argument");
    EXPECT_EQ(printed[1], "a: nil\tgame.save.migrate's delete takes a key of 1 to 128 bytes of UTF-8 text\tinvalid_argument");
    EXPECT_TRUE(printed[2].contains("is a list (keys 1 to n, nothing else) or has string keys only")) << printed[2];
    EXPECT_EQ(printed[3], "a: true");
}

TEST_F(ScriptState, Utf8IsCheckedByItsRules) {
    Add("a", R"(
        for _, text in ipairs({"Toan", "Ma\195\177ana", "\226\130\172", "\240\159\144\159", "\244\143\191\191"}) do
            print(game.save.set(text, text), game.save.get(text) == text)
        end
        -- overlong (two, three and four bytes), a surrogate, past U+10FFFF, cut short, a stray continuation byte, a lead byte that's never
        -- used, a bad third byte and a bad fourth
        for _, text in ipairs({"\192\175", "\224\159\191", "\240\143\191\191", "\237\160\128", "\244\144\128\128", "\226\130", "\128",
                               "\255", "\226\130\65", "\240\159\144\65"}) do
            print(pcall(game.save.set, "text", text))
        end
    )");
    ASSERT_EQ(printed.size(), 15u);
    for (std::size_t i = 0; i < 5; i++) {
        EXPECT_EQ(printed[i], "a: true\ttrue") << i;
    }
    for (std::size_t i = 5; i < 15; i++) {
        EXPECT_TRUE(printed[i].contains("a string kept is UTF-8 text")) << i << ": " << printed[i];
    }
}

TEST_F(ScriptState, ASavesKeysNoCallCouldNameAreLeftOut) {
    const std::string          long_key(129, 'k');
    const std::string          text = std::format(R"({{"a": {{"version": 0, "values": {{"": 1, "{}": 2, "fine": 3}}}}}})", long_key);
    const save::ExtensionChunk chunk{
        .tag = {'S', 'C', 'P', 'T'},
        .version = 1,
        .payload = std::vector<std::uint8_t>(text.begin(), text.end())
    };
    script::LoadStateChunk(&chunk);
    const std::optional<save::ExtensionChunk> kept = script::SaveStateChunk();
    ASSERT_TRUE(kept.has_value());
    EXPECT_EQ(std::string(kept->payload.begin(), kept->payload.end()), R"({"a":{"values":{"fine":3},"version":0}})");
}

TEST_F(ScriptState, AStoreLoadedTooBigOnlyShrinks) {
    // A save edited by hand past the limit: nothing more is kept in it, though a key may be taken away.
    const std::string          big(kBig, 'x');
    const std::string          text = std::format(R"({{"a": {{"version": 0, "values": {{"big": "{}", "small": 1}}}}}})", big);
    const save::ExtensionChunk chunk{
        .tag = {'S', 'C', 'P', 'T'},
        .version = 1,
        .payload = std::vector<std::uint8_t>(text.begin(), text.end())
    };
    script::LoadStateChunk(&chunk);
    Add("a", R"(
        local s = string.rep("y", 1000000) local wide = {} for i = 1, 100000 do wide[i] = s end
        print(game.save.set("wide", wide))
        print(game.save.set("small", 2))
        print(game.save.set("small", nil), game.save.set("big", nil), game.save.set("small", 3))
    )");
    ASSERT_EQ(printed.size(), 3u);
    EXPECT_EQ(printed[0], "a: nil\tgame.save.set: the pack's store would hold more than its 128 KiB\tfailed");
    EXPECT_EQ(printed[1], "a: nil\tgame.save.set: the pack's store would hold more than its 128 KiB\tfailed") << "nor a small change";
    EXPECT_EQ(printed[2], "a: true\ttrue\ttrue") << "taking keys away always works, and leaves room";
}

} // namespace dc::test
