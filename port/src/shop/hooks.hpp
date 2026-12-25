#pragma once

#include <string>
#include <vector>

#include "hooks/hooks.hpp"

/**
 * The shops' hooks (docs/HOOKS.md, "The hooks").
 */
namespace dc::shop {

/**
 * One of a shop's goods as a handler sees it.
 */
struct StockGood {
    int item = 0;   /**< Item number. */
    int price = -1; /**< Buying price in this shop; -1 for the item's own. The first an item is given is every copy's. */
};

/**
 * vanilla:shop.stock: what a shop sells, as its documents and their conditions leave it, each time the shop board reads it (as
 * the shop opens, and after a deal settled on the board; a quick buy or sale doesn't fill it again), before the board is filled. Handlers may change the goods; hook_rule documents can't
 * (a list is neither a number nor an ID: shops.patch documents change lists, docs/SHOPS.md).
 */
struct ShopStock {
    /** The shop's ID (vanilla:... for the game's eighteen, a pack's for its own). */
    std::string shop;
    /** The game's number for it, 0 to 17; -1 for a pack's shop. */
    int shop_no = -1;
    /** Its keeper's ID, or empty. */
    std::string keeper;
    /** What it sells, in order: what handlers change, at most 60, items no pack has left out. */
    std::vector<StockGood> goods;
};

hooks::Point<ShopStock> &ShopStockHook();

/**
 * Runs the handlers on a shop's goods and checks what they leave: only the goods come back, items no pack has dropped, a price
 * below 0 the item's own and above 32,767 that, at most 60.
 */
void RunShopStock(ShopStock &stock);

/**
 * vanilla:shop.price: what an item costs, or fetches, in the shop being visited: the game's price (a stock entry's own for buying,
 * else the item's), before the shop shows or charges it. Worked out the first time a visit asks for each item and side, as the
 * screen asks every frame it draws, and kept for the visit: the visit starts again after a deal settled on the board.
 */
struct ShopPrice {
    /** The shop's ID. */
    std::string shop;
    /** The game's number for it, 0 to 17; -1 for a pack's shop. */
    int shop_no = -1;
    /** Its keeper's ID, or empty. */
    std::string keeper;
    /** The item (a copy with state of its own as its item). */
    int item = -1;
    /** Selling it to the shop; otherwise buying. The declaration's side: buy or sell. */
    bool sell = false;
    /** The price: what handlers change, a whole number from 0 to 32,767. */
    int price = 0;
};

hooks::Point<ShopPrice> &ShopPriceHook();

/**
 * Runs the handlers on a price and checks what they leave: only the price comes back, 0 to 32,767 where a handler changed it.
 */
void RunShopPrice(ShopPrice &price);

} // namespace dc::shop
