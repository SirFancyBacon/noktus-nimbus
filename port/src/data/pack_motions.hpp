#pragma once

/**
 * @file
 * Motions from datapacks (docs/STANDARD_MOTIONS.md, "From packs"): a pack's model file, as export-model wrote it and a tool changed its
 * clips, changes the game's motions those clips are of (convert/pack_motion.hpp). Read only while a pack holds a model.
 */

#include <memory>
#include <string>
#include <string_view>

#include "data/motion_records.hpp"

namespace dc::data::pack_motions {

/**
 * The motion `alias` (its records `game`, as the data holds it) as the packs' model files change it for the model a ForModel names; none
 * where none does, or outside one. A pack's file changes the motions of the model it stands for (and that model's copies of the same
 * bytes), never another model's playing the same motion. Worked out once a motion and model while the data and the packs stay as they
 * are; what a file can't do is said once.
 */
std::shared_ptr<const motion_records::Records> Apply(std::string_view alias, const motion_records::Records &game);

/**
 * Works out, on a thread of its own, every motion of every model a pack holds a file for, so a motion's load finds it ready (a load before
 * it's done works its motion out itself). Nothing where no pack holds a model. As the game starts, once its packs are loaded.
 */
void Prepare();

/** While it lives, the motions this thread builds are for the model whose loaded bytes (its MDS) are at `mds`. Nested ones stand for their
 *  time. */
class ForModel {
public:
    explicit ForModel(const void *mds);
    ~ForModel();
    ForModel(const ForModel &) = delete;
    ForModel &operator=(const ForModel &) = delete;

private:
    std::string previous_;
};

} // namespace dc::data::pack_motions
