#pragma once

#include <string>
#include <vector>

#include "noktus/pack_manifest.hpp"
#include "places.hpp"

namespace noktus::launcher {

/** A datapack the game can load: a folder of the player's, or one that comes with the game. */
struct Pack {
    std::string             folder; /**< Its folder's name, which datapacks.json names it by. */
    std::string             name;   /**< modpack.json's, or the folder's. */
    std::string             version;
    std::string             author;
    std::string             description;
    noktus::packs::Manifest manifest;        /**< Its modpack.json, for what's wrong with the packs on together. */
    bool                    shipped = false; /**< One that comes with the game. */
    bool                    player = false;  /**< In the player's folder, which wins over a shipped one of the same name. */
    bool                    on = false;
    bool                    missing = false; /**< datapacks.json names it, but no folder holds it. */
    bool                    zip = false;     /**< Kept as <folder>.zip, which the game reads in place. */
};

/** One line of the game's mod report: a problem, a pack not loaded, or a conflict (two packs set one thing, the later winning). */
struct ReportEntry {
    std::string kind; /**< "problem", "refused" or "conflict". */
    std::string source;
    std::string message;
};

/** What the game found in the packs the last time it started (mod_report.json in the save folder). */
struct ModReport {
    bool                     found = false;
    std::vector<std::string> order; /**< The packs it found switched on, by folder, in order, loaded or not. */
    std::vector<ReportEntry> entries;
};

struct PackList {
    std::vector<Pack> packs;            /**< Those switched on first, in datapacks.json's order, then the rest by name. */
    std::string       problem;          /**< Why datapacks.json couldn't be read, if it couldn't: the game then loads none. */
    bool              defaults = false; /**< The player has no datapacks.json: these are the packs the game turns on by itself. */
    ModReport         report;           /**< The game's, from its last start. */
};

/** Every pack there is, and which the game loads. */
PackList ReadPacks(const Places &places);

/**
 * The packs on checked together, in this order, as the game will check them: which it won't load (a dependency that fails)
 * and what else is wrong.
 */
noktus::packs::Check CheckPacks(const std::vector<Pack> &packs);

/** Writes datapacks.json with the packs switched on, in this order, keeping anything else it holds. False, with the reason, if it can't. */
bool WritePacks(const Places &places, const std::vector<Pack> &packs, std::string &error);

/**
 * Copies a pack kept as a ZIP into the player's Mods folder, as <its name>.zip, for the game to read in place, and describes it in added.
 * False, with why, where the game couldn't read it (by its rules: platform/pack_zip.cpp), its name isn't a pack's, or the folder already
 * holds a pack of that name. A ZIP named as a pack the game ships is the player's copy of it, which the game loads instead.
 */
bool AddZipPack(const Places &places, const std::filesystem::path &archive, std::string &error, Pack *added = nullptr);

} // namespace noktus::launcher
