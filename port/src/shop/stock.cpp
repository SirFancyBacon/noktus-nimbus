// nlohmann/json before the game headers, whose one-letter macros it cannot stand.
#include "shop/stock.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <format>
#include <fstream>
#include <map>
#include <optional>
#include <print>
#include <set>
#include <stdexcept>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include "item/framework.hpp"
#include "item/host.hpp"
#include "itemdata.hpp"
#include "platform/native_config.hpp"
#include "platform/paths.hpp"
#include "quest/documents.hpp"
#include "script/bridges.hpp"
#include "shop.hpp"
#include "shop/hooks.hpp"
#include "tags/tags.hpp"

namespace dc::shop {

using namespace dc::game;
using Json = nlohmann::json;
namespace native_config = platform::native_config;

namespace {

constexpr const char         *kPath = "shops/stock.json";
constexpr const char         *kPatchPath = "shops/shops.patch.json";
constexpr native_config::Kind kKind{.name = "shop_stock"};
constexpr native_config::Kind kPatchKind{.name = "shop_patch"};
constexpr std::string_view    kVanilla = "vanilla:";

// ItemShopList2: what each retail item shop sells, ended by -1 where short.
// clang-format off
constexpr std::array<std::array<s16, kBoardGoods>, kRetailShops> kRetailGoods = {{
    {ITEM_BREAD, ITEM_REGULAR_WATER, ITEM_REPAIR_POWDER, ITEM_AUTO_REPAIR_POWDER, ITEM_ESCAPE_POWDER, ITEM_STAND_IN_POWDER, ITEM_REVIVAL_POWDER, ITEM_ANTIDOTE_DRINK, ITEM_SOAP, ITEM_BOMB, ITEM_DRAN_S_FEATHER, ITEM_ATTACH_ATTACK, ITEM_ATTACH_ENDURANCE, ITEM_ATTACH_FIRE, ITEM_ATTACH_ICE, ITEM_ATTACH_THUNDER, ITEM_ATTACH_WIND, ITEM_ATTACH_HOLY, ITEM_ATTACH_DINOSLAYER, ITEM_GOLD_BULLION},
    {ITEM_BREAD, ITEM_CHEESE, ITEM_TASTY_WATER, ITEM_REVIVAL_POWDER, ITEM_REPAIR_POWDER, ITEM_AUTO_REPAIR_POWDER, ITEM_STAND_IN_POWDER, ITEM_ESCAPE_POWDER, ITEM_ATTACH_PLANT_BUSTER, ITEM_ANTIDOTE_DRINK, ITEM_SOAP, ITEM_DRAN_S_FEATHER, ITEM_GOLD_BULLION, ITEM_WEAPON_WISE_OWL_SWORD, ITEM_MIMI, ITEM_PRICKLY, -1},
    {ITEM_FLAPPING_FISH, ITEM_FLAPPING_FISH, ITEM_FLAPPING_FISH, ITEM_EVY, ITEM_EVY, ITEM_PETITE_FISH, ITEM_PETITE_FISH, ITEM_ICE_BLOCK, ITEM_ICE_BLOCK, ITEM_ICE_BLOCK, ITEM_REGULAR_WATER, ITEM_TASTY_WATER, ITEM_PREMIUM_WATER, ITEM_STAND_IN_POWDER, -1},
    {ITEM_REGULAR_WATER, ITEM_TASTY_WATER, ITEM_PREMIUM_WATER, ITEM_STAMINA_DRINK, ITEM_ANTIDOTE_DRINK, ITEM_HOLY_WATER, -1},
    {ITEM_REGULAR_WATER, ITEM_TASTY_WATER, ITEM_PREMIUM_WATER, ITEM_BREAD, ITEM_STAMINA_DRINK, ITEM_ATTACH_ATTACK, ITEM_ATTACH_ENDURANCE, ITEM_ATTACH_SPEED, ITEM_ATTACH_MAGICAL_POWER, -1},
    {ITEM_REGULAR_WATER, ITEM_TASTY_WATER, ITEM_PREMIUM_WATER, ITEM_STAMINA_DRINK, ITEM_CHEESE, ITEM_ATTACH_FIRE, ITEM_ATTACH_ICE, ITEM_ATTACH_THUNDER, ITEM_ATTACH_WIND, ITEM_ATTACH_HOLY, -1},
    {ITEM_REGULAR_WATER, ITEM_TASTY_WATER, ITEM_PREMIUM_WATER, ITEM_STAMINA_DRINK, ITEM_PREMIUM_CHICKEN, ITEM_BOMB, ITEM_ATTACH_SEA_KILLER, ITEM_ATTACH_MAGE_SLAYER, ITEM_ATTACH_UNDEAD_BUSTER, -1},
    {ITEM_THROBBING_CHERRY, ITEM_GOOEY_PEACH, ITEM_BOMB_NUTS, ITEM_POISONOUS_APPLE, ITEM_MELLOW_BANANA, ITEM_REPAIR_POWDER, ITEM_REVIVAL_POWDER, ITEM_STAND_IN_POWDER, -1},
    {ITEM_WEAPON_KITCHEN_KNIFE, ITEM_WEAPON_GLADIUS, ITEM_WEAPON_BONE_SLINGSHOT, ITEM_WEAPON_BIG_BUCKS_HAMMER, ITEM_WEAPON_PLATINUM_RING, ITEM_REPAIR_POWDER, ITEM_AUTO_REPAIR_POWDER, ITEM_STAND_IN_POWDER, ITEM_REVIVAL_POWDER, ITEM_ESCAPE_POWDER, ITEM_DRAN_S_FEATHER, ITEM_GOLD_BULLION, -1},
    {ITEM_PREMIUM_WATER, ITEM_CHEESE, ITEM_PREMIUM_CHICKEN, ITEM_MIGHTY_HEALING, ITEM_BOMB, ITEM_REPAIR_POWDER, ITEM_AUTO_REPAIR_POWDER, ITEM_STAND_IN_POWDER, ITEM_REVIVAL_POWDER, ITEM_ESCAPE_POWDER, ITEM_ATTACH_WIND, ITEM_ATTACH_STONE_BREAKER, ITEM_ATTACH_SKY_HUNTER, ITEM_DRAN_S_FEATHER, ITEM_GOLD_BULLION, ITEM_POTATO_CAKE, -1},
    {ITEM_REGULAR_WATER, ITEM_TASTY_WATER, ITEM_PREMIUM_WATER, ITEM_PREMIUM_CHICKEN, ITEM_BOMB, ITEM_ATTACH_BEAST_BUSTER, ITEM_STAND_IN_POWDER, ITEM_REVIVAL_POWDER, ITEM_ESCAPE_POWDER, ITEM_REPAIR_POWDER, ITEM_AUTO_REPAIR_POWDER, ITEM_DRAN_S_FEATHER, ITEM_WEAPON_JACKAL, ITEM_WEAPON_SNAIL, ITEM_GOLD_BULLION, -1},
    {ITEM_PREMIUM_WATER, ITEM_PREMIUM_CHICKEN, ITEM_MIGHTY_HEALING, ITEM_STAND_IN_POWDER, ITEM_REVIVAL_POWDER, ITEM_ESCAPE_POWDER, ITEM_REPAIR_POWDER, ITEM_AUTO_REPAIR_POWDER, ITEM_DRAN_S_FEATHER, ITEM_GOLD_BULLION, -1},
    {ITEM_FIRE_GEM, ITEM_ICE_GEM, ITEM_THUNDER_GEM, ITEM_WIND_GEM, ITEM_HOLY_GEM, ITEM_ATTACH_FIRE, ITEM_ATTACH_ICE, ITEM_ATTACH_THUNDER, ITEM_ATTACH_WIND, ITEM_ATTACH_HOLY, ITEM_ATTACH_SEA_KILLER, ITEM_ATTACH_MAGE_SLAYER, ITEM_GOLD_BULLION, -1},
    {ITEM_BREAD, ITEM_REGULAR_WATER, ITEM_REPAIR_POWDER, ITEM_AUTO_REPAIR_POWDER, ITEM_REVIVAL_POWDER, ITEM_STAND_IN_POWDER, ITEM_ESCAPE_POWDER, ITEM_ANTIDOTE_DRINK, ITEM_GOLD_BULLION, -1},
    {ITEM_BREAD, ITEM_CHEESE, ITEM_TASTY_WATER, ITEM_REVIVAL_POWDER, ITEM_REPAIR_POWDER, ITEM_AUTO_REPAIR_POWDER, ITEM_STAND_IN_POWDER, ITEM_ESCAPE_POWDER, ITEM_ATTACH_PLANT_BUSTER, ITEM_ANTIDOTE_DRINK, ITEM_SOAP, ITEM_DRAN_S_FEATHER, ITEM_GOLD_BULLION, -1},
    {ITEM_PREMIUM_WATER, ITEM_CHEESE, ITEM_HOLY_WATER, ITEM_SOAP, ITEM_MIGHTY_HEALING, ITEM_BOMB, ITEM_STAND_IN_POWDER, ITEM_REVIVAL_POWDER, ITEM_ESCAPE_POWDER, ITEM_REPAIR_POWDER, ITEM_AUTO_REPAIR_POWDER, ITEM_DRAN_S_FEATHER, ITEM_GOLD_BULLION, -1},
    {ITEM_ATTACH_GARNET, ITEM_ATTACH_AMETHYST, ITEM_ATTACH_AQUAMARINE, ITEM_ATTACH_DIAMOND, ITEM_ATTACH_EMERALD, ITEM_ATTACH_PEARL, ITEM_ATTACH_RUBY, ITEM_ATTACH_PERIDOT, ITEM_ATTACH_SAPPHIRE, ITEM_ATTACH_OPAL, ITEM_ATTACH_TOPAZ, ITEM_ATTACH_TURQUOISE, -1},
    {ITEM_ATTACH_ATTACK, ITEM_ATTACH_ENDURANCE, ITEM_ATTACH_SPEED, ITEM_ATTACH_MAGICAL_POWER, ITEM_ATTACH_DINOSLAYER, ITEM_ATTACH_UNDEAD_BUSTER, ITEM_ATTACH_SEA_KILLER, ITEM_ATTACH_STONE_BREAKER, ITEM_ATTACH_PLANT_BUSTER, ITEM_ATTACH_BEAST_BUSTER, ITEM_ATTACH_SKY_HUNTER, ITEM_ATTACH_MAGE_SLAYER, -1},
}};
// clang-format on

// Each list's ID and its keeper's (docs/SHOPS.md, "The game's shops"), by the scripts' numbers.
constexpr std::array<std::string_view, kRetailShops> kRetailIds = {
    "vanilla:gaffer",
    "vanilla:mustache",
    "vanilla:ruty",
    "vanilla:suzy_1",
    "vanilla:suzy_2",
    "vanilla:suzy_3",
    "vanilla:suzy_4",
    "vanilla:lana",
    "vanilla:jack",
    "vanilla:brooke",
    "vanilla:ledan",
    "vanilla:fairy_king",
    "vanilla:joker",
    "vanilla:gaffer_early",
    "vanilla:mustache_early",
    "vanilla:queens_harbour",
    "vanilla:fairy_king_gems",
    "vanilla:fairy_king_attachments",
};
constexpr std::array<std::string_view, kRetailShops> kRetailKeepers = {
    "vanilla:keeper/gaffer",
    "vanilla:keeper/mustache",
    "vanilla:keeper/ruty",
    "vanilla:keeper/suzy",
    "vanilla:keeper/suzy",
    "vanilla:keeper/suzy",
    "vanilla:keeper/suzy",
    "vanilla:keeper/lana",
    "vanilla:keeper/jack",
    "vanilla:keeper/brooke",
    "vanilla:keeper/ledan",
    "vanilla:keeper/fairy_king",
    "vanilla:keeper/joker",
    "vanilla:keeper/gaffer",
    "vanilla:keeper/mustache",
    "vanilla:keeper/queens_harbour",
    "vanilla:keeper/fairy_king",
    "vanilla:keeper/fairy_king",
};

std::vector<Stock> g_stock; // The game's eighteen by number, then the packs' own.

struct Visit {
    std::array<s16, kMostGoods + 1> list{};
    std::map<int, int>              prices; // By item: the first entry giving a price sets it for every cell of that item.
    std::string                     shop;   // The shop's ID, number and keeper, for vanilla:shop.price.
    int                             shop_no = -1;
    std::string                     keeper;
    // vanilla:shop.price's answers, by item and side (sell): the game's price they were worked out from, and the answer.
    std::map<std::pair<int, bool>, std::pair<int, int>> hooked;
};

std::optional<Visit> g_visit;

std::vector<Stock> Compiled() {
    std::vector<Stock> stock(kRetailShops);
    for (int shop = 0; shop < kRetailShops; shop++) {
        Stock &out = stock[static_cast<std::size_t>(shop)];
        out.id = kRetailIds[static_cast<std::size_t>(shop)];
        out.keeper = kRetailKeepers[static_cast<std::size_t>(shop)];
        out.shop_no = shop;
        for (const s16 item : kRetailGoods[static_cast<std::size_t>(shop)]) {
            if (item < 0) {
                break;
            }
            out.goods.push_back({.item = item});
        }
    }
    return stock;
}

std::string ItemId(int item) {
    const item::Def *def = item::Find(item);
    return def != nullptr ? def->id : item::VanillaItemId(item);
}

Json Document(const std::vector<Stock> &stock) {
    Json shops = Json::array();
    for (const Stock &one : stock) {
        Json items = Json::array();
        for (const Good &good : one.goods) {
            items.push_back(ItemId(good.item));
        }
        shops.push_back({
            {"shop",    one.id          },
            {"shop_no", one.shop_no     },
            {"keeper",  one.keeper      },
            {"items",   std::move(items)}
        });
    }
    return {
        {"schema_version", kKind.version   },
        {"kind",           kKind.name      },
        {"shops",          std::move(shops)}
    };
}

bool Vanilla(std::string_view id) {
    return id.starts_with(kVanilla);
}

// Reads documents' entries, noting the item IDs no loaded item has; those are left out.
struct Reader {
    std::set<std::string>   missing;
    native_config::Changes *changes = nullptr;

