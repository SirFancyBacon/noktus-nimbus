#include "dungeon/party.hpp"

#include <string>
#include <utility>

#include "btactstatus.hpp"
#include "btitem.hpp"
#include "dngstatusdata.hpp"
#include "dun/gameloop.hpp"
#include "main.hpp"
#include "platform/config.hpp"
#include "script/bridges.hpp"
#include "script/host.hpp"
#include "userstatus.hpp"

namespace dc::dungeon {

using namespace dc::game;

namespace {

constexpr int kCharacters = 6;
// The ground Osmond can't be changed on (the quick change's change_blocked 2).
constexpr int kOsmondBarredGround = 10;

// A change asked and not yet made: the character, -1 none, and whose call asked.
int         g_asked = -1;
std::string g_asked_by;
// Whether a script's call made the change the game is showing, and whose.
bool        g_made_by_script = false;
std::string g_made_by;

bool KnockedOut(const CUserStatus &status, int chara) {
    return status.hp[chara] <= 0 || (status.life_step[chara] != 0 && status.next_hp[chara] <= 0) ||
           (status.ailments[chara] & AILMENT_KNOCKED_OUT) != 0;
}

} // namespace

quest::Switch SwitchRefusal(int chara) {
    if (mode != GAME_MODE_DUNGEON || UserStatus == nullptr) {
        return quest::Switch::NotInDungeon;
    }
    const CUserStatus &status = *UserStatus;
    if (chara < 0 || chara >= kCharacters || chara >= status.party_size) {
        return quest::Switch::NotInParty;
    }
    if (gameTask != GAME_TASK_PLAY || BtActStatus.action_on != 0 || KnockedOut(status, status.cur_chara)) {
        return quest::Switch::Busy;
    }
    if (status.res_limit_zone_current >= 0 && status.res_limit_zone_current < 6) {
        return quest::Switch::RestrictedZone;
    }
    if (status.cur_chara == CHARA_OSMOND && BtActStatus.ground_kind == kOsmondBarredGround) {
        return quest::Switch::OsmondGround;
    }
    if (KnockedOut(status, chara)) {
        return quest::Switch::KnockedOut;
    }
    return quest::Switch::Allowed;
}

void AskSwitch(int chara, std::string_view pack) {
    if (UserStatus != nullptr && chara == UserStatus->cur_chara) {
        ForgetSwitch();
        return;
    }
    g_asked = chara;
    g_asked_by = pack;
}

bool MakeAskedSwitch() {
    const int chara = std::exchange(g_asked, -1);
    if (chara < 0 || chara == UserStatus->cur_chara || SwitchRefusal(chara) != quest::Switch::Allowed) {
        return false;
    }
    // The quick change drops a lock-on, and keeps it with game.swap_keeps_lock_on, as nothing has moved.
    if (!platform::ConfigGet().swap_keeps_lock_on) {
        LockOffTargte();
    }
    oldUnitNow = UserStatus->cur_chara;
    g_made_by_script = true;
    g_made_by = std::exchange(g_asked_by, {});
    selectChrUnit(chara, 0);
    // The action state the quick change resets as it closes (BtMiniChrSelect_Loop), which the new character mustn't inherit.
    ResetStatusInfo();
    gameTask = GAME_TASK_CHARA_CHANGED;
    return true;
}

void ForgetSwitch() {
    g_asked = -1;
    g_asked_by.clear();
    g_made_by_script = false;
    g_made_by.clear();
}

void SwitchMade(int previous, int active, bool knocked_out) {
    const bool        by_script = std::exchange(g_made_by_script, false);
    const std::string by = std::exchange(g_made_by, {});
    if (previous == active || !script::Listens(script::Event::PartyActiveChanged)) {
        return;
    }
    const char *source = by_script ? "script" : knocked_out ? "knocked_out"
                                                            : "player";
    script::PostActiveChanged(previous, active, source, by);
}

} // namespace dc::dungeon
