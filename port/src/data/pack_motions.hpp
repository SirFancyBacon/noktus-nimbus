#pragma once

/**
 * @file
 * Motions from datapacks (docs/STANDARD_MOTIONS.md, "From packs"): a pack's model file, as export-model wrote it and a tool changed its
 * clips, changes the game's motions those clips are of (convert/pack_motion.hpp). Read only while a pack holds a model.
 */

#include <memory>
#include <string_view>

#include "data/motion_records.hpp"

namespace dc::data::pack_motions {

/**
 * The motion `alias` (its records `game`, as the data holds it) as the packs' model files change it; none where none does. Worked out once
 * a motion while the data and the packs stay as they are; what a file can't do is said once.
 */
std::shared_ptr<const motion_records::Records> Apply(std::string_view alias, const motion_records::Records &game);

/**
 * Works out, on a thread of its own, every motion of every model a pack holds a file for, so a motion's load finds it ready (a load before
 * it's done works its motion out itself). Nothing where no pack holds a model. As the game starts, once its packs are loaded.
 */
void Prepare();

} // namespace dc::data::pack_motions