    std::optional<int> Item(const Json &id, std::string_view where) {
        if (!id.is_string() || !item::ValidId(id.get_ref<const std::string &>())) {
            throw std::runtime_error(std::format("{}: {} is not an item ID", where, id.dump()));
        }
        const item::Def *def = item::Find(id.get_ref<const std::string &>());
        if (def == nullptr) {
            missing.insert(id.get<std::string>());
            return std::nullopt;
        }
        return def->number;
    }

    // An entry's goods: an item, or a tag's items in its order, each with the entry's price and conditions.
    std::vector<Good> Entry(const Json &entry, const std::string &where) {
        Json                  named = entry;
        int                   price = -1;
        std::function<bool()> when;
        bool                  once = false;
        if (entry.is_object()) {
            native_config::NoteUnknown(entry, {"item", "when", "price", "once"}, "items.");
            named = native_config::At(entry, "item");
            if (const auto found = entry.find("price"); found != entry.end()) {
                if (!found->is_number_integer() || found->get<int>() < 0 || found->get<int>() > 0x7FFF) {
                    throw std::runtime_error(std::format("{} price must be from 0 to 32767", where));
                }
                price = found->get<int>();
            }
            if (const auto found = entry.find("when"); found != entry.end()) {
                when = quest::ParseWorldCondition(*found, where + ".when");
            }
            if (const auto found = entry.find("once"); found != entry.end()) {
                if (!found->is_boolean()) {
                    throw std::runtime_error(std::format("{} once must be true or false", where));
                }
                once = found->get<bool>();
            }
        }
        std::vector<Good> goods;
        for (const Json &id : tags::Expand(Json::array({named}), tags::Of::Item, where)) {
            const std::optional<int> item = Item(id, where);
            if (!item) {
                continue;
            }
            Good good{.item = *item, .price = price, .when = when};
            if (once) {
                // Sold while the party doesn't carry it, as a quest's has_item counts it.
                const std::function<bool()> owned = quest::ParseWorldCondition(Json{
                                                                                   {"has_item", id}
                },
                                                                               where + ".once");
                good.when = [when, owned] { return (!when || when()) && !owned(); };
            }
            goods.push_back(std::move(good));
        }
        return goods;
    }

