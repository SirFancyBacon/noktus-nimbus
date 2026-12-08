#include "world/georama_view.hpp"

#include "editloop.hpp"
#include "editmapscript.hpp"
#include "main.hpp"

namespace dc::world {

bool InGeorama() {
    if (game::mode != game::GAME_MODE_EDIT) {
        return false;
    }
    const int town_mode = game::GameMode;
    return town_mode == game::ED_MODE_GEORAMA || town_mode == game::ED_MODE_GEORAMA_MENU_INIT || town_mode == game::ED_MODE_GEORAMA_MENU ||
           town_mode == game::ED_MODE_RETURN_MENU_GEORAMA;
}

} // namespace dc::world
