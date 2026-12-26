// nlohmann/json before the game headers, whose one-letter macros it cannot stand.
#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <filesystem>
#include <format>
#include <fstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "dialog/hooks.hpp"
#include "editloop.hpp"
#include "editloop3.hpp"
#include "hooks/hooks.hpp"
#include "itemdata.hpp"
#include "main.hpp"
#include "npcharacter.hpp"
#include "platform/datapacks.hpp"
#include "platform/mod_report.hpp"
#include "quest/framework.hpp"
#include "quest/host.hpp"
#include "quest/quests.hpp"
#include "savedata.hpp"
#include "tests/platform_fixture.hpp"
#include "tests/stub_game.hpp"

namespace dc::test {

using namespace dc::platform;

namespace {

namespace fs = std::filesystem;

std::vector<mod_report::Entry> Problems() {
    std::vector<mod_report::Entry> found;
    std::ranges::copy_if(mod_report::Entries(), std::back_inserter(found), [](const mod_report::Entry &entry) { return entry.kind == mod_report::Kind::Problem; });
    return found;
}

// The messages of a talk's file, for RunTalkLine's check: Norune's villager 0's first lines and a pack's added 5000.
bool HasMessage(int message) {
    return message == 20 || message == 21 || message == 26 || message == 5000;
}

// A line of Norune's villager 0, the game showing message.
dialog::TalkLine Line(int villager, int message) {
    return {.town = 0, .villager = villager, .message_file = "gedit.e01.e01talk", .game_message = message, .message = message};
}

// A data folder with packs beside it, the rules read from them.
class TalkLineRules : public ::testing::Test {
protected:
    StubGame game;
    fs::path directory = fs::canonical(fs::temp_directory_path()) / std::format("dc_dialog_hooks_{}", ProcessId());

    void SetUp() override {
        fs::remove_all(directory);
        fs::create_directories(directory / "data");
        quest::SetGame(&game);
        mod_report::Clear();
    }

    void TearDown() override {
        quest::SetGame(nullptr);
        datapacks::Clear();
        hooks::LoadRules();
        mod_report::Clear();
        fs::remove_all(directory);
    }

    void Write(const std::string &id, nlohmann::json body) const {
        body["schema_version"] = 2;
        body["kind"] = "hook_rule";
        body["id"] = id;
        body["hook"] = "vanilla:dialog.talk_line";
        std::string file = id;
        std::ranges::replace(file, ':', '.');
        const fs::path path = directory / "datapacks/a/gameplay/hooks" / (file + ".json");
        fs::create_directories(path.parent_path());
        std::ofstream(path) << body.dump();
    }

    void Load() const {
        std::ofstream(directory / "datapacks/datapacks.json") << R"({"schema_version": 1, "load_order": ["a"]})";
        datapacks::Load(directory / "data", {});
        hooks::LoadRules();
    }

