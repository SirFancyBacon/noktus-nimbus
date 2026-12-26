#pragma once

/**
 * @file
 * The script events the hooks give (docs/SCRIPTING.md, "Events"; roadmap/MOD_API_LUAU.md, slice L4): while a script listens for one, an
 * after handler of its hook posts it to the host, its payload built then. With none listening the handler isn't there at all, so the
 * hook costs the game its one check as before, and the paths that branch on a hook having handlers stay as they were.
 */

#include "script/host.hpp"

namespace dc::script {

/** Adds (listened) or takes away the after handler that posts event to host: the host's ListenSink, for the game's host. */
void Bridge(Host &host, Event event, bool listened);

} // namespace dc::script
