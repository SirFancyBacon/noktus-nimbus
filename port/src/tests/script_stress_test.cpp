#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

#include "platform/mod_report.hpp"
#include "script/host.hpp"
#include "script/state.hpp"
#include "tests/script_pack_fixture.hpp"

// The performance baseline's script stress pack (tools/harness/packs/script_stress, tools/harness/README.md, "Baseline"), which baseline.py
// times in play on a release build: here it must run as the game runs it, headless, with nothing reported, so a change to the API that
// breaks it shows in the tests rather than as a baseline with no scripts' figures. Its time isn't judged here (a debug build, a busy
// machine): the turns are roomy.
namespace dc::test {

TEST(ScriptStress, TheStressPackRunsWithNothingReported) {
    namespace fs = std::filesystem;
    ScriptPackRun run("script_stress", fs::path(__FILE__).parent_path() / "../../../tools/harness/packs/script_stress", "script_stress",
                      ScriptPackRun::Roomy());
    const int     skeleton = enemies::SpeciesEntry("vanilla:skeleton_soldier");
    ASSERT_GE(skeleton, 0);
    const fishing::Species *fish = fishing::FindSpecies("vanilla:fish_0");
    ASSERT_NE(fish, nullptr);

    // 1,200 ticks, past the second of the pack's saves (each 600), with every hook and event every 10th.
    for (int tick = 1; tick <= 1200; tick++) {
        if (tick % 10 == 0) {
            FireEveryHookAndEvent(skeleton, fish);
        }
        script::Deliver();
    }

    const std::optional<save::ExtensionChunk> chunk = script::SaveStateChunk();
    ASSERT_TRUE(chunk.has_value()) << "the pack's store is empty: its work loop never reached a save";
    const nlohmann::json kept = nlohmann::json::parse(chunk->payload.begin(), chunk->payload.end(), nullptr, false);
    const nlohmann::json tick = kept.is_discarded() ? nlohmann::json() : kept.value("/script_stress/values/stress/tick"_json_pointer, nlohmann::json());
    EXPECT_EQ(tick, 1200) << "the work loop didn't keep up a tick at a time: " << chunk->payload.size() << " bytes kept";

    script::Stop();
    for (const platform::mod_report::Entry &entry : platform::mod_report::Entries()) {
        ADD_FAILURE() << entry.source << ": " << entry.message;
    }
}

} // namespace dc::test