    // Whether a problem names the rule and says text.
    static bool Said(const std::string &rule, const std::string &text) {
        return std::ranges::any_of(Problems(), [&](const mod_report::Entry &entry) { return (entry.source + entry.message).contains(rule) && entry.message.contains(text); });
    }
};

} // namespace

TEST(TalkHooks, ATalkGoesAheadUnlessTheLastWordCancels) {
    mod_report::Clear();
    hooks::Event<dialog::Talk> &hook = dialog::TalkHook();
    ASSERT_FALSE(hook.Active()) << "no handler: the one branch";

    // Its handlers hold this test's locals: taken away however the test ends.
    struct Cleared {
        ~Cleared() { dialog::TalkHook().Clear(); }
    } cleared;

    std::vector<std::string> heard;
    hook.AddBefore(
        [&](dialog::Talk &talk) {
            heard.push_back("first");
            talk.cancelled = true;
            // Not outputs: the game keeps its own.
            talk.villager = 9;
            talk.program = 0x104;
        },
        5, "first");
    hook.AddBefore([](dialog::Talk &) { throw std::runtime_error("broken"); }, 3, "broken");
    hook.AddAfter([&](const dialog::Talk &talk) { heard.push_back(std::format("after {} {}", talk.villager, talk.program)); }, 0, "after");
    hook.AddCancelled([&](const dialog::Talk &talk) { heard.push_back(std::format("cancelled {} {}", talk.villager, talk.program)); }, 0, "cancelled");

    // Cancelled: only the cancel comes back, and no other half is told yet: the game undoes the talk first, then tells the cancelled
    // handlers the talk as the game has it.
    dialog::Talk talk{.town = 0, .villager = 3, .message_file = "gedit.e01.e01talk"};
    EXPECT_FALSE(dialog::TalkGoesAhead(talk));
    EXPECT_TRUE(talk.cancelled);
    EXPECT_EQ(talk.villager, 3);
    EXPECT_EQ(heard, (std::vector<std::string>{"first"}));
    dialog::TalkWasCancelled(talk);
    EXPECT_EQ(heard, (std::vector<std::string>{"first", "cancelled 3 256"}));
    ASSERT_EQ(Problems().size(), 1u) << "the broken handler is switched off and reported";
    EXPECT_NE(Problems()[0].message.find("broken"), std::string::npos);

    // A villager who speaks first can't be cancelled: the talk goes ahead.
    heard.clear();
    talk = {.town = 0, .villager = 3, .reason = dialog::TalkReason::AutoTalk, .program = 0x104};
    EXPECT_TRUE(dialog::TalkGoesAhead(talk));
    EXPECT_FALSE(talk.cancelled);
    dialog::TalkStarted(talk);
    EXPECT_EQ(heard, (std::vector<std::string>{"first", "after 3 260"}));

    // A later handler may undo the cancel.
    heard.clear();
    hook.AddBefore([](dialog::Talk &talk) { talk.cancelled = false; }, -1, "undo");
    talk = {.town = 1, .villager = 2};
    EXPECT_TRUE(dialog::TalkGoesAhead(talk));
    EXPECT_EQ(heard, (std::vector<std::string>{"first"}));
    hook.Clear();
    EXPECT_FALSE(hook.Active());
    mod_report::Clear();
}

// The game's side of the talk hook (EdTalkModeInit), on the Mayor of Norune (villager 13, whose supplies a quest holds back from
// his talk script while it runs) in the first villager slot.
TEST(TalkHooks, ACancelledTalkIsUndoneBeforeTheCancelledHandlersHearIt) {
    using namespace dc::game;
    constexpr int kMayor = 13;

    // As things stood before the talk: another villager's talk over, no save to ask for items.
    struct Kept {
        int        map = MapNo;
        int        interior = EdInteriorFlag;
        int        event_no = EdVillagerInfo[0].talk_event_no;
        int        id = EdVillager[0].villager_id;
        int        status = EdVillager[0].event_status;
        int        other_id = EdVillager[1].villager_id;
        CSaveData *save = SaveData;
        int        npc_id = EdEventInfo.talk_npc_id;
        int        prompt = EdEventInfo.talk_select_prompt;

        ~Kept() {
            dialog::TalkHook().Clear();
            quest::QuestHostTalkOpened();
            MapNo = map;
            EdInteriorFlag = interior;
            EdVillagerInfo[0].talk_event_no = event_no;
            EdVillager[0].villager_id = id;
            EdVillager[0].event_status = status;
            EdVillager[1].villager_id = other_id;
            SaveData = save;
            EdEventInfo.talk_npc_id = npc_id;
            EdEventInfo.talk_select_prompt = prompt;
        }
    } kept;

    MapNo = 0;
    EdInteriorFlag = 0;
    SaveData = nullptr;
    EdVillager[0].villager_id = kMayor;
    EdVillager[0].event_status = 0;
    EdVillager[1].villager_id = 0; // the other villager the earlier talk was with
    EdVillagerInfo[0].talk_event_no = 0x104;
    // The quests are registered once a process (QuestHostSetup); a test before may have cleared them.
    quest::QuestHostSetup();
    dialog::NpcContext mayor;
    mayor.map_no = 0;
    mayor.npc_id = kMayor;
    if (!quest::TakesOver(mayor, quest::Retail::MayorSupplies)) {
        quest::RegisterAllQuests();
    }
    ASSERT_EQ(EdTalkModeInit(&EdVillager[1], 4, EdTalkStart::Debug), 1) << "the debug pad's talk, which isn't asked";
    quest::QuestHostTalkOpened();
    EdEventInfo.talk_npc_id = 1;
    EdEventInfo.talk_select_prompt = 2;
    const CNPCharacter *talked = EdNowTalkChara();

    std::vector<std::string> heard;
    dialog::TalkHook().AddBefore(
        [&](dialog::Talk &talk) {
            heard.push_back(std::format("before {} held {}", talk.villager, quest::QuestHostPlayerAllItemCheck(ITEM_BREAD)));
            talk.cancelled = true;
        },
        0, "test");
    dialog::TalkHook().AddCancelled(
        [&](const dialog::Talk &talk) {
            heard.push_back(std::format("cancelled {}: talking to {} prompt {} held {}", talk.villager, EdNowTalkCharaInfoID(),
                                        EdEventInfo.talk_select_prompt, quest::QuestHostPlayerAllItemCheck(ITEM_BREAD)));
        },
        0, "test");
    dialog::TalkHook().AddAfter([&](const dialog::Talk &talk) { heard.push_back(std::format("after {} program {}", talk.villager, talk.program)); }, 0,
                                "test");

    // The debug pad's talk isn't asked.
    EXPECT_EQ(EdTalkModeInit(&EdVillager[1], 4, EdTalkStart::Debug), 1);
    EXPECT_TRUE(heard.empty());
    quest::QuestHostTalkOpened();
    EdEventInfo.talk_npc_id = 1;
    EdEventInfo.talk_select_prompt = 2;

    // Cancelled: no talk, and everything as it was before it was asked, the Mayor's hold released, before the cancelled
    // handlers hear it.
    EXPECT_EQ(EdTalkModeInit(&EdVillager[0], -1, EdTalkStart::Cross), 0);
    EXPECT_EQ(heard, (std::vector<std::string>{"before 13 held 1", "cancelled 13: talking to 4 prompt 2 held 0"}));
    EXPECT_EQ(EdNowTalkChara(), talked);
    EXPECT_EQ(EdNowTalkCharaInfoID(), 4);
    EXPECT_EQ(EdEventInfo.talk_npc_id, 1);
    EXPECT_EQ(EdEventInfo.talk_select_prompt, 2);
    EXPECT_EQ(quest::QuestHostPlayerAllItemCheck(ITEM_BREAD), 0);

    // A villager who speaks first isn't cancelled: the talk starts, with his own program, and the after handlers hear it.
    heard.clear();
    EXPECT_EQ(EdTalkModeInit(&EdVillager[0], -1, EdTalkStart::SpeaksFirst), 1);
    EXPECT_EQ(heard, (std::vector<std::string>{"before 13 held 1", "after 13 program 260"}));
    EXPECT_EQ(EdNowTalkCharaInfoID(), kMayor);
    EXPECT_EQ(EdEventInfo.talk_npc_id, 0);
    EXPECT_EQ(EdEventInfo.talk_select_prompt, -1);
    EXPECT_EQ(quest::QuestHostPlayerAllItemCheck(ITEM_BREAD), 1) << "held until the talk's first tick";
}

TEST(TalkHooks, ATalkLineKeepsOnlyAMessageTheFileHas) {
    hooks::Point<dialog::TalkLine> &hook = dialog::TalkLineHook();
    ASSERT_FALSE(hook.Active()) << "no handler: the one branch";

    struct Cleared {
        ~Cleared() { dialog::TalkLineHook().Clear(); }
    } cleared;

    EXPECT_EQ(dialog::RunTalkLine(Line(0, 20), HasMessage), 20) << "no handler: the game's line";

    // Handlers run by priority, each seeing what the one before left; only the message comes back.
    std::vector<int> seen;
    hook.Add(
        [&](dialog::TalkLine &line) {
            seen.push_back(line.message);
            line.message = 26;
            line.villager = 5;
        },
        5, "first");
    hook.Add(
        [&](dialog::TalkLine &line) {
            seen.push_back(line.message);
            if (line.game_message == 21) {
                line.message = 5000;
            }
        },
        0, "second");
    EXPECT_EQ(dialog::RunTalkLine(Line(0, 20), HasMessage), 26);
    EXPECT_EQ(seen, (std::vector<int>{20, 26}));
    EXPECT_EQ(dialog::RunTalkLine(Line(0, 21), HasMessage), 5000) << "a pack's added message";

    // A message the file lacks, or one below 0, leaves the game's.
    hook.Add([](dialog::TalkLine &line) { line.message = line.game_message == 20 ? 999 : -1; }, -5, "missing");
    EXPECT_EQ(dialog::RunTalkLine(Line(0, 20), HasMessage), 20);
    EXPECT_EQ(dialog::RunTalkLine(Line(0, 21), HasMessage), 21);
}

TEST(TalkHooks, AnIdLikeNumberFitsOnlyAsAWholeNumberInItsRange) {
    const hooks::Hook *hook = hooks::Find("vanilla:dialog.talk_line");
    ASSERT_NE(hook, nullptr);
    EXPECT_TRUE(hook->TakesRules());
    EXPECT_TRUE(hook->TakesWholeNumbers("villager"));
    EXPECT_TRUE(hook->TakesWholeNumbers("game_message"));
    EXPECT_FALSE(hook->TakesWholeNumbers("town"));
    EXPECT_FALSE(hook->TakesWholeNumbers("row")) << "a number not matched on";
    EXPECT_EQ(hook->CheckValue("villager", "15"), hooks::Fit::Fits);
    for (const char *wrong : {"16", "-1", "3.5", "3x", "", "toan"}) {
        EXPECT_EQ(hook->CheckValue("villager", wrong), hooks::Fit::Wrong) << wrong;
    }
    EXPECT_EQ(hook->CheckValue("game_message", "32767"), hooks::Fit::Fits);
    EXPECT_EQ(hook->CheckValue("game_message", "32768"), hooks::Fit::Wrong);
    EXPECT_FALSE(dialog::TalkHook().TakesWholeNumbers("villager")) << "an event matches nothing";

    // A whole-number field has a type of its own, which the schemas' HOOK_MATCH says how to write; never "number".
    EXPECT_THROW((void) hooks::WholeNumberField("villager", "number", &dialog::TalkLine::villager, 0, 15), std::logic_error);
    for (const hooks::Hook *declared : hooks::All()) {
        for (const hooks::Field &field : declared->Declared().input) {
            if (declared->TakesWholeNumbers(field.name)) {
                EXPECT_NE(field.type, "number") << declared->Declared().id << " " << field.name;
            }
        }
    }
}

TEST_F(TalkLineRules, ARuleGivesAVillagerAnotherLine) {
    Write("a:baker", {
                         {"if",        {{"town", "vanilla:norune"}, {"villager", 0}, {"game_message", {20, 21}}}},
                         {"condition", {{"party_member", "xiao"}}                                               },
                         {"set",       {{"message", 5000}}                                                      }
    });
    Write("a:plain_lines", {
                               {"if",       {{"villager", 1}, {"prompt", "none"}}},
                               {"set",      {{"message", 26}}                    },
                               {"priority", -1                                   }
    });
    Load();
    EXPECT_TRUE(Problems().empty()) << Problems()[0].message;
    ASSERT_TRUE(dialog::TalkLineHook().Active());

    EXPECT_EQ(dialog::RunTalkLine(Line(0, 20), HasMessage), 20) << "Xiao isn't in the party yet";
    game.party = 2;
    EXPECT_EQ(dialog::RunTalkLine(Line(0, 20), HasMessage), 5000);
    EXPECT_EQ(dialog::RunTalkLine(Line(0, 21), HasMessage), 5000);
    EXPECT_EQ(dialog::RunTalkLine(Line(0, 26), HasMessage), 26) << "another of their lines";
    EXPECT_EQ(dialog::RunTalkLine(Line(2, 20), HasMessage), 20) << "another villager";
    dialog::TalkLine matataki = Line(0, 20);
    matataki.town = 1;
    EXPECT_EQ(dialog::RunTalkLine(matataki, HasMessage), 20) << "another town";

    EXPECT_EQ(dialog::RunTalkLine(Line(1, 20), HasMessage), 26) << "a plain line";
    dialog::TalkLine answer = Line(1, 20);
    answer.prompt = 0;
    answer.row = 2;
    EXPECT_EQ(dialog::RunTalkLine(answer, HasMessage), 20) << "an answer to a choice";
}

TEST_F(TalkLineRules, ARuleThatCantBeUsedIsRefused) {
    Write("a:villager_16", {
                               {"if",  {{"villager", 16}}},
                               {"set", {{"message", 21}} }
    });
    Write("a:villager_text", {
                                 {"if",  {{"villager", "3"}}},
                                 {"set", {{"message", 21}}  }
    });
    Write("a:castle", {
                          {"if",  {{"town", "vanilla:dark_heaven_castle"}}},
                          {"set", {{"message", 21}}                       }
    });
    Write("a:town_number", {
                               {"if",  {{"town", 0}}    },
                               {"set", {{"message", 21}}}
    });
    Write("a:next_line", {
                             {"add", {{"message", 1}}}
    });
    Write("a:half_line", {
                             {"set", {{"message", 20.5}}}
    });
    Write("a:far_line", {
                            {"set", {{"message", 40000}}}
    });
    Write("a:float_match", {
                               {"if",  {{"game_message", 80.0}}},
                               {"set", {{"message", 21}}       }
    });
    Write("a:float_line", {
                              {"set", {{"message", 86.0}}}
    });
    Write("a:by_id", {
                         {"set", {{"message", "vanilla:bread"}}}
    });
    Write("a:the_row", {
                           {"if",  {{"row", 1}}     },
                           {"set", {{"message", 21}}}
    });
    Load();
    EXPECT_FALSE(dialog::TalkLineHook().Active()) << "every one refused";
    EXPECT_EQ(Problems().size(), 11u);
    EXPECT_TRUE(Said("villager_16", "16 is not a value villager holds"));
    EXPECT_TRUE(Said("villager_text", "which isn't a whole number"));
    EXPECT_TRUE(Said("castle", "is not a value town holds"));
    EXPECT_TRUE(Said("town_number", "which isn't a word, an ID or a #tag"));
    EXPECT_TRUE(Said("next_line", "message takes a whole number to set, not to multiply or add to"));
    EXPECT_TRUE(Said("half_line", "set.message must be a whole number"));
    EXPECT_TRUE(Said("float_match", "if.game_message holds 80.0, which isn't a whole number"));
    EXPECT_TRUE(Said("float_line", "set.message must be a whole number")) << "86.0 is written as a fraction, as the schema refuses it";
    EXPECT_TRUE(Said("far_line", "40000 is not a value message holds"));
    EXPECT_TRUE(Said("by_id", "set.message must be a whole number"));
    EXPECT_TRUE(Said("the_row", "holds 1, which isn't a word, an ID or a #tag")) << "a number not matched on, as before";
}

} // namespace dc::test
