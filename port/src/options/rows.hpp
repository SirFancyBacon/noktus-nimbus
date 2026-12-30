#pragma once

#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "platform/config.hpp"

namespace dc::options {

/**
 * One line of the options screen: a setting, a key binding or an action, with its strings and handlers.
 */
struct Row {
    const char *key = nullptr;                                                             /**< config.json name; options.<key> prefixes its strings. */
    const char *label = nullptr;                                                           /**< English label. */
    const char *help = nullptr;                                                            /**< English help text, or nullptr when the game's is used. */
    int         game_help = -1;                                                            /**< Game help message id, or -1. */
    int (*count)(const platform::Config &) = nullptr;                                      /**< Number of choices. */
    int (*get)(const platform::Config &) = nullptr;                                        /**< Current choice. */
    void (*set)(platform::Config &, int choice) = nullptr;                                 /**< Applies a choice. */
    std::string (*text)(const platform::Config &) = nullptr;                               /**< Value text when not one of names. */
    const char *names = nullptr;                                                           /**< English choice names separated by '|'. */
    void (*restore)(platform::Config &config, const platform::Config &defaults) = nullptr; /**< Reset when set(get(defaults)) is not enough. */
    const char *action = nullptr;                                                          /**< Input action a binding row edits, else nullptr. */
    void (*activate)() = nullptr;                                                          /**< Runs on confirm for an action row, else nullptr. */
    bool (*unavailable)() = nullptr;  /**< True while the row can change nothing (a pack it needs is off): its value shows unavailable_text and it
                                           can't be changed. nullptr: always available. */
    const char *unavailable_text = nullptr; /**< English value shown meanwhile; options.<key>.unavailable translates it. */
    int         pack = -1;    /**< A pack's setting (a pack's page): its pack in datapacks::Settings(), and */
    int         setting = -1; /**< the setting in it; its strings are the pack's, pack.<pack>.setting.<id>, .help, .choice.<choice id>. */
    int         enters = -1;  /**< A row that opens a page of its own (a pack's, from the Mods page): that page in Pages(); else -1. */
    const char *pack_action = nullptr; /**< A pack's action a binding row on its page edits (pack:action, input::pack_actions), else nullptr. */
};

/** Whether a row binds keys: one of the game's actions (Row::action) or a pack's (Row::pack_action). */
inline bool BindingRow(const Row &row) { return row.action != nullptr || row.pack_action != nullptr; }

/**
 * One tab of the options screen and the rows it lists.
 */
struct Page {
    const char          *name;        /**< English tab name; a page entered from a row, its heading as it is (a pack's name). */
    const char          *help;        /**< English help text. */
    std::span<const Row> rows;        /**< Rows in display order. */
    int                  parent = -1; /**< A page entered from a row of another (Row::enters), not a tab: that page; -1 for a tab. */
};

/**
 * Every page of the options screen: the tabs in their order (TabCount of them), then the pages entered from their rows (each pack's).
 */
std::span<const Page> Pages();

/**
 * Keeps Pages() as they are while the options screen is open, though packs' scripts bind and unbind actions meanwhile: made again
 * once it closes.
 */
void HoldPages(bool held);

/**
 * The New Game window (save/character_settings.hpp): while shown, Pages() is one page, "Character", of a row for each option a character
 * keeps, as Options shows each. Made as it's shown; the title shows it as a new character is begun.
 */
void SetCharacterPages(bool shown);
bool CharacterPagesShown();

/**
 * How many of Pages() are tabs: the first ones.
 */
int TabCount();

/**
 * Localisation key of a page's name: options.page.<name in lower case>; its help adds .help.
 */
std::string PageKey(const char *name);

/**
 * Every string the rows draw themselves, as the key and English pairs LocalizeText takes.
 */
std::vector<std::pair<std::string, std::string>> RowStrings();

/** How many values a row steps through, which it holds now, and setting one: a pack's setting's (Row::pack) or the row's own. */
int  RowCount(const Row &row, const platform::Config &config);
int  RowGet(const Row &row, const platform::Config &config);
void RowSet(const Row &row, platform::Config &config, int choice);

/** A row's label and help, in the game's language: the pack's strings for a pack's setting, else options.<key>.label and .help. */
std::string RowLabel(const Row &row);
std::string RowHelp(const Row &row);

/**
 * Value text a row shows, with " *" appended when the setting applies at the next start.
 */
std::string RowValue(const Row &row, const platform::Config &config);

/**
 * Whether a row can change nothing now (Row::unavailable, or held): its value says why, or a held row its held value, and it has no choice
 * to step to.
 */
bool RowUnavailable(const Row &row);

/**
 * Whether a pack holds the row's setting while a character is in play (platform::ConfigHeldBy): shown greyed at the held value, its help
 * saying which pack holds it.
 */
bool RowHeld(const Row &row);

/**
 * Moves a setting one choice left or right, wrapping from end to end when asked. Returns whether it moved.
 */
bool StepRow(const Row &row, platform::Config &config, int direction, bool wrap);

/**
 * Puts every setting of the page back to its default: on a pack's page, that pack's only.
 */
void ResetPage(const Page &page, platform::Config &config);

/**
 * Binds an action to a single key or button name ("F", "Mouse2", "Gamepad:paddle2"), replacing its keys.
 */
void SetBinding(platform::Config &config, std::string_view action, std::string_view key);

/**
 * Binds a pack's action to a single key or button name, replacing the pack's keys (config.json's input.pack_bindings); false, changing
 * nothing, for a name that's no key or button a pack's action takes.
 */
bool SetPackBinding(platform::Config &config, std::string_view action, std::string_view key);

/**
 * Starts the Calibrate HDR row's two steps, Peak Brightness then Paper White, or refuses when HDR isn't being sent.
 */
void BeginHdrCalibration();

/**
 * Rebuilds the window sizes the Resolution row offers for the window's monitor.
 */
void ListResolutions();

/**
 * Asks for the monitor's display modes ahead of Options, as the game starts, and asks again only after a display changes.
 */
void ListDisplayModesAhead();

} // namespace dc::options
