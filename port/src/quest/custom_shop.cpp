#include "quest/custom_shop.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <format>
#include <optional>
#include <print>
#include <ranges>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "clsmes.hpp"
#include "data/data_read.hpp"
#include "itemdata.hpp"
#include "menuetc.hpp"
#include "shop.hpp"
#include "shop/stock.hpp"
#include "text/gametext.hpp"

namespace dc::quest {

using namespace dc::game;
using namespace dc::data;
using namespace dc::text;

namespace {

constexpr int kRetailShops = 18;
constexpr int kShopGoods = 20;
constexpr int kPricedItems = 296;

// The screen reads its shopkeeper into its half of the menu buffer (EdMenuBuffer, halved: 1.8 MB)
// after itemshop.pak (646 KB). Retail's largest town model is 641 KB, its largest shopkeeper 453 KB.
constexpr std::uintmax_t kLargestKeeper = std::uintmax_t{1024} * 1024;
// Sizes of the buffers ShopPersonReadStart and ShopPersonBuild pass to ItemShopGetPacFileName and
// ItemShopGetImgFileName.
constexpr std::size_t kPacNameSize = 76;
constexpr std::size_t kImageNameSize = 64;

// GetNowMasterMsgNo2's item shop lines: 4000 + shop * 100, plus an offset for the moment.
constexpr int kLinesBase = 4000;

// clang-format off
// ItemShopGetPacFileName's and ItemShopGetImgFileName's shopkeepers, by shop kind and number.
constexpr std::array<std::array<const char *, kRetailShops>, 2> kRetailKeeperPacs = {{
    {"p13", "p31", "p39", "p54", "p74", "c03", nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr},
    {"p02", "p32", "p35", "p36", "p36", "p36", "p36", "p37", "p49", "p55", "p75", "c03", "p41", "p02", "p32", "p38", "c03", "c03"},
}};

constexpr std::array<std::array<const char *, kRetailShops>, 2> kRetailKeeperImages = {{
    {"p13a", "p31a", "p39a", "p54a", "p74a", "c03c", "", nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr},
    {"p02a", "p32a", "p35a", "p36a", "p36a", "p36a", "p36a", "p37a", "p49a", "p55a", "p75a", "c03c", "p41a", "p02a", "p32a", "p38a", "c03c", "c03c"},
}};
// clang-format on

struct Open {
    CustomShop                       shop;
    std::array<s16, dc::shop::kMostGoods + 1> goods{}; // A stock's, up to its most; goods of its own, kShopGoods - 1.
    std::vector<std::pair<int, s16>> prices; // Retail's buying prices laid over, to put back.
    std::string                      keeper_image;
    GameTextFile                     lines;
};

std::optional<Open> g_open;

std::vector<int> LineNumbers(CustomShopLine line, int look) {
    const int base = kLinesBase + look * 100;
    switch (line) {
        case CustomShopLine::Greeting:
            return {base};
        case CustomShopLine::Browsing:
            return {base + 0x14};
        case CustomShopLine::Selling:
            return {base + 0x1E};
        case CustomShopLine::NotEnoughMoney:
            return {base + 0x34};
        case CustomShopLine::NoRoom:
            return {base + 0x37};
        case CustomShopLine::Confirm:
            return {base + 70, base + 71, base + 72};
        case CustomShopLine::Thanks:
            return {base + 0x4B};
        case CustomShopLine::Goodbye:
            return {base + 0x5B};
    }
    return {};
}

// "gedit/e01/chara/p13a.chr" draws with "p13a01.img", as every retail town model and shopkeeper does.
std::string KeeperImage(std::string_view path) {
    const std::size_t slash = path.find_last_of('/');
    const std::size_t start = slash == std::string_view::npos ? 0 : slash + 1;
    const std::size_t dot = path.find_last_of('.');
    const std::size_t end = dot == std::string_view::npos || dot < start ? path.size() : dot;
    return std::format("{}01.img", path.substr(start, end - start));
}

// Writes name and its terminator into a game buffer the caller has sized for it.
void CopyName(std::string_view name, char *buffer) {
    *std::ranges::copy(name, buffer).out = '\0';
}

int RetailKind(int shop_kind) {
    return shop_kind >= 0 && shop_kind < 2 ? shop_kind : 0;
}

int RetailShop(int shop_no) {
    return shop_no >= 0 && shop_no < kRetailShops ? shop_no : 0;
}

} // namespace

int CustomShopBegin(CustomShop shop) {
    CustomShopEnd();
    dc::shop::EndVisit();
    if (shop.look < 0 || shop.look >= kRetailShops) {
        shop.look = 0;
    }
    Open &open = g_open.emplace();

    // The goods take the list's first places; the rest end it.
    open.goods.fill(-1);
    int count = 0;
    // A shop's stock sells as a game's shop does, its entries' prices for the visit and the items' own otherwise, custom
    // items among them; CommonShopLoop ends the visit.
    if (!shop.stock.empty()) {
        if (const dc::shop::Stock *stock = dc::shop::Find(shop.stock)) {
            const s16 *list = dc::shop::BeginVisit(*stock);
            std::copy_n(list, open.goods.size(), open.goods.begin());
        } else {
            std::println(stderr, "custom shop: no shop is {}; it sells nothing", shop.stock);
        }
    }
    for (const auto &[item, price] : shop.goods) {
        const int index = item - ITEM_ATTACH_START;
        if (count >= kShopGoods - 1 || index < 0 || index >= kPricedItems) {
            continue;
        }
        open.prices.emplace_back(item, PriceList[index].buy_price);
        PriceList[index].buy_price = static_cast<s16>(std::clamp(price, 0, 0x7FFF));
        open.goods[count++] = static_cast<s16>(item);
    }

    if (!shop.keeper.empty()) {
        const std::uintmax_t size = DataFileSize(shop.keeper);
        std::string          image = KeeperImage(shop.keeper);
        if (size == 0 || size > kLargestKeeper || shop.keeper.size() >= kPacNameSize || image.size() >= kImageNameSize) {
            std::println(stderr, "custom shop: cannot show {}; shop {}'s shopkeeper stands in", shop.keeper, shop.look);
            shop.keeper.clear();
        } else {
            open.keeper_image = std::move(image);
        }
    }

    bool any_line_set = false;
    for (const auto &[line, text] : shop.lines) {
        for (const int number : LineNumbers(line, shop.look)) {
            any_line_set = open.lines.Set(number, text) >= 0 || any_line_set;
        }
    }
    if (any_line_set) {
        ClsMesSetMessageOverlay(&CommonMenuMes3, open.lines.Data());
    }

    open.shop = std::move(shop);
    return open.shop.look;
}

void CustomShopEnd() {
    if (!g_open) {
        return;
    }
    // Backwards, so an item listed twice ends with the price it had first.
    for (const auto &[item, price] : g_open->prices | std::views::reverse) {
        PriceList[item - ITEM_ATTACH_START].buy_price = price;
    }
    ClsMesSetMessageOverlay(nullptr, nullptr);
    g_open.reset();
}

bool CustomShopActive() {
    return g_open.has_value();
}

s16 *PortGetItemShopList(int shop_no) {
    if (g_open) {
        // A shop's stock is read again each time the screen asks (after every deal), as a game's shop is.
        if (!g_open->shop.stock.empty()) {
            if (const dc::shop::Stock *stock = dc::shop::Find(g_open->shop.stock)) {
                std::copy_n(dc::shop::BeginVisit(*stock), g_open->goods.size(), g_open->goods.begin());
            }
        }
        return g_open->goods.data();
    }
    return dc::shop::BeginVisit(shop_no);
}

void PortItemShopGetPacFileName(int shop_kind, int shop_no, char *file_name) {
    if (shop_kind == SHOP_KIND_ITEM && g_open && !g_open->shop.keeper.empty()) {
        CopyName(g_open->shop.keeper, file_name);
        return;
    }
    const char *keeper = kRetailKeeperPacs[RetailKind(shop_kind)][RetailShop(shop_no)];
    CopyName(std::format("commenu/shopchara/{}a.pac", keeper), file_name);
}

void PortItemShopGetImgFileName(int shop_kind, int shop_no, char *file_name) {
    if (shop_kind == SHOP_KIND_ITEM && g_open && !g_open->shop.keeper.empty()) {
        CopyName(g_open->keeper_image, file_name);
        return;
    }
    const char *keeper = kRetailKeeperImages[RetailKind(shop_kind)][RetailShop(shop_no)];
    CopyName(std::format("{}01.img", keeper), file_name);
}

} // namespace dc::quest
