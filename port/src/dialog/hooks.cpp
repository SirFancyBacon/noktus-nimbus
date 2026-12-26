// nlohmann/json (through world/ids) before the game headers, whose one-letter macros it cannot stand.
#include "dialog/hooks.hpp"

#include <cmath>
#include <print>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "world/ids.hpp"

namespace dc::dialog {

namespace {

constexpr int kVillagerTowns = 5;    // the towns with villagers, Norune to Yellow Drops
constexpr int kMostVillager = 15;    // EdEventInfo.villagers' last
constexpr int kMostMessage = 0x7FFF; // a message file's ids are s16

// What a talk's choice prompt is, by _SET_TALK_SELECT_MES's kind: kinds 1 and 2 both open a shop with row 0.
std::string_view PromptWord(int prompt) {
    switch (prompt) {
        case 0:
            return "choice";
        case 1:
        case 2:
            return "shop";
        case 3:
            return "event";
        case 4:
            return "shops";
        default:
            return "none";
    }
}

// The towns' IDs, which a town field's match values must be.
std::vector<std::string_view> TownIds() {
    std::vector<std::string_view> towns;
    for (int town = 0; town < kVillagerTowns; town++) {
        towns.push_back(world::TownId(town));
    }
    return towns;
}

hooks::Declaration TalkDeclared() {
    return {
        .id = "vanilla:dialog.talk",
        .kind = hooks::Kind::Event,
        .input = {{.name = "town", .type = "town"},
                  {.name = "interior", .type = "flag"},
                  {.name = "villager", .type = "villager"},
                  {.name = "message_file", .type = "message_file"},
                  {.name = "reason", .type = "talk_reason"},
                  {.name = "program", .type = "number"}},
        .cancellable = true,
        .summary = "A villager's talk about to start, before its program runs. Cancelled, the villager doesn't talk and nothing of the "
                   "program happens; a villager who speaks first (auto_talk) can't be cancelled. After handlers hear it once it's let "
                   "through.",
    };
}

hooks::Event<Talk> g_talk(TalkDeclared());

hooks::Declaration TalkLineDeclared() {
    return {
        .id = "vanilla:dialog.talk_line",
        .kind = hooks::Kind::Value,
        .input = {{.name = "town", .type = "town"},
                  {.name = "interior", .type = "flag"},
                  {.name = "villager", .type = "villager"},
                  {.name = "message_file", .type = "message_file"},
                  {.name = "prompt", .type = "talk_prompt"},
                  {.name = "row", .type = "number"},
                  {.name = "game_message", .type = "talk_message"},
                  {.name = "message", .type = "talk_message"}},
        .output = {{.name = "message", .type = "talk_message"}},
        .summary = "A line a villager is about to say, after their talk program chose it, once per line shown (not a choice prompt): "
                   "another message of the conversation's message file, which a pack adds its own to through its lang files. A "
                   "message the file lacks leaves the game's.",
    };
}

std::vector<hooks::FieldAccess<TalkLine>> TalkLineFields() {
    hooks::FieldAccess<TalkLine> town{
        .field = {.name = "town", .type = "town"}
    };
    town.text = [](const TalkLine &line) { return std::string(world::TownId(line.town)); };
    town.fits = hooks::OneOf(TownIds());
    hooks::FieldAccess<TalkLine> prompt{
        .field = {.name = "prompt", .type = "talk_prompt"}
    };
    prompt.text = [](const TalkLine &line) { return std::string(PromptWord(line.prompt)); };
    prompt.fits = hooks::OneOf({"none", "choice", "shop", "event", "shops"});
    hooks::FieldAccess<TalkLine> message = hooks::WholeNumberField("message", "talk_message", &TalkLine::message, 0, kMostMessage);
    message.set = [](TalkLine &line, double value) { line.message = static_cast<int>(std::lround(value)); };
    return {std::move(town),
            hooks::WholeNumberField("villager", "villager", &TalkLine::villager, 0, kMostVillager),
            std::move(prompt),
            hooks::NumberField("row", &TalkLine::row),
            hooks::WholeNumberField("game_message", "talk_message", &TalkLine::game_message, 0, kMostMessage),
            std::move(message)};
}

hooks::Point<TalkLine> g_talk_line(TalkLineDeclared(), TalkLineFields());

} // namespace

hooks::Event<Talk> &TalkHook() {
    return g_talk;
}

bool TalkGoesAhead(Talk &talk) {
    talk.cancelled = false;
    Talk told = talk;
    g_talk.RunBefore(told);
    // Only the cancel comes back. A villager who speaks first mostly tells the story: their talk goes ahead whatever handlers say.
    if (told.cancelled && talk.reason == TalkReason::AutoTalk) {
        std::println("dialog.talk: villager {} speaks first, which can't be cancelled; the talk goes ahead", talk.villager);
    } else if (told.cancelled) {
        talk.cancelled = true;
        return false;
    }
    return true;
}

void TalkStarted(const Talk &talk) {
    g_talk.RunAfter(talk);
}

void TalkWasCancelled(const Talk &talk) {
    g_talk.RunCancelled(talk);
}

hooks::Point<TalkLine> &TalkLineHook() {
    return g_talk_line;
}

int RunTalkLine(const TalkLine &line, const std::function<bool(int message)> &has_message) {
    TalkLine told = line;
    g_talk_line.Run(told);
    // Only the message comes back; one no handler changed stays the game's.
    if (told.message == line.message) {
        return line.message;
    }
    if (told.message < 0 || told.message > kMostMessage || !has_message(told.message)) {
        std::println("dialog.talk_line: {} has no message {}; the game's {} stays", line.message_file.empty() ? "the talk's file" : line.message_file,
                     told.message, line.message);
        return line.message;
    }
    return told.message;
}

} // namespace dc::dialog
