#pragma once

/**
 * @file
 * Scripts' state kept in saves (docs/SCRIPTING.md, "State in saves"; roadmap/MOD_API_LUAU.md, slice L7): each pack has a store of keys and
 * JSON-shaped values (game.save.get, set, migrate, version, Jeffie's names), which goes into the save's chronicle.dat as the game saves
 * (the chunk SCPT) and comes back as a save loads; a new game starts every store empty. A pack switched off keeps its store in the save.
 */

#include <cstddef>
#include <filesystem>
#include <optional>
#include <span>
#include <string_view>

#include "save/extension.hpp"
#include "script/api.hpp"

namespace dc::script {

/** The most a pack's per-player store holds, as JSON (game.save.profile_set). */
inline constexpr std::size_t kMostProfileBytes = 32 * 1024;

/**
 * Opens the packs' per-player stores (game.save.profile_get, profile_set), kept across saves in file (the save folder's
 * script_profile.json): read in place of those there were, empty where there's none or it can't be read. As the game starts, before the
 * scripts; the game's own call, so a test's stores never reach the player's.
 */
void OpenProfiles(const std::filesystem::path &file);

/** Writes the per-player stores to their file, where a call changed them since: as the game builds a save and at quit. False when it can't. */
bool WriteProfiles();

/** Empties and closes them, writing nothing (a test's). */
void CloseProfiles();

/** The most a pack's store holds, as JSON (Jeffie's API's limit). */
inline constexpr std::size_t kMostStateBytes = 128 * 1024;

/** Registers the stores' chunk with the save's extension. As the game starts, beside the other frameworks' chunks. */
void RegisterSaveChunk();

/** Every pack's store as the chunk the save holds; nothing where no pack has one. */
std::optional<save::ExtensionChunk> SaveStateChunk();

/**
 * The stores a save holds, in place of those there were; none (a new game, or a save without the chunk) empties them. Opens them: the
 * calls read and change them from here on, the load's own events included, though the game is still on the title as they arrive.
 */
void LoadStateChunk(const save::ExtensionChunk *chunk);

/** Empties and closes the stores as the title begins: no save is played until one loads or a new game begins. */
void CloseStores();

} // namespace dc::script
