#pragma once

/**
 * The wallet's hooks (docs/HOOKS.md): vanilla:economy.gain and vanilla:economy.spend, money the game is about to give the party or take.
 */

#include "economy/wallet.hpp"
#include "hooks/hooks.hpp"

namespace dc::economy {

/**
 * vanilla:economy.gain: money the game is about to give the party, worked out and not yet added: money picked up in a dungeon, an
 * item sold from the bag, a deal on the shop's board that comes out ahead, the money circle, a quest's reward. Handlers may change
 * the amount (0 to 65,535); the wallet still stops at its most. A script's own game.economy.add isn't asked.
 */
struct MoneyGain {
    /** The money, more than 0. */
    int amount = 0;
    /** What gives it: Pickup, ShopSale, ShopDeal, TrapCircle or Quest. */
    MoneySource source = MoneySource::Pickup;
};

hooks::Point<MoneyGain> &GainHook();

/**
 * The amount to give after vanilla:economy.gain's handlers: the game's own when none listens, when it's 0 or less (nothing is
 * given, nothing asked), or inside a script's economy call.
 */
int AskGain(int amount, MoneySource source);

/**
 * vanilla:economy.spend: money the game is about to take from the party, worked out and not yet taken: an item bought at the quick
 * prompt, a deal on the shop's board that costs, the escape fee, a thief's hit, the money circle that takes, the half lost when the
 * party is sent back, a quest's spend. Handlers may change the amount, 0 to the money held; it's never cancelled.
 */
struct MoneySpend {
    /** The money, more than 0 and no more than held. */
    int amount = 0;
    /** What takes it: ShopBuy, ShopDeal, EscapeFee, Stolen, TrapCircle, Defeat or Quest. */
    MoneySource source = MoneySource::ShopBuy;
    /** The money the party holds before it's taken. */
    int held = 0;
};

hooks::Point<MoneySpend> &SpendHook();

/**
 * The amount to take after vanilla:economy.spend's handlers, 0 to held: the game's own when none listens, when it's 0 or less, or
 * inside a script's economy call.
 */
int AskSpend(int amount, MoneySource source, int held);

} // namespace dc::economy
