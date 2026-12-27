#include <gtest/gtest.h>

#include <filesystem>
#include <format>
#include <fstream>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "hooks/hooks.hpp"
#include "platform/mod_report.hpp"
#include "script/api.hpp"
#include "script/attach.hpp"
#include "script/host.hpp"
#include "tests/script_pack_fixture.hpp"

// The mod API's version 1 scripts (port/src/tests/packs_v1/scripted, README.md there): a pack made for 1.0 that uses every call, event,
// hook and attached script's handler, run as the game runs it, headless. Every later build must run it with nothing reported, and every
// name the game declares must be one a fixture pack uses, so the fixtures grow with the API and a name 1.0 promised never goes.
namespace dc::test {

namespace {

namespace fs = std::filesystem;
namespace mod_report = platform::mod_report;

// The names a pack can use, as the fixture prints them reached.
std::set<std::string> Declared() {
    std::set<std::string> names;
    for (const script::Call &call : script::Calls()) {
        names.insert(std::format("call {}.{}", call.domain, call.name));
    }
    for (const script::EventInfo &event : script::Events()) {
        names.insert(std::format("event {}", event.name));
        if (!event.alias.empty()) {
            names.insert(std::format("event {}", event.alias));
        }
    }
    for (const hooks::Hook *hook : hooks::All()) {
        if (hook->Declared().id.starts_with("vanilla:") && hook->TakesScripts()) {
            names.insert(std::format("hook {}", hook->Declared().id));
        }
    }
    for (const script::AttachHandler &handler : script::AttachHandlers()) {
        names.insert(std::format("attached {} {}", script::OfWord(handler.of), handler.name));
    }
    for (const script::AttachDecision &decision : script::AttachDecisions()) {
        names.insert(std::format("attached {} {}", script::OfWord(decision.of), decision.name));
    }
    return names;
}

} // namespace

TEST(ScriptFixtures, TheVersionOnePackUsesEveryNameWithNothingReported) {
    ScriptPackRun run("script_fixtures", fs::path(__FILE__).parent_path() / "packs_v1/scripted", "scripted", ScriptPackRun::Roomy());
    const int     skeleton = enemies::SpeciesEntry("vanilla:skeleton_soldier");
    ASSERT_GE(skeleton, 0);
    const fishing::Species *fish = fishing::FindSpecies("vanilla:fish_0");
    ASSERT_NE(fish, nullptr);

    // The first tick: runtime.started, whose handler makes every call and then waits a tick.
    script::Deliver();
    script::Deliver();

    FireEveryHookAndEvent(skeleton, fish);
    script::Deliver();
    script::Stop();

    for (const mod_report::Entry &entry : mod_report::Entries()) {
        ADD_FAILURE() << entry.source << ": " << entry.message;
    }
    std::set<std::string> reached;
    for (const std::string &text : run.printed) {
        if (!text.starts_with("reached ")) {
            continue;
        }
        std::string what = text.substr(8);
        if (what.starts_with("attached ")) {
            // "attached <kind> <handler> <thing>...": the thing's ID and what follows aren't the name.
            const std::size_t kind_end = what.find(' ', 9);
            const std::size_t handler_end = what.find(' ', kind_end + 1);
            what = what.substr(0, handler_end);
        }
        reached.insert(std::move(what));
    }
    for (const std::string &name : Declared()) {
        EXPECT_TRUE(reached.contains(name)) << name << ": no fixture pack uses it (port/src/tests/packs_v1/README.md)";
    }
    // The other way: every name 1.0 gave is still there and reached (a handler dropped from its kind would otherwise just never run).
    std::ifstream names(fs::path(__FILE__).parent_path() / "packs_v1/scripted.names");
    ASSERT_TRUE(names.good());
    int frozen = 0;
    for (std::string name; std::getline(names, name);) {
        if (name.empty() || name.starts_with('#')) {
            continue;
        }
        frozen++;
        EXPECT_TRUE(reached.contains(name)) << name << ": 1.0 gave it, and it's gone or no longer reached";
    }
    EXPECT_GT(frozen, 0);
    EXPECT_TRUE(reached.contains("waited")) << "the calls' handler went on after its wait";
}

} // namespace dc::test
