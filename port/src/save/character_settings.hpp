#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace dc::save {

// A character's settings (roadmap/NEW_GAME_SETTINGS.md; docs/PC.md, "Character settings"): the options each character keeps of its own,
// chosen in the New Game window and kept in its character.json. The game's own are Element Quick Select, the Button Layout and the Camera;
// a pack adds any of its settings marked "character" (docs/DOCUMENTS.md, "Pack settings"). While a character is played its values are laid
// over the player's (platform/config.hpp), so Options shows and changes the character's, and config.json keeps the player's own.

/** The game's own options a character keeps, as config.json keys. */
std::vector<std::string> CoreCharacterKeys();

/**
 * At start-up, after the packs and their documents are read: the keys a character keeps (the game's, the packs'), and Options' changes to
 * them going to the character in play.
 */
void CharacterSettingsStart();

/**
 * Lays a character's settings (JSON text of an object by key; a key it doesn't give is the player's) over the player's, and reads again
 * the documents a pack's character settings set where their values changed (gameplay/qol/features.json, the item tables' patches).
 */
void ApplyCharacterSettings(std::string_view settings);

/**
 * Begins a new character at New Game: none in play, its settings the player's own as they stand (Options at the title), laid over so the
 * New Game window's changes are the new character's (kept in NewCharacter, which its first save writes).
 */
void BeginNewCharacter();

/** Back to the player's own values, and the documents read again with them where a character's had changed them: at the title. */
void ClearCharacterSettings();

/** The character keys' values in play now, JSON text of an object by key: what the New Game window begins a character with. */
std::string CharacterSettingsNow();

/** The character in play's settings as its character.json holds them ("{}" for none, or one not yet saved: NewCharacter's). */
std::string CharacterSettingsOf(int character);

} // namespace dc::save
