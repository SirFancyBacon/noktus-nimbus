#pragma once

#include "common.h"

#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

/**
 * What the item shops sell (docs/SHOPS.md): the game's eighteen lists, each with an ID and its keeper, read from
 * gameplay/shops/stock.json as the item documents are, patched by each pack's shops.patch.json, or as compiled. The town
 * scripts still choose a list by its number, as retail does; the list holds what is sold.
 */
namespace dc::shop {

/**
 * The game's own lists, numbered as the scripts and ShopNoInput number them.
 */
inline constexpr int kRetailShops = 18;

/**
 * The goods retail's shop board holds; its other ten cells hold what the player sells there. A shop of more has a longer
 * board (game/shop.cpp, ShopBoardCells).
 */
inline constexpr int kBoardGoods = 20;

/**
 * The most goods a shop may have.
 */
inline constexpr int kMostGoods = 60;

/**
 * One entry of a shop's list.
 */
struct Good {
    int                   item = 0;   /**< Item number. */
    int                   price = -1; /**< Buying price in this shop; -1 for the item's own. */
    std::function<bool()> when;       /**< Sold only while this holds; empty for always (a `once` is folded in). */
};

/**
 * A shop: the game's (shop_no 0 to 17) or a pack's (shop_no -1, opened by a quest's open_shop).
 */
struct Stock {
    std::string       id;
    int               shop_no = -1;
    std::string       keeper; /**< Its keeper's ID (vanilla:keeper/...), or empty. */
    std::vector<Good> goods;  /**< Its list, as the data and the packs' replacements and removals leave it. */
    std::vector<Good> added;  /**< The packs' additions, after the goods whoever replaced them. */
};

/**
 * An item's own prices, before a shop's entry or vanilla:shop.price changes them: the price table's, or a pack's item's document's.
 */
struct Prices {
    int buy = 0;  /**< What a shop charges for it. */
    int sell = 0; /**< What a shop pays for it. */
};

/**
 * An item's own prices (as the shop board reads them, GetItemMoney); none for a number the price table doesn't hold.
 */
std::optional<Prices> ItemPrices(int item);

/**
 * Reads the stock: the highest-priority usable document, then the data's own, or as compiled; then every pack's patch.
 * After the items and the tags, which name what is sold.
 */
void LoadStock();

/**
 * A shop by its number (0 to 17), or nothing.
 */
const Stock *Find(int shop_no);

/**
 * A shop by its ID, or nothing.
 */
const Stock *Find(std::string_view id);

/**
 * What a shop sells now, in order: its goods, then the additions, each whose condition holds; at most kMostGoods.
 */
std::vector<Good> OnSale(const Stock &stock);

/**
 * Starts a visit to the game's shop shop_no: what it sells now, as the shop board reads it (item numbers ended by -1),
 * with the buying prices its entries give laid over the items' own until EndVisit.
 */
s16 *BeginVisit(int shop_no);

/**
 * Starts a visit to any shop, a pack's own among them (a quest's open_shop), as BeginVisit(int) does.
 */
s16 *BeginVisit(const Stock &stock);

/**
 * The buying price the shop being visited gives an item, or nothing for the item's own.
 */
std::optional<int> VisitPrice(int item);

/**
 * What an item costs (or fetches, sell) in the shop being visited, from the game's price: vanilla:shop.price's handlers' answer,
 * worked out once a visit for each item and side; the game's price when no visit is begun or no handler runs.
 */
int VisitItemPrice(int item, bool sell, int game_price);

/**
 * Whether a keeper's ID is one of the game's shops' (vanilla:keeper/...).
 */
bool IsKeeper(std::string_view keeper);

/**
 * Ends a visit; nothing when none was begun.
 */
void EndVisit();

/**
 * The player leaving the shop: tells scripts (game.shop.closed) and ends the visit.
 */
void CloseVisit();

/**
 * The player selling an item to the visit's shop for a price: tells scripts (game.shop.sold); nothing outside a visit.
 */
void Sold(int item, int price, bool deal);

/**
 * The player buying an item from the visit's shop at the game's price: tells scripts (game.shop.purchased); nothing outside a visit.
 */
void Bought(int item, int price, bool deal);

/**
 * Writes gameplay/shops/stock.json as compiled under directory. False when it cannot be written.
 */
bool ExportStock(const std::filesystem::path &directory);

} // namespace dc::shop
