#include "dngmessageman.hpp"

#include <array>
#include <cstddef>

#include "dun/gameloop.hpp"
#include "script/bridges.hpp"
#include "userstatus.hpp"

namespace dc::game {

namespace {

// Port: the thirst warning each character's scripts were last told of (game.player.thirst_changed).
enum class ThirstTold { None, Low, Empty };
std::array<ThirstTold, 6> g_thirst_told = {};

constexpr s32 kMessageDisplayFrames = 0xF0;

} // namespace

void CDngMessageMan::LimmitZone() {
    int zone = UserStatus->res_limit_zone_current;

    if (zone >= 0 && zone < 6) {
        message = 0xB;
        insert_mes_1 = UserStatus->cur_chara + 0x32;
    }

    if (UserStatus->res_limit_zone_current == RES_LIMIT_ZONE_NO_WEAPON_CHANGE) {
        message = 0xD;
    }

    if (UserStatus->res_limit_zone_current == RES_LIMIT_ZONE_THIRST) {
        message = 0xE;
    }

    timer = kMessageDisplayFrames;
    steev_window = 0;
}

void CDngMessageMan::SetStatus_Dry(float water_max, float water_before, float water_now) {
    float     threshold = 0.1f * water_max;
    const int shown = message; // Port: the warning before, for game.player.thirst_changed's edges

    if (threshold < water_now && message == 0xAA) {
        message = -1;
    }

    if (0.0f < water_now && message == 0xAB) {
        message = -1;
    }

    if (threshold <= water_before + 0.5f && !(threshold <= water_now - 0.5f) && message == -1) {
        message = 0xAA;
        timer = kMessageDisplayFrames;
        steev_window = 0;
    }

    if (water_now <= 0.0f && (message == -1 || message == 0xAB)) {
        message = 0xAB;
        timer = 0x9FFF6;
        steev_window = 0;
    }

    // Port: scripts hear the warnings as each first comes up for the character (game.player.thirst_changed): not again as the window
    // comes back after a menu or another message, while the water stays as it was; cleared as the game clears them.
    const int chara = UserStatus->cur_chara;
    if (chara >= 0 && chara < static_cast<int>(g_thirst_told.size())) {
        ThirstTold &told = g_thirst_told[static_cast<std::size_t>(chara)];
        // Above the warning's own band (it comes up from a tenth and a half unit over), not inside it.
        if (threshold <= water_now - 0.5f) {
            told = ThirstTold::None;
        } else if (water_now > 0.0f && told == ThirstTold::Empty) {
            told = ThirstTold::Low;
        }
        const ThirstTold now = message == 0xAB ? ThirstTold::Empty : message == 0xAA ? ThirstTold::Low : told;
        if (message != shown && now != told && static_cast<int>(now) > static_cast<int>(told)) {
            told = now;
            if (script::Listens(script::Event::ThirstChanged)) {
                script::PostThirstChanged(chara, water_now, water_max, now == ThirstTold::Empty);
            }
        }
    }
}

void CDngMessageMan::SetSteevMes(int first) {
    if (timer <= 0) {
        message = first + steev_index;
        timer = kMessageDisplayFrames;
        steev_window = 1;
        steev_index++;

        if (steev_index > 9) {
            steev_index = 0;
        }
    }
}

void DngMessForgetThirst() {
    g_thirst_told.fill(ThirstTold::None);
}

} // namespace dc::game
