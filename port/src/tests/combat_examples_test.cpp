// The combat framework's examples as docs/COMBAT_FRAMEWORK.md writes them, run: what the page shows a pack doing, it does.

#include <gtest/gtest.h>

#include <filesystem>
#include <format>
#include <fstream>
#include <sstream>
#include <string>

#include "economy/hooks.hpp"
#include "economy/wallet.hpp"
#include "platform/mod_report.hpp"
#include "script/bridges.hpp"
#include "script/host.hpp"
#include "data_fixture.hpp"
#include "tests/script_pack_fixture.hpp"

namespace dc::test {

namespace {

namespace fs = std::filesystem;

// The first Luau block after a heading of the page.
std::string ScriptUnder(const std::string &heading) {
    std::ifstream     file(fs::path(__FILE__).parent_path() / "../../../docs/COMBAT_FRAMEWORK.md");
    std::stringstream text;
    text << file.rdbuf();
    const std::string page = text.str();
    const auto        at = page.find("\n" + heading + "\n");
    if (at == std::string::npos) {
        return {};
    }
    const std::string opening = "```lua\n";
    const auto        start = page.find(opening, at);
    const auto        end = start == std::string::npos ? std::string::npos : page.find("\n```", start + opening.size());
    return end == std::string::npos ? std::string() : page.substr(start + opening.size(), end - start - opening.size() + 1);
}

} // namespace

// "A Dark Souls mod": all the money lost at a fall, given back on reaching that floor of that dungeon, once, however much it was; what a
// full wallet can't take waits for the next visit; a second fall first replaces it.
TEST(CombatExamples, TheDarkSoulsMoneyComesBackOnTheFloorItWasLostOn) {
    const std::string script = ScriptUnder("## A Dark Souls mod");
    ASSERT_FALSE(script.empty()) << "the page's script";
    const fs::path pack = fs::canonical(fs::temp_directory_path()) / std::format("dc_combat_examples_{}", ProcessId());
    fs::remove_all(pack);
    fs::create_directories(pack / "scripts");
    std::ofstream(pack / "scripts/main.luau") << script;
    {
        ScriptPackRun run("combat_examples_run", pack, "souls", ScriptPackRun::Roomy());
        EXPECT_TRUE(platform::mod_report::Entries().empty()) << platform::mod_report::Entries().front().message;

        EXPECT_EQ(economy::AskSpend(250, economy::MoneySource::Defeat, 500), 500) << "a fall takes it all";
        EXPECT_EQ(economy::AskSpend(40, economy::MoneySource::Stolen, 500), 40) << "a thief takes what the game says";

        run.game.money = 0;
        script::PostDungeonDefeated(1, 3, 500, 0);
        script::Deliver();
        script::PostFloorEntered(1, 2);
        script::Deliver();
        EXPECT_EQ(run.game.money, 0) << "another floor";
        script::PostFloorEntered(2, 3);
        script::Deliver();
        EXPECT_EQ(run.game.money, 0) << "that floor of another dungeon";
        script::PostFloorEntered(1, 3);
        script::Deliver();
        EXPECT_EQ(run.game.money, 500) << "back where it was lost";
        script::PostFloorEntered(1, 3);
        script::Deliver();
        EXPECT_EQ(run.game.money, 500) << "once";

        // Two falls: the second's loss replaces the first's.
        script::PostDungeonDefeated(1, 3, 500, 0);
        script::Deliver();
        script::PostDungeonDefeated(2, 1, 120, 0);
        script::Deliver();
        run.game.money = 0;
        script::PostFloorEntered(1, 3);
        script::Deliver();
        EXPECT_EQ(run.game.money, 0) << "the first is gone";
        script::PostFloorEntered(2, 1);
        script::Deliver();
        EXPECT_EQ(run.game.money, 120);

        // More than one call gives, all of it back.
        run.game.money = 0;
        script::PostDungeonDefeated(1, 3, 50000, 0);
        script::Deliver();
        script::PostFloorEntered(1, 3);
        script::Deliver();
        EXPECT_EQ(run.game.money, 50000);
        // A wallet near full takes what it can; the rest comes on the next visit.
        script::PostDungeonDefeated(1, 3, 10000, 0);
        script::Deliver();
        run.game.money = 60000;
        script::PostFloorEntered(1, 3);
        script::Deliver();
        EXPECT_EQ(run.game.money, 65535);
        run.game.money = 0;
        script::PostFloorEntered(1, 3);
        script::Deliver();
        EXPECT_EQ(run.game.money, 4465);
        script::PostFloorEntered(1, 3);
        script::Deliver();
        EXPECT_EQ(run.game.money, 4465) << "and no more";
    }
    fs::remove_all(pack);
}

} // namespace dc::test
