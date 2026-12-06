#pragma once

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

/**
 * What the game found in the packs as it started (docs/DOCUMENTS.md, "What is reported"): each problem a reader reported
 * and each conflict, where two packs set the same thing and the later won. The lines go to the log as they are found;
 * the whole is written to mod_report.json in the save folder once the packs are read, for the launcher's Mods page.
 */
namespace dc::platform::mod_report {

enum class Kind {
    Problem,  /**< Something a pack holds that couldn't be used, or was left out. */
    Refused,  /**< A pack not loaded: a dependency failed. */
    Conflict, /**< Two packs set the same thing; the later one's is used. */
};

/**
 * One pack's value in a conflict.
 */
struct Value {
    std::string source; /**< The file that set it. */
    std::string value;  /**< What it set, as JSON; empty where it added to or took from a list. */
};

struct Entry {
    Kind               kind = Kind::Problem;
    std::string        source; /**< The file or pack it is about, as the log names it: for a conflict, the winner's. */
    std::string        message;
    std::string        part;   /**< A conflict's: what both set, as "vanilla:bread vol". */
    std::vector<Value> values; /**< A conflict's: each pack's, the earlier first, the winner last. */
};

/**
 * Adds one entry. It is not printed here: each caller prints its own line as it always has.
 */
void Add(Kind kind, std::string_view source, std::string_view message);

/**
 * Adds a conflict over part: earlier's value, then the winner's.
 */
void AddConflict(std::string_view part, Value earlier, Value winner, std::string_view message);

/**
 * The packs switched on and found, by folder, in datapacks.json's order (the later winning), loaded or refused: the report's head.
 */
void SetOrder(std::vector<std::string> order);

/**
 * Forgets every entry and the order, as the packs are read again.
 */
void Clear();

const std::vector<Entry> &Entries();

/**
 * Writes the entries to file as a mod_report document. False when it can't be written.
 */
bool Write(const std::filesystem::path &file);

} // namespace dc::platform::mod_report
