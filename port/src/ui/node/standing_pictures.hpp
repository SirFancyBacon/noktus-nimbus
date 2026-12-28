#pragma once

#include <string_view>

namespace dc::game {
class CTexture;
} // namespace dc::game

/**
 * Retail's menu sheets the framework may draw where the area hasn't loaded them (docs/UI_FRAMEWORK.md, "Drawing"): only the
 * dungeon loads `itempack`, the HUD's gauges, yet the HUD that scripts draw in a town takes its frame from it. Such a sheet is read once
 * from the converted data, packs' pictures for it included, into a texture of the framework's own, outside the area's texture manager and
 * its budget; the area's own copy is used wherever it has one.
 */
namespace dc::ui::node {

/**
 * A listed sheet by its name, made the first time it's asked for (and again in another language); null for a name not listed, or one that
 * can't be read, which is said once.
 */
game::CTexture *StandingPicture(std::string_view name);

} // namespace dc::ui::node
