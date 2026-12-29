#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "game/foot_ik.hpp"

/**
 * The legs document (docs/MODEL_FRAMEWORK.md, "Feet on the ground"): the legs a monster's model stands on, by its frames, where foot IK
 * can't find them by the rig's names (Dran's three-bone hind legs), or none to keep its pose; gameplay/visuals/legs.json. Every pack's is
 * read, the lowest priority's first, a species named again replacing it.
 */
namespace dc::world::legs {

/** Reads every pack's document. */
void Load();

/** The legs a species' model stands on as the document names them, by its monster table entry; null where no document names it. */
const std::vector<game::foot_ik::LegNames> *ForMonster(int entry);

/** Reads one document from its text in place of the packs' (for tests); false, `why` saying why, where it can't be read. */
bool LoadText(std::string_view text, std::string *why);

} // namespace dc::world::legs
