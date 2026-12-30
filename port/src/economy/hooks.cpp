#include "economy/hooks.hpp"

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>
#include <vector>

namespace dc::economy {

namespace {

constexpr int kMostMoney = 0xFFFF;

hooks::Declaration GainDeclared() {
    return {
        .id = "vanilla:economy.gain",
        .kind = hooks::Kind::Value,
        .input = {{.name = "amount", .type = "number"}, {.name = "source", .type = "money_source"}},
        .output = {{.name = "amount", .type = "number"}},
        .summary = "Money the game is about to give the party, worked out and not yet added: the amount (more than 0) and what gives it "
                   "(pickup, shop_sale, shop_deal: a deal that comes out ahead, trap_circle: the money circle, quest). Handlers may "
                   "change the amount, 0 to 65,535; the wallet still stops at its most. A script's own game.economy.add isn't asked.",
    };
}

std::vector<hooks::FieldAccess<MoneyGain>> GainFields() {
    hooks::FieldAccess<MoneyGain> amount = hooks::NumberField("amount", &MoneyGain::amount);
    amount.set = [](MoneyGain &gain, double value) { gain.amount = static_cast<int>(std::lround(std::clamp(value, 0.0, static_cast<double>(kMostMoney)))); };
    hooks::FieldAccess<MoneyGain> source{
        .field = {.name = "source", .type = "money_source"}
    };
    source.text = [](const MoneyGain &gain) { return std::string(MoneySourceWord(gain.source)); };
    source.fits = hooks::OneOf({"pickup", "shop_sale", "shop_deal", "trap_circle", "quest"});
    return {std::move(amount), std::move(source)};
}

hooks::Point<MoneyGain> g_gain(GainDeclared(), GainFields());

} // namespace

hooks::Point<MoneyGain> &GainHook() {
    return g_gain;
}

int AskGain(int amount, MoneySource source) {
    if (amount <= 0 || InScriptCall() || !g_gain.Active()) {
        return amount;
    }
    MoneyGain told{.amount = amount, .source = source};
    g_gain.Run(told);
    return std::clamp(told.amount, 0, kMostMoney);
}

} // namespace dc::economy
