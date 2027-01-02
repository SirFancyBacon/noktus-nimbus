#pragma once

#include <filesystem>
#include <string_view>
#include <vector>

#include "memorycardaccess.hpp"

namespace dc::save {

// The port keeps no memory card. Its saves are the character in play's (save/characters.hpp), in its folder
// <save root>/saves/characters/C: a folder for each save, named after the number its board shows, N + 1 for
// the game's file N, holding save.dat, the image retail wrote to the card as darkcloudN; its autosave; and
// its state.json beside them.

/**
 * Returns the folder holding the character in play's save folders and state.json; for a character not yet
 * saved, one no character has (saves/characters/0), which a save makes real first (CharacterEnsure).
 */
std::filesystem::path SaveSlotsRoot();

/**
 * The autosave's file number; its folder is saves/autosave, which no numbered save can take.
 */
constexpr int kSaveSlotAutosave = -2;

/**
 * The save being played as the player numbers saves, 1 up (file N's is N + 1): the one last loaded or written; 0 for none, a new game
 * or one loaded from the autosave until it's saved to a numbered save.
 */
int  SlotInPlay();
void SetSlotInPlay(int slot);

/**
 * Returns the folder holding file_no's save.
 */
std::filesystem::path SaveSlotDirectory(int file_no);

/**
 * Returns the path of file_no's save.dat.
 */
std::filesystem::path SaveSlotPath(int file_no);

/**
 * Returns the path of the shared state.json.
 */
std::filesystem::path SaveStatePath();

/**
 * Returns the file a save folder's name stands for, or -1 for any other name.
 */
int SaveSlotFileNo(std::string_view name);

/**
 * Returns the file of every save folder's name, ascending, whatever each holds: a folder without a
 * whole save, or a file under such a name, keeps its number from a new save too.
 */
std::vector<int> SaveSlotFiles();

/**
 * Returns the lowest file number that the ascending files do not hold.
 */
int SaveSlotFirstFree(const std::vector<int> &files);

/**
 * What the save and load screens list.
 */
struct SaveSlotList {
    std::vector<int>                 files; /**< Every save file, readable or not. */
    std::vector<game::SAVEDATA_INFO> saves; /**< The readable ones, ascending by file. */
    std::vector<int>                 missing; /**< The file_no of each save naming items no loaded pack provides. */
};

extern SaveSlotList SaveSlots;

/**
 * Set while the save screen saves to a new file, which then never replaces one.
 */
extern bool SaveSlotNew;

/**
 * Set while the load screen lists characters rather than saves (save/characters.hpp): SaveSlots then holds a board for each character,
 * its newest save's, with its character's number as its file_no.
 */
extern bool SaveSlotsAreCharacters;

/** A character's card's title on that list (game:character_card): its key in the port's strings, and the English, %1 the number. */
inline constexpr const char *kCharacterCardKey = "save.character_card";
inline constexpr const char *kCharacterCardText = "Character %1";

/**
 * Returns the screens' board count: one per readable save and, on the save screen, a last one for a
 * new save.
 */
int SaveSlotRows(const SaveSlotList &list, bool new_save);

/**
 * Returns the board showing file_no; a file with no board of its own gives the new save's board, or
 * the first one.
 */
int SaveSlotRow(const SaveSlotList &list, int file_no, bool new_save);

/**
 * Returns the file a board stands for; the new save's board stands for the first free file.
 */
int SaveSlotFileAt(const SaveSlotList &list, int row);

} // namespace dc::save
