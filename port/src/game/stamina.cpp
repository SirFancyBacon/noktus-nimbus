#include "stamina.hpp"

#include <algorithm>
#include <format>

#include "btactstatus.hpp"
#include "btitem.hpp"
#include "combat/actions.hpp"
#include "combat/hits.hpp"
#include "combat/hooks.hpp"
#include "dngstatusdata.hpp"
#include "combat/trace.hpp"
#include "dun/gameloop.hpp"
#include "item/hooks.hpp"
#include "item/host.hpp"
#include "itemdata.hpp"
#include "mainitemmodel.hpp"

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

// The gauge's need or cost for an action, a cost scaled by the weapon in hand unless it is the whole gauge, then the hook's.
float Ask(float amount, int action, bool cost, bool scaled) {
    if (UserStatus == nullptr) {
        return amount; // no party to ask about (the tests'); the game always has one here
    }
    const int          character = UserStatus->cur_chara;
    const WEAPON_HAVE *weapon = EquippedWeapon(character);
    if (cost && scaled) {
        amount *= item::ScalesOf(HeldWeaponNo(character)).stamina; // the starting weapon's with none equipped, as its hits' poise
    }
    if (!combat::StaminaCostHook().Active()) {
        return amount;
    }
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
    return Ask(needs, action, false, false);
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
    return Ask(cost, action, true, true);
}

namespace {

void Take(float cost) {
    BtActStatus.action_gauge -= cost;
    if (BtActStatus.action_gauge <= 0.0f) {
        BtActStatus.action_gauge = 0.0f;
    }
}

} // namespace

void SpendStamina(float cost, int action) {
    Take(StaminaCost(cost, action));
}

bool FirstSwingStarts(int action) {
    if (!combat::StaminaCostHook().Active()) {
        return true;
    }
    const float needs = StaminaNeeds(0.0f, action);
    if (needs > 0.0f && BtActStatus.action_gauge < needs) {
        return false;
    }
    if (const float cost = StaminaCost(0.0f, action); cost > 0.0f) {
        Take(cost);
    }
    return true;
}

void SpendWholeGauge(int action) {
    Take(Ask(BtActStatus.action_gauge, action, true, false));
}

bool QuickItemUseGoesAhead(item::UseAction action) {
    const int   item_no = activeItem.item[activeItem.now];
    const float cost = item::QuickUseStaminaCost(item_no);
    if (cost > 0.0f && BtActStatus.action_gauge < cost) {
        if (combat::trace::On()) {
            combat::trace::Say(std::format("quick slot item {} refused: it costs {:g} of the gauge, which holds {:g}", item_no, cost, BtActStatus.action_gauge));
        }
        return false;
    }
    if (!item::QuickUseGoesAhead(action)) {
        return false;
    }
    if (cost > 0.0f) {
        Take(cost);
    }
    return true;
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
