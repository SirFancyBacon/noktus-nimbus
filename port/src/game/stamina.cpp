#include "stamina.hpp"

#include <algorithm>

#include "btactstatus.hpp"
#include "btitem.hpp"
#include "combat/actions.hpp"
#include "combat/hits.hpp"
#include "combat/hooks.hpp"
#include "dngstatusdata.hpp"
#include "dun/gameloop.hpp"
#include "itemdata.hpp"

namespace dc::game {

namespace {

// The full guard's action, held (movechara.cpp's R1).
constexpr int kGuardAction = 9;

} // namespace

combat::hits::MoveStep StaminaMove(int character, int action) {
    const combat::hits::MoveStep retail = combat::hits::RetailMove(static_cast<combat::Character>(character), action, false);
    if (retail.move != combat::hits::Move::Unknown) {
        return retail;
    }
    if (character == 0 && action == 14) {
        return {.move = combat::hits::Move::Charged};
    }
    if ((character == 1 && action == 11) || character == 5) {
        return {.move = combat::hits::Move::Shot};
    }
    return retail;
}

namespace {

float Ask(float amount, int action, bool cost) {
    if (!combat::StaminaCostHook().Active()) {
        return amount;
    }
    const int                     character = UserStatus->cur_chara;
    const WEAPON_HAVE            *weapon = EquippedWeapon(character);
    const combat::hits::MoveStep move = StaminaMove(character, action);
    return combat::RunStaminaCost({.character = character,
                                   .weapon = weapon != nullptr ? weapon->item_no : -1,
                                   .action = action,
                                   .move = move.move,
                                   .step = move.step,
                                   .gauge = BtActStatus.action_gauge,
                                   .cost = cost,
                                   .amount = amount});
}

} // namespace

float StaminaNeeds(float needs, int action) {
    return Ask(needs, action, false);
}

bool StaminaEnough(float needs, int action) {
    const float wanted = StaminaNeeds(needs, action); // asked before the gauge is read, which a handler may change
    return BtActStatus.action_gauge >= wanted;
}

bool StaminaFull(float needs, int action) {
    const float wanted = StaminaNeeds(needs, action);
    return static_cast<s32>(BtActStatus.action_gauge) >= wanted;
}

float StaminaCost(float cost, int action) {
    return Ask(cost, action, true);
}

void SpendStamina(float cost, int action) {
    BtActStatus.action_gauge -= StaminaCost(cost, action);
    if (BtActStatus.action_gauge <= 0.0f) {
        BtActStatus.action_gauge = 0.0f;
    }
}

float StaminaRegen(float gain) {
    if (!combat::StaminaRegenHook().Active()) {
        return gain;
    }
    const int          character = UserStatus->cur_chara;
    const WEAPON_HAVE *weapon = EquippedWeapon(character);
    return combat::RunStaminaRegen({.character = character,
                                    .weapon = weapon != nullptr ? weapon->item_no : -1,
                                    .speed = NowWeaponHave != nullptr ? NowWeaponHave->speed : 0,
                                    .gauge = BtActStatus.action_gauge,
                                    .guarding = BtActStatus.action_no == kGuardAction,
                                    .gain = gain});
}

} // namespace dc::game
