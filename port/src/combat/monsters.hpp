#pragma once

/**
 * @file
 * Monsters' combat spheres by document (docs/COMBAT_ACTIONS.md, "Monsters"): the spheres a species hits with, is hit on and blocks with,
 * and those that keep the player out, which its script sets as it starts (_SET_DMG_COL, _SET_BODY_COL, _SET_GUARD_FRAME, _SET_MOV_COL).
 * A pack's `gameplay/combat/monsters.json` replaces them for the species it names, each list it gives replacing what the script sets for
 * it, its frames each action's own (the model's key table). The game's own monsters keep their scripts: the document of them is
 * exported (`darkcloud --export-monster-combat`) from the disc's scripts, for a pack to start from. This header includes no PS2 headers.
 */

#include <array>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

namespace dc::combat::monsters {

/** A sphere it hits with (or a capsule, `point` to `end`): live just after `after` until short of `until`, frames from its action's first. */
struct Attack {
    int         action = 0;
    std::string name; /**< Its action's name, for the reader. */
    double      after = 0.0;
    double      until = 0.0;
    std::string point;
    std::string end; /**< A capsule's other end (`"capsule": [point, end]`); empty for a sphere. */
    float       radius = 0.0f;
    int         damage = 0;
    int         flags = 0;
    int         kind = 0;
    float       angle = 0.0f; /**< Kind 3's throw, in degrees from its facing; 0 away from it. */
    float       poise = 0.0f;   /**< Poise damage each hit deals (combat/hits.hpp). */
    float       stamina = 0.0f; /**< Stamina damage each hit deals to a guard. */
};

/** A sphere it's hit on (or a capsule, `point` to `end`): always, or just after `after` to `to` (included) of its action. */
struct Body {
    std::optional<int>  action;
    std::string         name;
    double              after = 0.0;
    double              to = 0.0;
    std::string         point;
    std::string         end; /**< A capsule's other end; empty for a sphere. */
    float               radius = 0.0f;
    std::array<int, 6>  damage_taken = {100, 100, 100, 100, 100, 100}; /**< Percent of each character's damage it takes. */
};

/** Frames it blocks on: `from` to `to`, both included, whole frames. */
struct Guard {
    int         action = 0;
    std::string name;
    int         from = 0;
    int         to = 0;
};

/** A sphere that keeps the player out. */
struct Move {
    std::string point;
    float       radius = 0.0f;
};

/** A species' lists; one left out keeps what its script sets. */
struct Species {
    std::optional<std::vector<Attack>> attacks;
    std::optional<std::vector<Body>>   body;
    std::optional<std::vector<Guard>>  guard;
    std::optional<std::vector<Move>>   move;
};

/** The most each list may hold: the slots a monster has. */
inline constexpr std::size_t kMostAttacks = 16, kMostBody = 16, kMostGuards = 3, kMostMoves = 12;

/** Reads every pack's document (gameplay/combat/monsters.json), the lowest priority's first, a species named again replacing it. */
void LoadMonsters();

/** A species' lists by its table entry (enemies/species.hpp), or none where no document names it. */
const Species *Find(int entry);

/** Reads a document from its text alone (for tests and tools); false, with `why`, where it isn't one, the species then none. */
bool LoadMonstersText(std::string_view text, std::string *why = nullptr);

/** A species' lists as a document's entry. */
nlohmann::json ToJson(const Species &species);

/** A species' ID and the files its spheres come from: its model (dun/monstor/<model>) and its script (dun/monstor/<script>.stb). */
struct SpeciesFiles {
    std::string id;
    std::string model;
    std::string script;
};

/**
 * Writes each species' spheres as its script sets them as it starts, from the data's scripts and key tables (dun/monstor/<model>.game.json),
 * as a monsters' document: every list of every species, its windows on the narrowest action holding them. False where it can't be written.
 */
bool Export(std::span<const SpeciesFiles> species, const std::filesystem::path &file);

} // namespace dc::combat::monsters
