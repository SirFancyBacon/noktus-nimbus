#include "economy/wallet.hpp"

#include "script/bridges.hpp"

namespace dc::economy {

namespace {

int g_script_calls = 0;

} // namespace

std::string_view MoneySourceWord(MoneySource source) {
    switch (source) {
        case MoneySource::ShopSale: return "shop_sale";
        case MoneySource::ShopBuy: return "shop_buy";
        case MoneySource::ShopDeal: return "shop_deal";
        case MoneySource::Pickup: return "pickup";
        case MoneySource::Stolen: return "stolen";
        case MoneySource::TrapCircle: return "trap_circle";
        case MoneySource::EscapeFee: return "escape_fee";
        case MoneySource::Quest: return "quest";
        case MoneySource::Debug: return "debug";
        case MoneySource::Defeat: return "defeat";
        case MoneySource::Script: return "script";
    }
    return "debug";
}

void SetMoney(game::CUserStatus *status, int money, MoneySource source) {
    if (status == nullptr) {
        return;
    }
    const int previous = status->money;
    // Stored as the game stores it, in its 16 bits.
    status->money = static_cast<u16>(money);
    if (status->money != previous && script::Listens(script::Event::MoneyChanged)) {
        const MoneySource told = source == MoneySource::Quest && g_script_calls > 0 ? MoneySource::Script : source;
        script::PostMoneyChanged(previous, status->money, MoneySourceWord(told));
    }
}

bool InScriptCall() {
    return g_script_calls > 0;
}

ScriptCallScope::ScriptCallScope() {
    g_script_calls++;
}

ScriptCallScope::~ScriptCallScope() {
    g_script_calls--;
}

} // namespace dc::economy
