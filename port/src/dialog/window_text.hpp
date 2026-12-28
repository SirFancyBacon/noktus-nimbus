#pragma once

#include <string>
#include <string_view>

#include "dialog/framework.hpp"

/**
 * A session's page as one message of the game's text, for a host to make its window from (docs/DIALOG_FRAMEWORK.md): the villagers'
 * conversations (dialog/npc.cpp) and the questions packs' scripts ask (dialog/script_choice.cpp).
 */
namespace dc::dialog {

/** The colour tag a choice's label is wrapped in, or none for the window's own colour. */
std::string_view ColourTag(const ChoiceItem &item);

/**
 * The view as one message: the page's lines, then the choices in view. first_row is the row the choices start on, cursor_row the one the
 * hand stands on (-1 for a page without choices).
 */
std::string WindowText(const ActiveView &view, int &first_row, int &cursor_row);

} // namespace dc::dialog
