#pragma once

#include <functional>
#include <string>

#include "hooks/hooks.hpp"

/**
 * The dialog framework's hooks on villagers' talks (docs/HOOKS.md, "The hooks").
 */
namespace dc::dialog {

/** The dialog framework's villagers, by their number in their town (the talk hooks' villager): 0 to this, EdEventInfo.villagers' last. */
inline constexpr int kMostVillager = 15;

/**
 * Why a villager's talk starts.
 */
enum class TalkReason {
    Talk,     /**< Cross at the villager. */
    AutoTalk, /**< The villager speaks first as the player walks near (their talk_event_no): it can't be cancelled. */
};

/**
 * vanilla:dialog.talk: a villager's talk about to start (EdTalkModeInit), after the talk camera's draw and before the talk program
 * runs. Before handlers may cancel it (not a villager who speaks first): the villager doesn't talk and nothing of the program
 * happens. After handlers hear it once it's let through.
 */
struct Talk {
    /** The town, 0 Norune to 4 Yellow Drops (MapNo, which stays the town inside a house). */
    int town = -1;
    /** Inside a house. */
    bool interior = false;
    /** The villager, 0 to 15, as the dialog framework and quest documents number them (talk_chara_info_id). */
    int villager = -1;
    /** The villagers' message file's key, as gedit.e01.e01talk (NpcContext::mes_file_key); empty where the town has none. */
    std::string message_file;
    TalkReason  reason = TalkReason::Talk;
    /** The talk program asked for: 0x100, or the villager's own (talk_event_no) for one who speaks first. */
    int  program = 0x100;
    bool cancelled = false;
};

hooks::Event<Talk> &TalkHook();

/**
 * Runs the before handlers on a talk and checks what they leave: only the cancel comes back, and a villager who speaks first is
 * never cancelled. True when the talk goes ahead; otherwise talk.cancelled is set, and the game undoes the talk before telling
 * the cancelled handlers (TalkWasCancelled).
 */
bool TalkGoesAhead(Talk &talk);

/**
 * Tells the after handlers of a talk let through.
 */
void TalkStarted(const Talk &talk);

/**
 * Tells the cancelled handlers of a talk the game has undone.
 */
void TalkWasCancelled(const Talk &talk);

/**
 * vanilla:dialog.talk_line: a line a villager is about to say, after their talk program chose it, as retail's window makes it
 * (EdTalkMode): once per line shown, a plain line or an answer to a choice, never a choice prompt itself. Handlers may give another
 * message of the conversation's message file (a pack adds its own through its lang files).
 */
struct TalkLine {
    int         town = -1;
    bool        interior = false;
    int         villager = -1;
    std::string message_file;
    /** The talk's choice prompt (_SET_TALK_SELECT_MES's kind): -1 none, 0 a choice, 1 and 2 a shop, 3 an event, 4 shops. */
    int prompt = -1;
    /** The row chosen whose answer this is; -1 for a plain line. */
    int row = -1;
    /** The message the game would show. */
    int game_message = -1;
    /** The message shown: what handlers change. */
    int message = -1;
};

hooks::Point<TalkLine> &TalkLineHook();

/**
 * Runs the handlers on a line and checks what they leave: only the message comes back, kept where has_message says the window's
 * message file has it; otherwise the game's line stays. Returns the message to show.
 */
int RunTalkLine(const TalkLine &line, const std::function<bool(int message)> &has_message);

} // namespace dc::dialog
