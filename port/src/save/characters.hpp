#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace dc::save {

// Characters (roadmap/NEW_GAME_SETTINGS.md; docs/PC.md, "Saves"): each game begun at New Game is a character with a folder of its own,
// <save root>/saves/characters/N (N from 1), holding its numbered saves, its autosave, its state.json and character.json, its name and
// the settings chosen for it. The save screens list the saves of the character in play. Saves from before characters (numbered folders
// and the autosave straight under saves/) move once into character 1.

/** The folder holding every character's, <save root>/saves. */
std::filesystem::path SaveTopRoot();

/** The folder holding the characters' folders, saves/characters. */
std::filesystem::path CharactersRoot();

/** A character's folder, from 1. */
std::filesystem::path CharacterDirectory(int character);

/** The character a folder's name stands for (its number, from 1), or 0 for any other name. */
int CharacterNumber(std::string_view name);

/** Every character's number, ascending, whatever its folder holds. */
std::vector<int> CharacterNumbers();

/**
 * The character being played, from 1; 0 for one begun at New Game that hasn't been saved yet, whose folder its first save makes
 * (CharacterEnsure).
 */
int  CharacterInPlay();
void SetCharacterInPlay(int character);

/**
 * The character whose game is being played: CharacterInPlay, except while the load screen shows another character's saves, when the
 * one played was kept aside (SetPlayedAside). Scripts ask this, so browsing the list never changes the character they're told of.
 */
int  CharacterPlayed();
/** Keeps character aside as the one played while the load screen browses others (0 too: a new game not saved yet). */
void SetPlayedAside(int character);
/** Ends that: the load screen closed, or a load made another character the one played. */
void ClearPlayedAside();

/**
 * What character.json holds: the character's name as it was begun, and its settings (roadmap/NEW_GAME_SETTINGS.md), as JSON text of an
 * object (kept as text so this header needs no JSON library: retail's headers define macros it can't stand).
 */
struct Character {
    std::string name;
    std::string settings = "{}";
};

/** Reads a character's character.json into out; false without one, or one that isn't JSON (out then keeps its defaults). */
bool CharacterRead(int character, Character &out);

/** Writes a character's character.json durably, its folder made first. */
bool CharacterWrite(int character, const Character &character_data);

/** The character begun at New Game, until its first save gives it a folder; and after, what that wrote. */
Character &NewCharacter();

/**
 * Gives the character in play a folder if it hasn't one: a new character the first free number, claimed by making it (another copy of
 * the game taking one moves it to the next), with NewCharacter() written into it; one in play its own, made again if it's gone. False
 * where none can be made. Every write of a save asks it first.
 */
bool CharacterEnsure();

/** The character last loaded or saved, from 1; 0 for none. Kept in saves/characters/state.json. */
int  LastCharacter();
bool SetLastCharacter(int character);

/**
 * Moves saves from before characters (the numbered folders, the autosave and state.json straight under saves/) into a character of their
 * own, made with no name and the game's own settings: the first free number, character 1 the first time; a name already taken there stays
 * where it is, said in `error` (and moves into a character of its own at the next start). True when nothing was left to move. Run at
 * start-up; an interrupted move (saves/characters/moving.json names the character) is finished into the same character at the next.
 */
bool CharactersMigrate(std::string &error);

/** At start-up: CharactersMigrate, then the last character in play (for the title's load screen). */
void CharactersStart();

} // namespace dc::save
