#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <format>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>

#include "platform/datapacks.hpp"
#include "platform/mod_report.hpp"
#include "script/host.hpp"
#include "tests/data_fixture.hpp"

// The script host (script/host.hpp, docs/SCRIPTING.md): packs' main scripts in load order, events delivered on the tick, waits, the time
// budget and memory cap, errors said once, the sandbox.
namespace dc::test {

namespace {

namespace fs = std::filesystem;
namespace mod_report = platform::mod_report;
using script::Event;
using script::Field;

// Limits whose time a test never reaches, where something else must stop a script.
script::Limits Roomy() {
    script::Limits limits;
    limits.pack_ms = 60000.0;
    limits.total_ms = 60000.0;
    limits.start_ms = 60000.0;
    return limits;
}

// A host whose scripts' print lines are kept, as "<pack>: <text>".
struct Scripts {
    std::vector<std::string> printed;
    script::Host             host;

    explicit Scripts(script::Limits limits = Roomy())
        : host(limits, [this](std::string_view pack, std::string_view text) { printed.push_back(std::format("{}: {}", pack, text)); }) {
        mod_report::Clear();
    }

    Scripts(const Scripts &) = delete;
    Scripts &operator=(const Scripts &) = delete;

    ~Scripts() { mod_report::Clear(); }

    bool Add(std::string_view pack, std::string_view source) {
        return host.AddPack(pack, std::format("{}/scripts/main.luau", pack), source, std::format("datapacks/{}/scripts/main.luau", pack));
    }

    void Started() { host.Post(Event::RuntimeStarted, {
                                                          {.name = "game",      .value = std::string("noktus-nimbus")},
                                                          {.name = "api_major", .value = std::int64_t{1}             }
 }); }