    std::vector<Good> Entries(const Json &list, const std::string &where) {
        if (!list.is_array()) {
            throw std::runtime_error(std::format("{} must be a list of items", where));
        }
        std::vector<Good> goods;
        for (std::size_t index = 0; index < list.size(); index++) {
            std::vector<Good> more = Entry(list[index], std::format("{}[{}]", where, index));
            goods.insert(goods.end(), std::make_move_iterator(more.begin()), std::make_move_iterator(more.end()));
        }
        return goods;
    }

    // The items a remove names (tags as their items); an entry with conditions is refused there.
    std::set<int> Removed(const Json &list, const std::string &where) {
        if (!list.is_array()) {
            throw std::runtime_error(std::format("{} remove must be a list of items", where));
        }
        if (std::ranges::any_of(list, [](const Json &id) { return id.is_object(); })) {
            throw std::runtime_error(std::format("{}: remove names items, not entries", where));
        }
        std::set<int> items;
        for (const Json &id : tags::Expand(list, tags::Of::Item, where + ".remove")) {
            if (const std::optional<int> item = Item(id, where + ".remove")) {
                items.insert(*item);
            }
        }
        return items;
    }

    static void CheckSize(const Stock &stock, std::string_view where) {
        if (stock.goods.size() + stock.added.size() > kMostGoods) {
            throw std::runtime_error(std::format("{} holds more than {} goods", where, kMostGoods));
        }
    }

