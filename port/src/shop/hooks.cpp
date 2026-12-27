#include "shop/hooks.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <optional>
#include <string>
#include <vector>

#include "item/framework.hpp"
#include "item/host.hpp"
#include "shop/stock.hpp"
#include "tags/tags.hpp"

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
                   "settled on the board): at most 60. Takes no hook_rule documents (shops.patch documents change lists); a script's "
                   "handler sees the goods as a list of {item, price} and may change it.",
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
    // A script's handler sees the goods as {item, price} rows and may leave others: items loaded, prices whole, -1 for the item's own.
    goods.rows_fields = {
        {.name = "item",  .type = "string"},
        {.name = "price", .type = "number"}
    };
    goods.rows_type = "{{item: string, price: number}}";
    // A handler sees what the board would take (RunShopStock's own checks), so a row it didn't touch can't fail its checks.
    goods.rows = [](const ShopStock &stock) {
        std::vector<std::vector<hooks::ScriptValue>> rows;
        for (const StockGood &good : stock.goods) {
            const item::Def *def = item::Find(good.item);
            if (def == nullptr || item::IsOrphan(good.item) || rows.size() >= static_cast<std::size_t>(kMostGoods)) {
                continue;
            }
            const int price = good.price < 0 ? -1 : std::min(good.price, kMostPrice);
            rows.push_back({
                hooks::ScriptValue{.name = "item", .text = true, .word = def->id},
                hooks::ScriptValue{.name = "price", .number = static_cast<double>(price)}
            });
        }
        return rows;
    };
    goods.wrong_rows = [](const std::vector<std::vector<hooks::ScriptValue>> &rows) -> std::optional<std::string> {
        if (rows.size() > static_cast<std::size_t>(kMostGoods)) {
            return std::format("goods has {} goods, more than a shop's {}", rows.size(), kMostGoods);
        }
        for (std::size_t r = 0; r < rows.size(); r++) {
            // Each row's fields in rows_fields' order (hooks::ScriptValue): item, then price.
            const std::string &id = rows[r][0].word;
            if (item::Find(id) == nullptr || item::IsOrphan(item::Find(id)->number)) {
                return std::format("goods[{}].item: nothing loaded is {}", r + 1, id);
            }
            const double price = rows[r][1].number;
            if (!std::isfinite(price) || std::trunc(price) != price || price < -1.0 || price > kMostPrice) {
                return std::format("goods[{}].price: {} is not a whole number from -1 (the item's own) to {}", r + 1, price, kMostPrice);
            }
        }
        return std::nullopt;
    };
    goods.set_rows = [](ShopStock &stock, const std::vector<std::vector<hooks::ScriptValue>> &rows) {
        stock.goods.clear();
        for (const std::vector<hooks::ScriptValue> &row : rows) {
            stock.goods.push_back({.item = item::Find(row[0].word)->number, .price = static_cast<int>(row[1].number)});
        }
    };
    return {std::move(shop), hooks::NumberField("shop_no", &ShopStock::shop_no), std::move(keeper), std::move(goods)};
}

hooks::Point<ShopStock> g_shop_stock(ShopStockDeclared(), ShopStockFields());

hooks::Declaration ShopPriceDeclared() {
    return {
        .id = "vanilla:shop.price",
        .kind = hooks::Kind::Value,
        .input = {{.name = "shop", .type = "shop"},
                  {.name = "shop_no", .type = "number"},
                  {.name = "keeper", .type = "keeper"},
                  {.name = "item", .type = "item"},
                  {.name = "side", .type = "price_side"},
                  {.name = "price", .type = "number"}},
        .output = {{.name = "price", .type = "number"}},
        .summary = "What an item costs (side buy) or fetches (side sell) in the shop being visited, after the game's price (a stock "
                   "entry's own for buying, else the item's): a whole number from 0 to 32,767. Worked out the first time a visit asks "
                   "for each item and side; the visit starts again after a deal settled on the board.",
    };
}

std::vector<hooks::FieldAccess<ShopPrice>> ShopPriceFields() {
    hooks::FieldAccess<ShopPrice> shop{
        .field = {.name = "shop", .type = "shop"}
    };
    shop.text = [](const ShopPrice &price) { return price.shop; };
    // Another pack's shop may not be loaded: said, and left out of the match.
    shop.fits = [](const std::string &value) {
        if (Find(value) != nullptr) {
            return hooks::Fit::Fits;
        }
        // The game's shops are always there, so a vanilla: one missing is a mistake; another pack's may not be loaded.
        return item::ValidId(value) && !value.starts_with("vanilla:") ? hooks::Fit::Unknown : hooks::Fit::Wrong;
    };
    hooks::FieldAccess<ShopPrice> keeper{
        .field = {.name = "keeper", .type = "keeper"}
    };
    keeper.text = [](const ShopPrice &price) { return price.keeper; };
    keeper.fits = [](const std::string &value) { return IsKeeper(value) ? hooks::Fit::Fits : hooks::Fit::Wrong; };
    hooks::FieldAccess<ShopPrice> item{
        .field = {.name = "item", .type = "item"},
        .tags = tags::Of::Item
    };
    item.text = [](const ShopPrice &price) {
        const item::Def *def = item::Find(price.item);
        return def != nullptr ? def->id : std::string();
    };
    item.fits = [](const std::string &value) {
        if (!item::ValidId(value)) {
            return hooks::Fit::Wrong;
        }
        return item::Find(value) != nullptr ? hooks::Fit::Fits : hooks::Fit::Unknown;
    };
    hooks::FieldAccess<ShopPrice> side{
        .field = {.name = "side", .type = "price_side"}
    };
    side.text = [](const ShopPrice &price) { return std::string(price.sell ? "sell" : "buy"); };
    side.fits = hooks::OneOf({"buy", "sell"});
    hooks::FieldAccess<ShopPrice> amount = hooks::NumberField("price", &ShopPrice::price);
    amount.set = [](ShopPrice &price, double value) { price.price = static_cast<int>(std::lround(std::clamp(value, 0.0, static_cast<double>(kMostPrice)))); };
    return {std::move(shop), hooks::NumberField("shop_no", &ShopPrice::shop_no), std::move(keeper), std::move(item), std::move(side), std::move(amount)};
}

hooks::Point<ShopPrice> g_shop_price(ShopPriceDeclared(), ShopPriceFields());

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

hooks::Point<ShopPrice> &ShopPriceHook() {
    return g_shop_price;
}

void RunShopPrice(ShopPrice &price) {
    ShopPrice told = price;
    g_shop_price.Run(told);
    // Only the price comes back, as the price tables hold it; a price no handler changed stays the game's (a pack's below 0).
    if (told.price != price.price) {
        price.price = std::clamp(told.price, 0, kMostPrice);
    }
}

} // namespace dc::shop
