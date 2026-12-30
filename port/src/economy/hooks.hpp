#pragma once

/**
 * The wallet's hooks (docs/HOOKS.md): vanilla:economy.gain, money the game is about to give the party.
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

} // namespace dc::economy