    // A patch's change to one shop: a list replaces its goods, keeping the packs' additions; add and remove edit them.
    void Patch(Stock &stock, const Json &items) {
        const std::string where = std::format("{} items", stock.id);
        if (items.is_array()) {
            stock.goods = Entries(items, where);
            changes->Set(where, items);
        } else if (items.is_object()) {
            native_config::NoteUnknown(items, {"add", "remove"}, "items.");
            if (const auto found = items.find("remove"); found != items.end()) {
                const std::set<int> removed = Removed(*found, where);
                const auto          named = [&removed](const Good &good) { return removed.contains(good.item); };
                std::erase_if(stock.goods, named);
                std::erase_if(stock.added, named);
            }
            if (const auto found = items.find("remove"); found != items.end()) {
                changes->Edit(where);
            }
            // Additions are their own part: a later pack replacing the goods keeps them, so that's no conflict.
            if (const auto found = items.find("add"); found != items.end()) {
                std::vector<Good> added = Entries(*found, where + " add");
                stock.added.insert(stock.added.end(), std::make_move_iterator(added.begin()), std::make_move_iterator(added.end()));
                changes->Edit(std::format("{} additions", stock.id));
            }
        } else {
            throw std::runtime_error(std::format("{} must be a list, or an object with add and remove", where));
        }
        CheckSize(stock, where);
    }

