#pragma once

/**
 * @file
 * Standard motions (docs/STANDARD_MOTIONS.md): a motion's key lists read from the standard glTF the converter wrote for it
 * (convert/standard_motion.hpp), word for word the disc's, which the game plays every motion from.
 */

#include <cstdint>
#include <memory>
#include <span>
#include <string>

#include "data/motion_records.hpp"

namespace dc::data::standard_motions {

/** The records a motion's .glb holds; none, with the reason in `why`, where it isn't one the converter writes or doesn't hold whole lists. */
std::shared_ptr<const motion_records::Records> Decode(std::span<const std::uint8_t> glb, std::string *why = nullptr);

/**
 * The loaded motion, weights or bind pose at `bytes`, read from its .glb by its name (a motion as the packs' model files change it,
 * data/pack_motions.hpp): none where its entry names none, or the file can't be read (said once a file). The last read are kept, so an area
 * loaded again doesn't read them again.
 */
std::shared_ptr<const motion_records::Records> Find(const void *bytes);

} // namespace dc::data::standard_motions
