#pragma once

/**
 * The party's wallet, written through one place: every change to the money the game makes (shops, pick-ups, a thief's hit, the
 * dungeon circles, the escape fee, quests) stores it here, as the game worked it out, and scripts hear it (game.money.changed).
 */

#include <string_view>

#include "userstatus.hpp"

namespace dc::economy {

/** What changed the money: the word scripts see as game.money.changed's source. */
enum class MoneySource {
    ShopSale,   /**< an item sold from the bag ("shop_sale") */
    ShopBuy,    /**< an item bought at the quick prompt ("shop_buy") */
    ShopDeal,   /**< a deal struck on the shop's board, what it sells less what it buys ("shop_deal") */
    Pickup,     /**< money picked up in a dungeon ("pickup") */
    Stolen,     /**< a monster's hit that takes money ("stolen") */
    TrapCircle, /**< a dungeon circle that adds or takes money ("trap_circle") */
    EscapeFee,  /**< half the money paid to leave a dungeon without Escape Powder ("escape_fee") */
    Quest,      /**< a quest's spend or reward ("quest") */
    Debug,      /**< the developer keys ("debug") */
    Defeat,     /**< half the money lost as the party is sent back from a dungeon ("defeat") */
    Script,     /**< a script's game.economy.add or spend ("script") */
};

/** The word for a source. */
std::string_view MoneySourceWord(MoneySource source);

/**
 * Stores the party's money as the game worked it out (the game's own int result, stored in its 16 bits as the game stores it, wrapping where the game's does), and tells
 * scripts when it changed (game.money.changed). The game's own arithmetic stays at each caller.
 */
void SetMoney(game::CUserStatus *status, int money, MoneySource source);

/** Whether a script's economy call is running (a ScriptCallScope lives). */
bool InScriptCall();

/** While one lives, a script's economy call is running: the quest host's spend and earn it calls are told as source script. */
class ScriptCallScope {
public:
    ScriptCallScope();
    ~ScriptCallScope();
    ScriptCallScope(const ScriptCallScope &) = delete;
    ScriptCallScope &operator=(const ScriptCallScope &) = delete;
};

} // namespace dc::economy