    // The mod report's entries whose message holds text.
    [[nodiscard]] static std::size_t Reported(std::string_view text) {
        return static_cast<std::size_t>(std::ranges::count_if(mod_report::Entries(), [text](const mod_report::Entry &entry) { return entry.message.contains(text); }));
    }
};

// Limits a Debug build's tests can trip quickly and reliably.
script::Limits Tight() {
    script::Limits limits;
    limits.pack_ms = 20.0;
    limits.total_ms = 1000.0;
    limits.start_ms = 20.0;
    return limits;
}

} // namespace

TEST(ScriptHost, MainScriptsRunInLoadOrderAndHandlersHearEventsInTheirTurn) {
    Scripts scripts;
    ASSERT_TRUE(scripts.Add("a", R"(
        print("main a")
        game.events.subscribe("game.runtime.started", function(e) print("first", e.game, e.api_major) end)
        game.events.subscribe("game.runtime.started", function(e) print("second") end)
    )"));
    ASSERT_TRUE(scripts.Add("b", R"(
        print("main b")
        game.events.subscribe("runtime.started", function(e) print("by its alias", e.game) end)
    )"));
    EXPECT_EQ(scripts.printed, (std::vector<std::string>{"a: main a", "b: main b"}));
    ASSERT_TRUE(scripts.host.Listens(Event::RuntimeStarted));
    EXPECT_FALSE(scripts.host.Listens(Event::RuntimeStopping));

    scripts.printed.clear();
    scripts.Started();
    EXPECT_TRUE(scripts.printed.empty()) << "posted, not delivered: handlers run at the tick's delivery point";
    scripts.host.Deliver();
    EXPECT_EQ(scripts.printed, (std::vector<std::string>{"a: first\tnoktus-nimbus\t1", "a: second", "b: by its alias\tnoktus-nimbus"}));
    EXPECT_EQ(scripts.host.Ticks(), 1u);
    scripts.printed.clear();
    scripts.host.Deliver();
    EXPECT_TRUE(scripts.printed.empty()) << "each event once";
}

TEST(ScriptHost, AnUnsubscribedHandlerIsntRunAndTheCallsSayWhatsWrong) {
    Scripts scripts;
    ASSERT_TRUE(scripts.Add("a", R"(
        local token
        game.events.subscribe("game.runtime.started", function()
            print(game.events.unsubscribe(token))
            print(game.events.unsubscribe(token))
        end)
        token = game.events.subscribe("game.runtime.started", function() print("unsubscribed, never heard") end)
        game.events.subscribe("game.runtime.started", function() print("third") end)
        print(game.events.subscribe("Bad Name", function() end))
        print(game.events.subscribe("game.runtime.started", 5))
        print(game.events.subscribe("game.mod.something", function() end))
        for i = 1, 127 do game.events.subscribe("game.mod.many", function() end) end
        print(game.events.subscribe("game.mod.many", function() end))
        print(game.events.subscribe("game.mod.many", function() end))
        print(game.events.unsubscribe("1"))
        for i = 1, 892 do game.events.subscribe("game.mod.name" .. i, function() end) end
        print(game.events.subscribe("game.mod.one_more", function() end))
    )"));
    ASSERT_EQ(scripts.printed.size(), 7u);
    EXPECT_TRUE(scripts.printed[5].starts_with("a: nil\tgame.events.unsubscribe takes a token")) << "text isn't a token";
    EXPECT_EQ(scripts.printed[6], "a: nil\ta pack may hold at most 1024 subscriptions\tinvalid_argument");
    EXPECT_EQ(scripts.printed[0], "a: nil\tgame.events.subscribe takes an event's name: 2 to 96 of a-z, 0-9, _, . and -\tinvalid_argument");
    EXPECT_TRUE(scripts.printed[1].starts_with("a: nil\tgame.events.subscribe takes a function")) << scripts.printed[1];
    EXPECT_EQ(scripts.printed[2], "a: 4") << "a name the game doesn't send subscribes, and never fires";
    EXPECT_EQ(scripts.printed[3], "a: 132") << "the 128th";
    EXPECT_EQ(scripts.printed[4], "a: nil\ta pack may subscribe to game.mod.many at most 128 times\tinvalid_argument");

    // The second handler was queued with the event, and unsubscribed by the first before its turn: skipped.
    scripts.printed.clear();
    scripts.Started();
    scripts.host.Deliver();
    ASSERT_EQ(scripts.printed.size(), 3u);
    EXPECT_EQ(scripts.printed[0], "a: true");
    EXPECT_TRUE(scripts.printed[1].starts_with("a: nil\tgame.events.unsubscribe takes a token")) << scripts.printed[1];
    EXPECT_EQ(scripts.printed[2], "a: third");
}

TEST(ScriptHost, ListensOnlyWhileAHandlerIsSubscribed) {
    Scripts scripts;
    ASSERT_TRUE(scripts.Add("a", R"(
        local token
        token = game.events.subscribe("game.runtime.started", function() game.events.unsubscribe(token) end)
    )"));
    EXPECT_TRUE(scripts.host.Listens(Event::RuntimeStarted));
    scripts.Started();
    scripts.host.Deliver();
    EXPECT_FALSE(scripts.host.Listens(Event::RuntimeStarted));
    scripts.Started(); // nothing to queue: no payload is made
    scripts.host.Deliver();
}

TEST(ScriptHost, AWaitResumesTheThreadThatManyTicksOn) {
    Scripts scripts;
    ASSERT_TRUE(scripts.Add("a", R"(
        print("main")
        game.runtime.wait(3)
        print("main after 3")
        game.events.subscribe("game.runtime.started", function()
            print("handler")
            game.runtime.wait(1)
            print("handler after 1")
        end)
    )"));
    EXPECT_EQ(scripts.printed, (std::vector<std::string>{"a: main"}));
    EXPECT_EQ(scripts.host.Waiting(), 1u);
    EXPECT_TRUE(scripts.host.Running("a")) << "a main script waiting has run";
    scripts.host.Deliver();
    scripts.host.Deliver();
    EXPECT_EQ(scripts.printed.size(), 1u);
    scripts.host.Deliver();
    EXPECT_EQ(scripts.printed.back(), "a: main after 3");
    EXPECT_EQ(scripts.host.Waiting(), 0u);

    scripts.printed.clear();
    scripts.Started();
    scripts.host.Deliver();
    EXPECT_EQ(scripts.printed, (std::vector<std::string>{"a: handler"}));
    scripts.host.Deliver();
    EXPECT_EQ(scripts.printed, (std::vector<std::string>{"a: handler", "a: handler after 1"}));
}

TEST(ScriptHost, AWaitIsRefusedWhereItCantSuspendTheGamesThread) {
    Scripts scripts;
    ASSERT_TRUE(scripts.Add("a", R"(
        print(game.runtime.wait(0))
        print(game.runtime.wait(1.5))
        print(game.runtime.wait("soon"))
        local inner = coroutine.wrap(function() return game.runtime.wait(1) end)
        print(inner())
    )"));
    ASSERT_EQ(scripts.printed.size(), 4u);
    EXPECT_TRUE(scripts.printed[0].starts_with("a: nil\tgame.runtime.wait takes a whole number of ticks")) << scripts.printed[0];
    EXPECT_TRUE(scripts.printed[0].ends_with("invalid_argument"));
    EXPECT_TRUE(scripts.printed[1].ends_with("invalid_argument"));
    EXPECT_TRUE(scripts.printed[2].ends_with("invalid_argument"));
    EXPECT_TRUE(scripts.printed[3].starts_with("a: nil\tgame.runtime.wait waits only in the thread")) << scripts.printed[3];
    EXPECT_TRUE(scripts.printed[3].ends_with("phase_violation"));
    EXPECT_EQ(scripts.host.Waiting(), 0u);
}

TEST(ScriptHost, AHandlerThatYieldsOtherwiseIsStoppedAndSaid) {
    Scripts scripts;
    ASSERT_TRUE(scripts.Add("a", R"(
        game.events.subscribe("game.runtime.started", function() coroutine.yield() print("never") end)
    )"));
    scripts.Started();
    scripts.host.Deliver();
    EXPECT_TRUE(scripts.printed.empty());
    EXPECT_EQ(Scripts::Reported("yielded other than by game.runtime.wait"), 1u);
    EXPECT_EQ(scripts.host.Waiting(), 0u);
    EXPECT_TRUE(scripts.host.Running("a"));
}

TEST(ScriptHost, AnErrorIsSaidOnceForItsPlaceAndTheGameAndOtherPacksGoOn) {
    Scripts scripts;
    ASSERT_TRUE(scripts.Add("a", "game.events.subscribe('game.runtime.started', function()\n  local t = nil\n  print(t.field)\nend)"));
    ASSERT_TRUE(scripts.Add("b", "game.events.subscribe('game.runtime.started', function() print('b heard') end)"));
    for (int i = 0; i < 3; i++) {
        scripts.Started();
        scripts.host.Deliver();
    }
    EXPECT_EQ(scripts.printed, (std::vector<std::string>{"b: b heard", "b: b heard", "b: b heard"}));
    ASSERT_EQ(mod_report::Entries().size(), 1u) << "once for its place, however often it happens";
    const mod_report::Entry &entry = mod_report::Entries()[0];
    EXPECT_TRUE(entry.message.starts_with("a/scripts/main.luau:3:")) << entry.message;
    EXPECT_EQ(entry.source, "datapacks/a/scripts/main.luau");
    EXPECT_TRUE(scripts.host.Running("a")) << "a handler's error doesn't stop the pack";
}

TEST(ScriptHost, AMainScriptThatFailsLeavesThePacksScriptsOff) {
    Scripts scripts;
    EXPECT_FALSE(scripts.Add("syntax", "local x = \n\n = 1"));
    EXPECT_FALSE(scripts.Add("raises", "game.events.subscribe('game.runtime.started', function() print('dropped') end)\nerror('no')"));
    EXPECT_FALSE(scripts.host.Running("syntax"));
    EXPECT_FALSE(scripts.host.Running("raises"));
    EXPECT_FALSE(scripts.host.Listens(Event::RuntimeStarted)) << "what a failed main script subscribed is dropped";
    EXPECT_EQ(Scripts::Reported("syntax/scripts/main.luau:3:"), 1u);
    EXPECT_EQ(Scripts::Reported("raises/scripts/main.luau:2: no"), 1u);
    scripts.host.Deliver();
}

TEST(ScriptHost, AScriptPastItsTimeIsStoppedAndThePacksLeftoversWaitForTheNextTick) {
    Scripts scripts(Tight());
    ASSERT_TRUE(scripts.Add("a", R"(
        local spins = 0
        game.events.subscribe("game.runtime.started", function()
            spins += 1
            if spins == 1 then while true do end end
        end)
        game.events.subscribe("game.runtime.started", function() print("after the spin") end)
    )"));
    scripts.Started();
    scripts.host.Deliver();
    EXPECT_EQ(Scripts::Reported("ran past the pack's time this tick"), 1u);
    EXPECT_TRUE(scripts.printed.empty()) << "the pack's time this tick was spent";
    scripts.host.Deliver();
    EXPECT_EQ(scripts.printed, (std::vector<std::string>{"a: after the spin"}));
    EXPECT_TRUE(scripts.host.Running("a")) << "one overrun isn't enough to suspend it";
}

TEST(ScriptHost, APcallDoesntKeepAScriptPastItsTime) {
    Scripts scripts(Tight());
    ASSERT_TRUE(scripts.Add("a", R"(
        game.events.subscribe("game.runtime.started", function()
            while true do pcall(function() while true do end end) end
        end)
    )"));
    scripts.Started();
    scripts.host.Deliver();
    EXPECT_EQ(Scripts::Reported("ran past the pack's time this tick"), 1u);
}

TEST(ScriptHost, AStopForTimeSaysTheLineTheScriptWasOn) {
    Scripts scripts(Tight());
    ASSERT_TRUE(scripts.Add("a", "game.events.subscribe('game.runtime.started', function()\n  local n = 0\n  while true do n += 1 end\nend)"));
    scripts.Started();
    scripts.host.Deliver();
    EXPECT_EQ(Scripts::Reported("a/scripts/main.luau:3: ran past the pack's time this tick"), 1u);
}

TEST(ScriptHost, EveryPacksTimeDecidesOnlyWhoseTurnComes) {
    script::Limits limits = Tight();
    limits.total_ms = 10.0;
    Scripts scripts(limits);
    ASSERT_TRUE(scripts.Add("a", "game.events.subscribe('game.runtime.started', function() while true do end end)"));
    ASSERT_TRUE(scripts.Add("b", "game.events.subscribe('game.runtime.started', function() print('b heard') end)"));
    scripts.Started();
    // a runs to its own 20 ms, past every pack's 10: b's turn doesn't come this tick.
    scripts.host.Deliver();
    EXPECT_TRUE(scripts.printed.empty());
    // The next tick starts with b.
    scripts.host.Deliver();
    EXPECT_EQ(scripts.printed, (std::vector<std::string>{"b: b heard"}));
    EXPECT_EQ(Scripts::Reported("b/"), 0u) << "b is never stopped for the time a took";
}

TEST(ScriptHost, APacksErrorsAreReportedFromAtMost32Places) {
    Scripts scripts;
    ASSERT_TRUE(scripts.Add("a", "game.events.subscribe('game.runtime.started', function() error('changing ' .. os.clock(), 0) end)"));
    for (int i = 0; i < 40; i++) {
        scripts.Started();
        scripts.host.Deliver();
    }
    EXPECT_EQ(Scripts::Reported("changing "), 32u);
    EXPECT_EQ(Scripts::Reported("a: its scripts went wrong in 32 places; the rest aren't reported"), 1u);
}

TEST(ScriptHost, APackThatOverrunsRepeatedlyIsSuspended) {
    Scripts scripts(Tight());
    ASSERT_TRUE(scripts.Add("a", R"(
        game.events.subscribe("game.runtime.started", function() while true do end end)
    )"));
    ASSERT_TRUE(scripts.Add("b", "game.events.subscribe('game.runtime.started', function() print('b') end)"));
    for (int i = 0; i < 3; i++) {
        scripts.Started();
        scripts.host.Deliver();
    }
    EXPECT_FALSE(scripts.host.Running("a"));
    EXPECT_EQ(Scripts::Reported("a: its scripts are suspended for the session: stopped for running past their time 3 times within 600 ticks"), 1u);
    EXPECT_TRUE(scripts.host.Running("b"));
    EXPECT_EQ(scripts.printed.size(), 3u) << "the other pack heard every one";
}

TEST(ScriptHost, AMainScriptPastItsStartTimeLeavesThePackOff) {
    Scripts scripts(Tight());
    EXPECT_FALSE(scripts.Add("a", "while true do end"));
    EXPECT_FALSE(scripts.host.Running("a"));
    EXPECT_EQ(Scripts::Reported("ran past the pack's time this tick"), 1u);
}

TEST(ScriptHost, GarbageIsCollectedBeforeAPacksMemoryStopsIt) {
    script::Limits limits = Roomy();
    limits.pack_bytes = 256 << 10;
    Scripts scripts(limits);
    // About 100 KB held at once, under three quarters of the cap; the garbage of each pass takes the heap past the cap before the
    // incremental collector would come to it.
    ASSERT_TRUE(scripts.Add("a", R"(
        game.events.subscribe("game.runtime.started", function()
            for i = 1, 40 do
                local garbage = {}
                for j = 1, 800 do garbage[j] = {j} end
            end
            print("done")
        end)
    )"));
    scripts.Started();
    scripts.host.Deliver();
    EXPECT_GE(scripts.host.Collections(), 1u) << "the cap was reached, and collected for";
    EXPECT_EQ(scripts.printed, (std::vector<std::string>{"a: done"}));
    EXPECT_TRUE(scripts.host.Running("a"));
    EXPECT_TRUE(mod_report::Entries().empty());
}

TEST(ScriptHost, EveryPacksMemoryPastTheLineSuspendsThePackHoldingTheMost) {
    script::Limits limits = Roomy();
    limits.pack_bytes = 16 << 20;
    limits.total_bytes = 16 << 20; // the line, seven eighths: 14 MB
    Scripts scripts(limits);
    ASSERT_TRUE(scripts.Add("big", "hoard = table.create(600000, 1)")); // about 9.6 MB, within its own cap
    ASSERT_TRUE(scripts.Add("small", R"(
        game.events.subscribe("game.runtime.started", function()
            keep = table.create(360000, 1) -- 5.8 MB: with big's, past the line
            print("small went on")
        end)
    )"));
    scripts.Started();
    scripts.host.Deliver();
    EXPECT_EQ(scripts.printed, (std::vector<std::string>{"small: small went on"}));
    EXPECT_TRUE(scripts.host.Running("small"));
    EXPECT_FALSE(scripts.host.Running("big"));
    EXPECT_EQ(Scripts::Reported("big: its scripts are suspended for the session: every pack's scripts together held more than 14 MB, this pack's the most"),
              1u);
}

TEST(ScriptHost, AMemoryStopIsDecidedOnceHoweverOftenAPcallCatchesIt) {
    script::Limits limits = Roomy();
    limits.pack_bytes = 1 << 20;
    Scripts scripts(limits);
    ASSERT_TRUE(scripts.Add("a", R"(
        held = table.create(56000, 1) -- about 900 KB live, past three quarters of the cap
        game.events.subscribe("game.runtime.started", function()
            local function nest(n)
                if n > 0 then pcall(nest, n - 1) end
                local more = table.create(20000, 1)
                while true do end
            end
            nest(30)
        end)
    )"));
    scripts.Started();
    scripts.host.Deliver();
    EXPECT_FALSE(scripts.host.Running("a"));
    EXPECT_EQ(scripts.host.Collections(), 1u) << "each pcall's catch raises the stop again, without collecting again";
}

TEST(ScriptHost, EveryPacksLineDoesntHoldTheRunningPackToItsOwnCap) {
    script::Limits limits = Roomy();
    limits.pack_bytes = 10 << 20;  // three quarters: 7.5 MiB
    limits.total_bytes = 21 << 20; // the line: 18.375 MiB
    Scripts scripts(limits);
    // Together 17.1 MiB as they start, under the line by what the VM itself holds; middle's handler adds 2.29 MiB, more than the sixteenth a
    // check of the line as middle starts (were the VM's own to take it past) would wait for.
    ASSERT_TRUE(scripts.Add("big", "hoard = table.create(640000, 1)")); // 9.77 MiB, the most, with room in its cap for the rest of it
    ASSERT_TRUE(scripts.Add("middle", R"(
        hoard = table.create(480000, 1) -- 7.32 MiB
        game.events.subscribe("game.runtime.started", function()
            more = table.create(150000, 1) -- to 9.61 MiB, past three quarters of its cap, within it and under big's: every pack's past the line
            print("middle went on")
        end)
    )"));
    scripts.Started();
    scripts.host.Deliver();
    EXPECT_EQ(scripts.printed, (std::vector<std::string>{"middle: middle went on"}));
    EXPECT_TRUE(scripts.host.Running("middle"));
    EXPECT_FALSE(scripts.host.Running("big"));
    EXPECT_EQ(Scripts::Reported("big: its scripts are suspended for the session"), 1u);
    EXPECT_EQ(Scripts::Reported("middle"), 0u);
}

TEST(ScriptHost, APackPastItsMemoryIsSuspended) {
    // Time enough for a Debug build under load: the memory decides.
    script::Limits limits = Roomy();
    limits.pack_bytes = 4 << 20;
    Scripts scripts(limits);
    ASSERT_TRUE(scripts.Add("a", R"(
        game.events.subscribe("game.runtime.started", function()
            local hoard = {}
            for i = 1, 10000000 do hoard[i] = {i} end
        end)
    )"));
    scripts.Started();
    scripts.host.Deliver();
    EXPECT_FALSE(scripts.host.Running("a"));
    EXPECT_EQ(Scripts::Reported("the pack's scripts held more than their 4 MB"), 1u);
    EXPECT_EQ(Scripts::Reported("a: its scripts are suspended for the session: they ran out of memory"), 1u);
}

TEST(ScriptHost, AnAllocationPastEveryPacksMemoryFails) {
    script::Limits limits = Roomy();
    limits.total_bytes = 8 << 20;
    Scripts scripts(limits);
    // One allocation, no loop: the VM refuses it, past every pack's cap together.
    ASSERT_TRUE(scripts.Add("a", "game.events.subscribe('game.runtime.started', function() local s = string.rep('x', 64 * 1024 * 1024) end)"));
    scripts.Started();
    scripts.host.Deliver();
    EXPECT_FALSE(scripts.host.Running("a"));
    EXPECT_EQ(Scripts::Reported("they ran out of memory"), 1u);
}

TEST(ScriptHost, ThePacksScriptsAreSandboxed) {
    Scripts scripts;
    ASSERT_TRUE(scripts.Add("a", R"(
        shared = "a's own"
        for _, write in ipairs({
            function() _G.x = 1 end,
            function() game.events = nil end,
            function() game.events.subscribe = nil end,
            function() game.runtime.wait = nil end,
            function() string.upper = nil end,
        }) do
            local ok, message = pcall(write)
            print(ok, string.find(message, "readonly") ~= nil)
        end
        print(type(load), type(loadstring), type(dofile), type(require), type(io), type(getfenv))
    )"));
    ASSERT_TRUE(scripts.Add("b", "print(shared)"));
    // An editor's byte order mark is no error.
    ASSERT_TRUE(scripts.Add("bom", "\xEF\xBB\xBFprint(\"bom\")"));
    ASSERT_EQ(scripts.printed.size(), 8u);
    EXPECT_EQ(scripts.printed[7], "bom: bom");
    for (std::size_t i = 0; i < 5; i++) {
        EXPECT_EQ(scripts.printed[i], "a: false\ttrue") << i;
    }
    EXPECT_EQ(scripts.printed[5], "a: nil\tnil\tnil\tnil\tnil\tfunction") << "no code but the pack's own sources, no files";
    EXPECT_EQ(scripts.printed[6], "b: nil") << "each pack's globals its own";
}

TEST(ScriptHost, StoppingIsHeardAtOnceAndWaitsDontEnd) {
    Scripts scripts;
    ASSERT_TRUE(scripts.Add("a", R"(
        game.events.subscribe("game.runtime.started", function() print("not delivered") end)
        game.events.subscribe("game.runtime.stopping", function(e) print("stopping", e.game, e.frame) end)
        game.runtime.wait(1)
        print("never resumed")
    )"));
    scripts.Started();
    scripts.host.Stop(1234);
    EXPECT_EQ(scripts.printed, (std::vector<std::string>{"a: stopping\tnoktus-nimbus\t1234"}));
    EXPECT_FALSE(scripts.host.Running("a"));
    EXPECT_EQ(scripts.host.Waiting(), 0u);
    scripts.host.Deliver();
    EXPECT_EQ(scripts.printed.size(), 1u);
}

TEST(ScriptHost, TheGameRunsEachLoadedPacksMainScriptInLoadOrder) {
    const fs::path dir = datafix::TempDir("scripts");
    const fs::path packs = dir / "datapacks";
    const auto     write = [&packs](const std::string &pack, const std::string &path, const std::string &text) {
        fs::create_directories((packs / pack / path).parent_path());
        std::ofstream(packs / pack / path) << text;
    };
    write("early", "scripts/main.luau", "game.events.subscribe('game.runtime.stopping', function() end)");
    write("plain", "gameplay/items/plain.json", "{}");
    // A copy of another file at the main script's path isn't a main script of the pack's.
    write("plain", "copies.json", R"({"schema_version": 1, "kind": "copies", "copies": {"gameplay/items/plain.json": ["scripts/main.luau"]}})");
    write("late", "scripts/main.luau", "local x = ");
    std::ofstream(packs / "datapacks.json") << R"({"schema_version": 1, "load_order": ["early", "plain", "late"]})";
    fs::create_directories(dir / "data");
    platform::datapacks::Load(dir / "data", {});

    const std::vector<platform::datapacks::PackFile> mains = platform::datapacks::FindInEach("SCRIPTS/main.luau");
    ASSERT_EQ(mains.size(), 2u);
    EXPECT_EQ(mains[0].pack, "early");
    EXPECT_EQ(mains[1].pack, "late");

    mod_report::Clear();
    script::Load();
    EXPECT_TRUE(script::Listens(Event::RuntimeStopping));
    EXPECT_EQ(mod_report::Entries().size(), 1u) << "the late pack's syntax error";
    script::Deliver();
    script::Stop();
    EXPECT_FALSE(script::Listens(Event::RuntimeStopping));
    platform::datapacks::Clear();
    mod_report::Clear();
    fs::remove_all(dir);
}

TEST(ScriptHost, NoPacksScriptsMakeNoHost) {
    platform::datapacks::Clear();
    script::Load();
    EXPECT_FALSE(script::Listens(Event::RuntimeStarted));
    script::Post(Event::RuntimeStarted);
    script::Deliver();
    script::Stop();
}

TEST(ScriptHost, TheCatalogNamesEveryEventOnce) {
    const auto events = script::Events();
    ASSERT_EQ(events.size(), static_cast<std::size_t>(Event::Count));
    for (std::size_t i = 0; i < events.size(); i++) {
        EXPECT_TRUE(events[i].name.starts_with("game.")) << events[i].name;
        for (std::size_t j = i + 1; j < events.size(); j++) {
            EXPECT_NE(events[i].name, events[j].name);
            if (!events[i].alias.empty()) {
                EXPECT_NE(events[i].alias, events[j].alias);
            }
        }
    }
}

} // namespace dc::test