    // The shops a patch row names: one by ID or number, or every list of a keeper. A pack's own ID no shop has makes one,
    // given its items as a list.
    static std::vector<Stock *> Named(const Json &row, std::vector<Stock> &stock) {
        const auto shop = row.find("shop");
        const auto keeper = row.find("keeper");
        if ((shop == row.end()) == (keeper == row.end())) {
            throw std::runtime_error("a row names a shop or a keeper, one of them");
        }
        std::vector<Stock *> named;
        if (keeper != row.end()) {
            if (!keeper->is_string()) {
                throw std::runtime_error(std::format("keeper {} is not a keeper's ID", keeper->dump()));
            }
            for (Stock &one : stock) {
                if (one.keeper == keeper->get_ref<const std::string &>()) {
                    named.push_back(&one);
                }
            }
            if (named.empty()) {
                throw std::runtime_error(std::format("no shop's keeper is {}", keeper->dump()));
            }
            return named;
        }
        if (shop->is_number_integer()) {
            const int number = shop->get<int>();
            if (number < 0 || number >= kRetailShops) {
                throw std::runtime_error(std::format("shop {} is not from 0 to {}", number, kRetailShops - 1));
            }
            return {&stock[static_cast<std::size_t>(number)]};
        }
        if (!shop->is_string() || !item::ValidId(shop->get_ref<const std::string &>())) {
            throw std::runtime_error(std::format("shop {} is not a shop's ID or number", shop->dump()));
        }
        const std::string &id = shop->get_ref<const std::string &>();
        const auto         found = std::ranges::find(stock, id, &Stock::id);
        if (found != stock.end()) {
            return {&*found};
        }
        if (Vanilla(id)) {
            throw std::runtime_error(std::format("no shop is {}", id));
        }
        const auto items = row.find("items");
        if (items == row.end() || !items->is_array()) {
            throw std::runtime_error(std::format("{} is a new shop: its items must be a list", id));
        }
        stock.push_back({.id = id});
        return {&stock.back()};
    }

