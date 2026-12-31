#pragma once

#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace dc::game {
struct MONSTOR_MODEL;
} // namespace dc::game

/**
 * A pack's own monster species (docs/ENEMIES.md, "Custom species"): a document of its own each, gameplay/enemies/custom/
 * <namespace>.<name>.json (kind enemy), naming a retail species as its base, whose model, script, kind, motions and spheres it plays
 * with, and stating its own stats, poise, name and, if it likes, a model of its own drawn on the base's frames. Each takes a monster table
 * entry past retail's 167, in ID order, as custom items take numbers; entries depend on the packs loaded, so nothing saves one.
 */
namespace dc::enemies {

/** Retail's monster table's entries (MonstorTable); custom species follow. */
inline constexpr int kVanillaSpecies = 167;

/** The first name_no a custom species takes: its name is message 3000 + name_no (the lock-on window's), from 32,757, past every message
    retail's dungeon text uses and every one the custom items and copies answer (item::CustomMessage: 500 + a number below 0x7E00), to
    name_no's top, 32,767 (a s16): 3,011 custom species at most. */
inline constexpr int kCustomNameFirst = 29757;

/** The most custom species there are names for. */
inline constexpr int kMostCustomSpecies = 32767 - kCustomNameFirst + 1;

/** The longest name the lock-on window shows (MonsterNameDraw hides one of 20 characters or more). */
inline constexpr int kMostNameCharacters = 19;

/**
 * A custom species as its document states it.
 */
struct CustomSpecies {
    std::string                        id;
    int                                base = -1; /**< Its base's entry, a retail species. */
    std::string                        stats;     /**< Its document's stats object as JSON text (the species document's fields), checked as it was read; empty for none. */
    std::map<std::string, std::string> names;     /**< Its name by language file, en_gb and so on. */
    std::string                        model;     /**< A pack glTF drawn as its body (on the base's frames); empty for the base's own. */
    std::string                        file;      /**< Where it was read, for what's reported. */
    std::string                        elite_of_id;  /**< The species it is an elite of, as its document names it; empty for none. */
    int                                elite_of = -1; /**< That species' entry once every custom species is known; -1 for none. */
    int                                chance = 0;    /**< The percentage of that species' spawns it takes the place of, 1 to 100. */
};

/**
 * An elite of a species: a custom species that takes the place of some of its spawns (docs/ENEMIES.md, "Elites").
 */
struct Elite {
    int entry = -1; /**< The elite's entry. */
    int chance = 0; /**< The percentage of spawns it takes, 1 to 100. */
};

/** A species' elites, in ID order; none for a species without. */
std::vector<Elite> ElitesOf(int entry);

/**
 * The kinds a floor loads: its list (enemies::FloorSpecies), then each of its species' elites the list lacks, in the list's order and
 * then ID order, while there's room among a floor's nine; elites are loaded only to stand in for a spawn, never drawn themselves.
 */
std::vector<int> FloorKinds(int dungeon, int floor, bool back);

/**
 * Reads the custom species from the packs and the data, each named file once, and gives them their entries in ID order. Their rows are
 * made as the stats are read (LoadSpeciesStats). Runs after the items (its drops name them) and before the tags and floors that name it.
 */
void LoadCustomSpecies();

/** Forgets the custom species. */
void ClearCustomSpecies();

/** Retail's 167 and the custom species after them. */
int SpeciesCount();

/** A custom species by its entry, or null. */
const CustomSpecies *CustomSpeciesAt(int entry);

/** The custom species' entry an ID names, -1 for none. */
int CustomSpeciesEntry(std::string_view id);

/** The retail species an entry plays as: its own for a retail one, its base for a custom one; -1 for none. */
int SpeciesBase(int entry);

/**
 * The monster table's row a floor sets a kind up from (CMonstorUnit::SetupBaseModel): MonstorTable's for a retail entry, the custom species'
 * (its base's, with its stats and name) for one past; null for none.
 */
const game::MONSTOR_MODEL *SpeciesRow(int entry);

/** Sets a custom species' row, as the stats are read (LoadSpeciesStats). */
void SetCustomRow(int entry, const game::MONSTOR_MODEL &row);

/** Whether a row's name_no is a custom species' (no line of Steve's, nor the disc's text, names it). */
bool IsCustomName(int name_no);

/** A custom species' name in a language file's language (en_gb, then en_us, then its first, where it gives none); empty for none. */
std::string CustomSpeciesName(int entry, std::string_view language);

/**
 * The game's codes for a custom species' name, where a message window asks for message 3000 + its name_no (ClsMes's fallback); null for a
 * message no custom species has. Kept for the run.
 */
short *CustomSpeciesMessage(int message);

/** Whether an ID could name a custom species no loaded pack has (namespace:name, not vanilla), for rules that may name another pack's. */
bool CouldBeCustomSpecies(std::string_view id);

} // namespace dc::enemies
