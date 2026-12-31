#pragma once

/**
 * @file
 * Monsters' combat spheres from a pack's document (combat/monsters.hpp, docs/COMBAT_ACTIONS.md "Monsters"): a species a document names
 * has the lists it gives in place of its script's, its script's calls for them left undone; DC_MONSTER_COMBAT_CHECK=1 instead lets the
 * script set them and says whether the document's are the same. And the export of the game's own, from the disc's scripts.
 */

#include <filesystem>

namespace dc::game {

class CMonstorUnit;

/** The lists a script sets that a document can replace. */
enum class MonsterList { Attacks, Body, Guard, Move };

/** A floor's kind of monster `slot` is the monster table's `entry` (SetupBaseModel). */
void MonsterCombatNoteKind(int slot, int entry);

/**
 * Before monster `monster`'s script starts it (of the floor's kind `slot`), its model in place: which of its lists a document replaces,
 * placed on its model (a list none of whose entries places keeps the script's).
 */
void MonsterCombatBeforeSetup(CMonstorUnit &unit, int monster, int slot);

/** After the script started it: the document's lists put in, or with DC_MONSTER_COMBAT_CHECK compared with the script's. */
void MonsterCombatAfterSetup(CMonstorUnit &unit, int monster);

/** Monster `monster`'s capsules' other ends placed where its model is posed now, as its slots' own points are (in its draw). */
void MonsterCombatPlaceEnds(CMonstorUnit &unit, int monster);

/** Monster `monster` released (its slots emptied): its capsules' ends dropped with them. */
void MonsterCombatReleased(int monster);

/**
 * The species table entry a live monster (0 to 15) was set up from, or -1.
 */
int MonsterCombatSpecies(int monster);

/**
 * The species table entry the floor's kind `slot` (0 to 8) was loaded from, or -1.
 */
int MonsterCombatKindSpecies(int slot);

/**
 * How many of the floor's kinds are its list's (enemies::FloorKinds): a spawn is drawn among them, the elites loaded after them only
 * standing in for one. -1 for every kind the floor loaded.
 */
void MonsterCombatSetDrawnKinds(int count);

/** The kinds a spawn is drawn among, of the `loaded` the floor has (CMonstorUnit::model_count). */
int MonsterCombatDrawnKinds(int loaded);

/**
 * The kind a spawn drawn as `kind` is (docs/ENEMIES.md, "Elites"): one of its species' elites among the floor's `loaded` kinds, by their
 * chances, or itself. One random number where its species has an elite loaded; none otherwise, so a floor without elites draws as retail.
 */
int MonsterCombatEliteKind(int kind, int loaded);

/**
 * The other end of monster `monster`'s body slot `slot` where it's a capsule (docs/COMBAT_ACTIONS.md, "Capsules") placed since it filled
 * the slot, or none (a sphere, or a capsule not yet drawn, which tests as the sphere at its point).
 */
const float *MonsterCombatBodyEnd(int monster, int slot);

/** The other end of monster `monster`'s attack slot `slot` where it's a capsule, or none. */
const float *MonsterCombatAttackEnd(int monster, int slot);

/** Whether monster `monster`'s `list` is the document's, so its script's calls for it do nothing. */
bool MonsterCombatReplaced(int monster, MonsterList list);

/**
 * Describes hit record `record`, just made by monster `monster`'s attack sphere `sphere` (combat/hits.hpp): its species, the action the
 * sphere is live in (the document's, or the narrowest of the model's key table holding its window), the point it rides on, and the poise
 * and stamina a document's attack gives it.
 */
void MonsterCombatDescribeAttack(CMonstorUnit &unit, int monster, int sphere, int record);

/** Describes hit record `record`, made by a shot monster `monster` fired. */
void MonsterCombatDescribeShot(int monster, int record);

/**
 * Writes every species' spheres as its script sets them as it starts, from the data's scripts and key tables, as a monsters' document
 * (darkcloud --export-monster-combat FILE): a pack's starting point. False where it can't be written.
 */
bool ExportMonsterCombat(const std::filesystem::path &file);

} // namespace dc::game