    void Row(const Json &row, std::vector<Stock> &stock) {
        native_config::NoteUnknown(row, {"shop", "keeper", "items"});
        const Json &items = native_config::At(row, "items");
        for (Stock *one : Named(row, stock)) {
            Patch(*one, items);
        }
    }

    // A full document's shop: each of the game's, by its number.
    void Full(const Json &row, Stock &out) {
        native_config::NoteUnknown(row, {"shop", "shop_no", "keeper", "items"});
        if (const auto shop = row.find("shop"); shop != row.end() && *shop != out.id) {
            throw std::runtime_error(std::format("shop {} is {}", out.shop_no, out.id));
        }
        if (const auto keeper = row.find("keeper"); keeper != row.end() && *keeper != out.keeper) {
            throw std::runtime_error(std::format("shop {}'s keeper is {}", out.shop_no, out.keeper));
        }
        out.goods = Entries(native_config::At(row, "items"), std::format("{} items", out.id));
        CheckSize(out, out.id);
    }
};

void Report(const Reader &reader) {
    for (const std::string &id : reader.missing) {
        native_config::Report(native_config::Current(), std::format("no loaded item is {}; left out", id));
    }
}

} // namespace

void LoadStock() {
    EndVisit();
    std::optional<std::vector<Stock>> full;
    native_config::Read(kPath, kKind, [&](const Json &document) {
        Reader             attempt;
        std::vector<Stock> parsed = Compiled();
        std::set<int>      seen;
        for (const Json &row : native_config::Array(document, "shops")) {
            const int number = native_config::Int(row, "shop_no");
            if (number < 0 || number >= kRetailShops) {
                throw std::runtime_error(std::format("shop_no {} is not from 0 to {}", number, kRetailShops - 1));
            }
            if (!seen.insert(number).second) {
                throw std::runtime_error(std::format("shop {} is listed twice", number));
            }
            attempt.Full(row, parsed[static_cast<std::size_t>(number)]);
        }
        if (seen.size() != kRetailShops) {
            throw std::runtime_error(std::format("every shop from 0 to {} must be listed", kRetailShops - 1));
        }
        full = std::move(parsed);
        Report(attempt);
    });
    g_stock = full ? std::move(*full) : Compiled();

    // Every pack's patch over that, the lowest priority's first; one is applied whole or not at all.
    native_config::Changes changes;
    native_config::ReadEach(kPatchPath, kPatchKind, [&](const Json &document) {
        Reader attempt{.changes = &changes};
        auto   patched = g_stock;
        for (const Json &row : native_config::Array(document, "shops")) {
            attempt.Row(row, patched);
        }
        g_stock = std::move(patched);
        Report(attempt);
        changes.Commit();
    });
}

const Stock *Find(int shop_no) {
    return shop_no >= 0 && shop_no < kRetailShops && static_cast<std::size_t>(shop_no) < g_stock.size()
               ? &g_stock[static_cast<std::size_t>(shop_no)]
               : nullptr;
}

const Stock *Find(std::string_view id) {
    const auto found = std::ranges::find(g_stock, id, &Stock::id);
    return found != g_stock.end() ? &*found : nullptr;
}

std::vector<Good> OnSale(const Stock &stock) {
    std::vector<Good> goods;
    for (const std::vector<Good> *list : {&stock.goods, &stock.added}) {
        for (const Good &good : *list) {
            if (goods.size() < kMostGoods && (!good.when || good.when())) {
                goods.push_back(good);
            }
        }
    }
    return goods;
}

s16 *BeginVisit(int shop_no) {
    if (g_stock.empty()) {
        g_stock = Compiled();
    }
    // ShopNoInput lets numbers up to 20 through; retail read past its eighteen lists for them. Shop 0 stands in.
    const Stock *stock = Find(shop_no);
    return BeginVisit(stock != nullptr ? *stock : g_stock.front());
}

s16 *BeginVisit(const Stock &stock) {
    std::vector<StockGood> goods;
    for (const Good &good : OnSale(stock)) {
        goods.push_back({.item = good.item, .price = good.price});
    }
    // vanilla:shop.stock: the handlers' goods, in place of what the documents left; before the visit starts, so a handler ending
    // one ends the last.
    if (ShopStockHook().Active()) {
        ShopStock told{.shop = stock.id, .shop_no = stock.shop_no, .keeper = stock.keeper, .goods = std::move(goods)};
        RunShopStock(told);
        goods = std::move(told.goods);
    }
    Visit &visit = g_visit.emplace();
    visit.shop = stock.id;
    visit.shop_no = stock.shop_no;
    visit.keeper = stock.keeper;
    visit.list.fill(-1);
    std::size_t count = 0;
    for (const StockGood &good : goods) {
        visit.list[count++] = static_cast<s16>(good.item);
        if (good.price >= 0) {
            visit.prices.emplace(good.item, good.price);
        }
    }
    return visit.list.data();
}

std::optional<int> VisitPrice(int item) {
    if (!g_visit) {
        return std::nullopt;
    }
    const auto found = g_visit->prices.find(item);
    return found != g_visit->prices.end() ? std::optional<int>(found->second) : std::nullopt;
}

bool IsKeeper(std::string_view keeper) {
    return std::ranges::contains(kRetailKeepers, keeper);
}

int VisitItemPrice(int item, bool sell, int game_price) {
    if (!g_visit || !ShopPriceHook().Active()) {
        return game_price;
    }
    const std::pair<int, bool> key{item, sell};
    if (const auto found = g_visit->hooked.find(key); found != g_visit->hooked.end() && found->second.first == game_price) {
        return found->second.second;
    }
    // A copy with state of its own (a caught fish's size) is priced as its item, and handlers see the item.
    ShopPrice told{.shop = g_visit->shop, .shop_no = g_visit->shop_no, .keeper = g_visit->keeper, .item = item::Definition(item), .sell = sell, .price = game_price};
    RunShopPrice(told);
    g_visit->hooked.insert_or_assign(key, std::pair{game_price, told.price});
    return told.price;
}

void EndVisit() {
    g_visit.reset();
}

void CloseVisit() {
    // Scripts hear the player leave (game.shop.closed); a visit begun again after a deal isn't a close.
    if (g_visit && script::Listens(script::Event::ShopClosed)) {
        script::PostShopClosed(g_visit->shop, g_visit->keeper);
    }
    EndVisit();
}

void Sold(int item, int price, bool deal) {
    if (g_visit && script::Listens(script::Event::ShopSold)) {
        script::PostShopSold(g_visit->shop, g_visit->keeper, item, price, deal);
    }
    // And the item leaving the player's hands (game.item_removed, source "sold").
    if (script::Listens(script::Event::ItemRemoved)) {
        script::PostItemRemoved(item, 1, "sold");
    }
}

void Bought(int item, int price, bool deal) {
    if (g_visit && script::Listens(script::Event::ShopPurchased)) {
        script::PostShopPurchased(g_visit->shop, g_visit->keeper, item, price, deal);
    }
}

bool ExportStock(const std::filesystem::path &directory) {
    const std::filesystem::path file = directory / "gameplay" / kPath;
    std::error_code             error;
    std::filesystem::create_directories(file.parent_path(), error);
    std::ofstream stream(file, std::ios::binary | std::ios::trunc);
    stream << Document(Compiled()).dump(2) << '\n';
    if (error || !stream) {
        std::println(stderr, "cannot write {}", PathsDisplay(file));
        return false;
    }
    return true;
}

std::optional<Prices> ItemPrices(int item) {
    const game::ITEM_MONEY_ENTRY *price = nullptr;
    if (item >= item::kCustomFirst) {
        price = item::CustomPrice(item);
    } else if (item >= game::ITEM_ATTACH_START && item - game::ITEM_ATTACH_START < static_cast<int>(std::size(game::PriceList))) {
        price = &game::PriceList[item - game::ITEM_ATTACH_START];
    }
    if (price == nullptr) {
        return std::nullopt;
    }
    return Prices{.buy = price->buy_price, .sell = price->sell_price};
}

} // namespace dc::shop
