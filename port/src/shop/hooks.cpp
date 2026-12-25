#include "shop/hooks.hpp"

#include <algorithm>
#include <string>
#include <vector>

#include "item/framework.hpp"
#include "item/host.hpp"
#include "shop/stock.hpp"

namespace dc::shop {

namespace {

constexpr int kMostPrice = 0x7FFF; // the price tables' s16

hooks::Declaration ShopStockDeclared() {
    return {
        .id = "vanilla:shop.stock",
        .kind = hooks::Kind::Value,
        .input = {{.name = "shop", .type = "shop"}, {.name = "shop_no", .type = "number"}, {.name = "keeper", .type = "keeper"}, {.name = "goods", .type = "goods"}},
        .output = {{.name = "goods", .type = "goods"}},
        .summary = "What a shop sells (items, each with its price in this shop or -1 for its own; an item's first price is every copy's), "
                   "as its documents and their conditions leave it, each time the board is filled (as the shop opens, and after a deal "
                   "settled on the board): at most 60. Takes no hook_rule documents: shops.patch documents change lists.",
    };
}

std::vector<hooks::FieldAccess<ShopStock>> ShopStockFields() {
    hooks::FieldAccess<ShopStock> shop{
        .field = {.name = "shop", .type = "shop"}
    };
    shop.text = [](const ShopStock &stock) { return stock.shop; };
    hooks::FieldAccess<ShopStock> keeper{
        .field = {.name = "keeper", .type = "keeper"}
    };
    keeper.text = [](const ShopStock &stock) { return stock.keeper; };
    hooks::FieldAccess<ShopStock> goods{
        .field = {.name = "goods", .type = "goods"}
    };
    return {std::move(shop), hooks::NumberField("shop_no", &ShopStock::shop_no), std::move(keeper), std::move(goods)};
}

hooks::Point<ShopStock> g_shop_stock(ShopStockDeclared(), ShopStockFields());

} // namespace

hooks::Point<ShopStock> &ShopStockHook() {
    return g_shop_stock;
}

void RunShopStock(ShopStock &stock) {
    ShopStock told = stock;
    g_shop_stock.Run(told);
    // Only the goods come back, as the board can hold them.
    stock.goods.clear();
    for (StockGood good : told.goods) {
        if (stock.goods.size() >= static_cast<std::size_t>(kMostGoods)) {
            break;
        }
        // An item no pack has, or a save's placeholder for one, isn't sold.
        if (item::Find(good.item) == nullptr || item::IsOrphan(good.item)) {
            continue;
        }
        good.price = good.price < 0 ? -1 : std::min(good.price, kMostPrice);
        stock.goods.push_back(good);
    }
}

} // namespace dc::shop
