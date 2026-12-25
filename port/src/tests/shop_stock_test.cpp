// nlohmann/json before the game headers, whose one-letter macros it cannot stand.
#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <filesystem>
#include <format>
#include <fstream>
#include <map>
#include <string>
#include <vector>

#include "hooks/hooks.hpp"
#include "item/framework.hpp"
#include "item/host.hpp"
#include "itemdata.hpp"
#include "platform/datapacks.hpp"
#include "platform/mod_report.hpp"
#include "platform/native_config.hpp"
#include "quest/custom_shop.hpp"
#include "quest/documents.hpp"
#include "quest/framework.hpp"
#include "shop.hpp"
#include "shop/hooks.hpp"
#include "shop/stock.hpp"
#include "shop_menu.hpp"
#include "tags/tags.hpp"
#include "tests/platform_fixture.hpp"
#include "tests/stub_game.hpp"

namespace dc::test {

using namespace dc::game;
using namespace dc::platform;

namespace {

namespace fs = std::filesystem;

// Retail's ItemShopList2, as quest/custom_shop.cpp held it before the stock documents.
// clang-format off
const std::array<std::array<s16, 20>, 18> kRetail = {{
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

std::vector<int> Items(const std::vector<shop::Good> &goods) {
    std::vector<int> items;
    for (const shop::Good &good : goods) {
        items.push_back(good.item);
    }
    return items;
}

// A data folder with a datapacks folder beside it, and a game for the goods' conditions.
class ShopStock : public ::testing::Test {
protected:
    StubGame game;
    fs::path directory = fs::canonical(fs::temp_directory_path()) / std::format("dc_shops_{}", ProcessId());
    fs::path data = directory / "data";

    void SetUp() override {
        fs::remove_all(directory);
        fs::create_directories(data);
        quest::SetGame(&game);
        mod_report::Clear();
    }

    void TearDown() override {
        shop::EndVisit();
        shop::ShopStockHook().Clear();
        shop::ShopPriceHook().Clear();
        item::ClearCopies();
        quest::SetGame(nullptr);
        datapacks::Clear();
        hooks::LoadRules();
        item::Load();
        tags::Clear();
        shop::LoadStock();
        item::Clear();
        mod_report::Clear();
        fs::remove_all(directory);
    }

    void Pack(const std::string &pack, const std::string &path, const nlohmann::json &document) const {
        const fs::path file = directory / "datapacks" / pack / "gameplay" / path;
        fs::create_directories(file.parent_path());
        std::ofstream(file) << document.dump();
    }

    void Order(const std::string &packs) const {
        fs::create_directories(directory / "datapacks");
        std::ofstream(directory / "datapacks/datapacks.json") << R"({"schema_version":1,"load_order":[)" + packs + "]}";
        datapacks::Load(data, {});
        item::Load();
        tags::Load();
        shop::LoadStock();
    }

    static nlohmann::json Patch(const nlohmann::json &rows) {
        return {
            {"schema_version", 2           },
            {"kind",           "shop_patch"},
            {"shops",          rows        }
        };
    }

    static std::vector<int> Goods(int shop_no) {
        return Items(shop::Find(shop_no)->goods);
    }

    static std::vector<int> Sold(std::string_view id) {
        return Items(shop::OnSale(*shop::Find(id)));
    }

    // The list a visit hands the board, up to its end.
    static std::vector<int> Visited(int shop_no) {
        const s16       *list = shop::BeginVisit(shop_no);
        std::vector<int> items;
        for (int i = 0; i < shop::kMostGoods && list[i] >= 0; i++) {
            items.push_back(list[i]);
        }
        shop::EndVisit();
        return items;
    }

    static std::vector<mod_report::Entry> Of(mod_report::Kind kind) {
        std::vector<mod_report::Entry> found;
        std::ranges::copy_if(mod_report::Entries(), std::back_inserter(found), [kind](const mod_report::Entry &entry) { return entry.kind == kind; });
        return found;
    }
};

std::vector<int> RetailList(int shop_no) {
    std::vector<int> items;
    for (const s16 item : kRetail[static_cast<std::size_t>(shop_no)]) {
        if (item < 0) {
            break;
        }
        items.push_back(item);
    }
    return items;
}

} // namespace

TEST_F(ShopStock, WithoutPacksEveryShopSellsRetailsList) {
    Order("");
    for (int shop_no = 0; shop_no < shop::kRetailShops; shop_no++) {
        EXPECT_EQ(Goods(shop_no), RetailList(shop_no)) << shop_no;
        EXPECT_EQ(Visited(shop_no), RetailList(shop_no)) << shop_no;
        EXPECT_EQ(shop::Find(shop_no)->shop_no, shop_no);
    }
    // ShopNoInput lets 18 to 20 through; shop 0 stands in, as custom_shop.cpp's RetailShop had it.
    for (int shop_no = 18; shop_no <= 20; shop_no++) {
        EXPECT_EQ(Visited(shop_no), RetailList(0)) << shop_no;
    }
    EXPECT_EQ(shop::Find("vanilla:gaffer_early")->shop_no, 13);
    EXPECT_EQ(shop::Find("vanilla:suzy_4")->keeper, "vanilla:keeper/suzy");
    EXPECT_FALSE(shop::VisitPrice(ITEM_BREAD).has_value());
}

TEST_F(ShopStock, TheExportLoadsBackAsCompiled) {
    ASSERT_TRUE(shop::ExportStock(directory / "datapacks/exported"));
    Order(R"("exported")");
    for (int shop_no = 0; shop_no < shop::kRetailShops; shop_no++) {
        EXPECT_EQ(Goods(shop_no), RetailList(shop_no)) << shop_no;
    }
    EXPECT_TRUE(Of(mod_report::Kind::Problem).empty());

    // The document is what's read: one shop changed in it is changed in the game.
    const fs::path file = directory / "datapacks/exported/gameplay/shops/stock.json";
    nlohmann::json document = nlohmann::json::parse(std::ifstream(file));
    document["shops"][7]["items"] = {"vanilla:cheese"};
    std::ofstream(file) << document.dump();
    Order(R"("exported")");
    EXPECT_EQ(Goods(7), std::vector<int>{ITEM_CHEESE});
    EXPECT_EQ(Goods(8), RetailList(8));

    // A shop's ID and keeper are its number's: one renamed refuses the document, and the compiled lists stand.
    document["shops"][7]["keeper"] = "vanilla:keeper/jack";
    std::ofstream(file) << document.dump();
    Order(R"("exported")");
    EXPECT_EQ(Goods(7), RetailList(7));
}

TEST_F(ShopStock, TheTrackedDocumentIsTheExport) {
    ASSERT_TRUE(shop::ExportStock(directory / "exported"));
    const fs::path tracked = fs::path(__FILE__).parent_path().parent_path().parent_path() / "gameplay/shops/stock.json";
    EXPECT_EQ(nlohmann::json::parse(std::ifstream(tracked)), nlohmann::json::parse(std::ifstream(directory / "exported/gameplay/shops/stock.json")));
}

TEST_F(ShopStock, APatchReplacesAddsAndRemovesAndKeepsRepeats) {
    Pack("a", "shops/shops.patch.json",
         Patch({
             {{"shop", "vanilla:lana"}, {"items", {"vanilla:cheese", "vanilla:cheese", "vanilla:bread"}}                               },
             {{"shop", 2},              {"items", {{"remove", {"vanilla:flapping_fish"}}, {"add", {"vanilla:bread", "vanilla:bread"}}}}},
    }));
    Order(R"("a")");
    EXPECT_EQ(Goods(7), (std::vector<int>{ITEM_CHEESE, ITEM_CHEESE, ITEM_BREAD}));
    // remove takes every copy, as Noktus's patches do (docs/DOCUMENTS.md, "Patches"); add goes after the goods.
    std::vector<int> ruty = RetailList(2);
    std::erase(ruty, ITEM_FLAPPING_FISH);
    ruty.push_back(ITEM_BREAD);
    ruty.push_back(ITEM_BREAD);
    EXPECT_EQ(Visited(2), ruty);
}

TEST_F(ShopStock, AdditionsSurviveALaterPacksReplacement) {
    Pack("adds", "shops/shops.patch.json", Patch({
                                               {{"shop", "vanilla:jack"}, {"items", {{"add", {"vanilla:cheese"}}}}}
    }));
    Pack("rotates", "shops/shops.patch.json", Patch({
                                                  {{"shop", "vanilla:jack"}, {"items", {"vanilla:bread"}}}
    }));
    Order(R"("adds","rotates")");
    EXPECT_EQ(Visited(8), (std::vector<int>{ITEM_BREAD, ITEM_CHEESE}));
    EXPECT_TRUE(Of(mod_report::Kind::Conflict).empty());
}

TEST_F(ShopStock, TwoReplacementsConflictAndTheLaterWins) {
    Pack("one", "shops/shops.patch.json", Patch({
                                              {{"shop", "vanilla:lana"}, {"items", {"vanilla:cheese"}}}
    }));
    Pack("two", "shops/shops.patch.json", Patch({
                                              {{"shop", "vanilla:lana"}, {"items", {"vanilla:bread"}}}
    }));
    Order(R"("one","two")");
    EXPECT_EQ(Goods(7), std::vector<int>{ITEM_BREAD});
    const auto conflicts = Of(mod_report::Kind::Conflict);
    ASSERT_EQ(conflicts.size(), 1u);
    EXPECT_EQ(conflicts[0].part, "vanilla:lana items");
}

TEST_F(ShopStock, AKeeperRowChangesEveryListOfThatKeeper) {
    Pack("a", "shops/shops.patch.json", Patch({
                                            {{"keeper", "vanilla:keeper/suzy"}, {"items", {{"add", {"vanilla:cheese"}}}}}
    }));
    Order(R"("a")");
    for (int shop_no = 3; shop_no <= 6; shop_no++) {
        std::vector<int> expected = RetailList(shop_no);
        expected.push_back(ITEM_CHEESE);
        EXPECT_EQ(Visited(shop_no), expected) << shop_no;
    }
    EXPECT_EQ(Visited(7), RetailList(7));
}

TEST_F(ShopStock, EntriesTakeTagsConditionsPricesAndOnce) {
    Pack("a", "tags/a.snacks.json",
         {
             {"schema_version", 2                                  },
             {"kind",           "tag"                              },
             {"id",             "a:snacks"                         },
             {"of",             "item"                             },
             {"values",         {"vanilla:cheese", "vanilla:bread"}}
    });
    Pack("a", "shops/shops.patch.json",
         Patch({
             {{"shop", "vanilla:ruty"},
              {"items",
               {"#a:snacks",
                {{"item", "vanilla:premium_chicken"}, {"price", 7}},
                {{"item", "vanilla:mighty_healing"}, {"when", {{"party_size_at_least", 3}}}},
                {{"item", "vanilla:potato_cake"}, {"once", true}}}}},
    }));
    Order(R"("a")");
    EXPECT_EQ(Sold("vanilla:ruty"), (std::vector<int>{ITEM_CHEESE, ITEM_BREAD, ITEM_PREMIUM_CHICKEN, ITEM_POTATO_CAKE}));
    shop::BeginVisit(2);
    EXPECT_EQ(shop::VisitPrice(ITEM_PREMIUM_CHICKEN), 7);
    EXPECT_FALSE(shop::VisitPrice(ITEM_CHEESE).has_value());
    shop::EndVisit();
    EXPECT_FALSE(shop::VisitPrice(ITEM_PREMIUM_CHICKEN).has_value());
    // Carrying it, the party isn't sold another.
    game.items[ITEM_POTATO_CAKE] = 1;
    EXPECT_EQ(Sold("vanilla:ruty"), (std::vector<int>{ITEM_CHEESE, ITEM_BREAD, ITEM_PREMIUM_CHICKEN}));
    // Checked as the shop opens: three in the party, and the healing is sold.
    game.party = 3;
    EXPECT_EQ(Sold("vanilla:ruty"), (std::vector<int>{ITEM_CHEESE, ITEM_BREAD, ITEM_PREMIUM_CHICKEN, ITEM_MIGHTY_HEALING}));
}

TEST_F(ShopStock, APacksOwnShopIsMadeAndOthersAddToIt) {
    Pack("herbs", "shops/shops.patch.json", Patch({
                                                {{"shop", "herbs:stall"}, {"items", {"vanilla:antidote_drink"}}}
    }));
    Pack("more", "shops/shops.patch.json", Patch({
                                               {{"shop", "herbs:stall"}, {"items", {{"add", {"vanilla:holy_water"}}}}}
    }));
    Order(R"("herbs","more")");
    ASSERT_NE(shop::Find("herbs:stall"), nullptr);
    EXPECT_EQ(shop::Find("herbs:stall")->shop_no, -1);
    EXPECT_EQ(Sold("herbs:stall"), (std::vector<int>{ITEM_ANTIDOTE_DRINK, ITEM_HOLY_WATER}));
}

TEST_F(ShopStock, APatchThatCantBeUsedIsLeftOutWhole) {
    nlohmann::json many = nlohmann::json::array();
    for (int i = 0; i < 61; i++) {
        many.push_back("vanilla:bread");
    }
    Pack("full", "shops/shops.patch.json", Patch({
                                               {{"shop", "vanilla:lana"}, {"items", {"vanilla:cheese"}}},
                                               {{"shop", "vanilla:jack"}, {"items", many}              }
    }));
    Pack("bad", "shops/shops.patch.json", Patch({
                                              {{"shop", "vanilla:no_such_keeper"}, {"items", {"vanilla:bread"}}}
    }));
    Pack("both", "shops/shops.patch.json", Patch({
                                               {{"shop", "vanilla:lana"}, {"keeper", "vanilla:keeper/lana"}, {"items", {"vanilla:bread"}}}
    }));
    Order(R"("full","bad","both")");
    EXPECT_EQ(Goods(7), RetailList(7));
    EXPECT_EQ(Goods(8), RetailList(8));
    EXPECT_EQ(Of(mod_report::Kind::Problem).size(), 3u);
}

TEST_F(ShopStock, AnItemNothingLoadedHasIsLeftOutAndSaid) {
    Pack("a", "shops/shops.patch.json", Patch({
                                            {{"shop", "vanilla:lana"}, {"items", {{"add", {"other:honey", "vanilla:bread"}}}}}
    }));
    Order(R"("a")");
    std::vector<int> expected = RetailList(7);
    expected.push_back(ITEM_BREAD);
    EXPECT_EQ(Visited(7), expected);
    EXPECT_EQ(Of(mod_report::Kind::Problem).size(), 1u);
}

TEST_F(ShopStock, AQuestsShopSellsAStockAtItsPrices) {
    Pack("herbs", "shops/shops.patch.json",
         Patch({
             {{"shop", "herbs:stall"}, {"items", {{{"item", "vanilla:antidote_drink"}, {"price", 5}}, "vanilla:holy_water"}}}
    }));
    Order(R"("herbs")");
    quest::CustomShop shop;
    shop.look = 2;
    shop.stock = "herbs:stall";
    EXPECT_EQ(quest::CustomShopBegin(shop), 2);
    EXPECT_EQ(GetItemShopList(2)[0], ITEM_ANTIDOTE_DRINK);
    EXPECT_EQ(GetItemShopList(2)[1], ITEM_HOLY_WATER);
    EXPECT_EQ(GetItemShopList(2)[2], -1);
    EXPECT_EQ(shop::VisitPrice(ITEM_ANTIDOTE_DRINK), 5);
    EXPECT_FALSE(shop::VisitPrice(ITEM_HOLY_WATER).has_value());
    quest::CustomShopEnd();
    shop::EndVisit();
    EXPECT_EQ(Visited(2), RetailList(2));
}

TEST_F(ShopStock, AQuestDocumentNamesAShopThatIsThere) {
    Order("");
    const auto quest = [](const nlohmann::json &shop) {
        return nlohmann::json{
            {"schema_version", 2                                                                                                },
            {"kind",           "quest"                                                                                          },
            {"id",             "test:stall"                                                                                     },
            {"stages",         {"open"}                                                                                         },
            {"options",        {{{"npc", {{"town", 0}, {"villager", 1}}}, {"label", "buy"}, {"steps", {{{"open_shop", shop}}}}}}},
            {"text",           {{"buy", "Buy"}}                                                                                 }
        };
    };
    EXPECT_THROW(quest::RegisterDocument(quest({
                     {"look_of_shop", 0             },
                     {"stock",        "test:nowhere"}
    })),
                 std::runtime_error);
    EXPECT_THROW(quest::RegisterDocument(quest({
                     {"look_of_shop", 0                      },
                     {"stock",        "vanilla:lana"         },
                     {"goods",        nlohmann::json::array()}
    })),
                 std::runtime_error);
    EXPECT_NO_THROW(quest::RegisterDocument(quest({
        {"look_of_shop", 0             },
        {"stock",        "vanilla:lana"}
    })));
    quest::Clear();
}

TEST_F(ShopStock, RemoveTakesOtherPacksAdditionsAndReplacingAfterItIsAConflict) {
    Pack("adds", "shops/shops.patch.json", Patch({
                                               {{"shop", "vanilla:jack"}, {"items", {{"add", {"vanilla:cheese", "vanilla:bread"}}}}}
    }));
    Pack("removes", "shops/shops.patch.json", Patch({
                                                  {{"shop", "vanilla:jack"}, {"items", {{"remove", {"vanilla:cheese", "vanilla:gold_bullion"}}}}}
    }));
    Pack("replaces", "shops/shops.patch.json", Patch({
                                                   {{"shop", "vanilla:jack"}, {"items", {"vanilla:bomb"}}}
    }));
    Order(R"("adds","removes")");
    std::vector<int> jack = RetailList(8);
    std::erase(jack, ITEM_GOLD_BULLION);
    jack.push_back(ITEM_BREAD);
    EXPECT_EQ(Visited(8), jack);
    EXPECT_TRUE(Of(mod_report::Kind::Conflict).empty());

    Order(R"("adds","removes","replaces")");
    EXPECT_EQ(Visited(8), (std::vector<int>{ITEM_BOMB, ITEM_BREAD}));
    const auto conflicts = Of(mod_report::Kind::Conflict);
    ASSERT_EQ(conflicts.size(), 1u);
    EXPECT_EQ(conflicts[0].part, "vanilla:jack items");
}

TEST_F(ShopStock, AShopMayPass20AndAKeeperRowIsRefusedWholeWhenOneOfTheirShopsWouldPass60) {
    // Gaffer's full list takes more: his board grows (game/shop.cpp, ShopBoardCells).
    Pack("more", "shops/shops.patch.json", Patch({
                                               {{"keeper", "vanilla:keeper/gaffer"}, {"items", {{"add", {"vanilla:cheese", "vanilla:holy_water"}}}}}
    }));
    Order(R"("more")");
    std::vector<int> gaffer = RetailList(0);
    gaffer.push_back(ITEM_CHEESE);
    gaffer.push_back(ITEM_HOLY_WATER);
    EXPECT_EQ(Visited(0), gaffer);
    EXPECT_TRUE(Of(mod_report::Kind::Problem).empty());

    // 41 more would take his full list past 60 though his short one has room: neither changes.
    nlohmann::json many = nlohmann::json::array();
    for (int i = 0; i < 41; i++) {
        many.push_back("vanilla:bread");
    }
    Pack("too_many", "shops/shops.patch.json", Patch({
                                                   {{"keeper", "vanilla:keeper/gaffer"}, {"items", {{"add", many}}}}
    }));
    Order(R"("too_many")");
    EXPECT_EQ(Goods(0), RetailList(0));
    EXPECT_EQ(Visited(13), RetailList(13));
    EXPECT_EQ(Of(mod_report::Kind::Problem).size(), 1u);
}

TEST_F(ShopStock, TheListIsReadAgainAfterEachDealInAQuestsShopToo) {
    Pack("herbs", "shops/shops.patch.json",
         Patch({
             {{"shop", "herbs:stall"}, {"items", {{{"item", "vanilla:potato_cake"}, {"once", true}}, "vanilla:holy_water"}}}
    }));
    Order(R"("herbs")");
    quest::CustomShop shop;
    shop.look = 2;
    shop.stock = "herbs:stall";
    quest::CustomShopBegin(shop);
    EXPECT_EQ(GetItemShopList(2)[0], ITEM_POTATO_CAKE);
    // Bought: the board, filled again after the deal, no longer sells it.
    game.items[ITEM_POTATO_CAKE] = 1;
    EXPECT_EQ(GetItemShopList(2)[0], ITEM_HOLY_WATER);
    EXPECT_EQ(GetItemShopList(2)[1], -1);
    quest::CustomShopEnd();
    shop::EndVisit();
}

TEST_F(ShopStock, AHandlerChangesWhatAShopSellsAndTheGameChecksIt) {
    Order("");
    const std::vector<int>   retail = Visited(2);
    std::vector<std::string> told;
    shop::ShopStockHook().Add(
        [&told](shop::ShopStock &stock) {
            told.push_back(std::format("{} {} {} {}", stock.shop, stock.shop_no, stock.keeper.empty(), stock.goods.size()));
            stock.shop = "a:elsewhere";
            stock.goods = {
                {.item = ITEM_CHEESE, .price = 9},
                {.item = 30000},
                {.item = ITEM_BREAD, .price = -5},
                {.item = ITEM_PREMIUM_CHICKEN, .price = 99999}
            };
            stock.goods.resize(70, {.item = ITEM_BREAD});
        },
        0, "test");
    // Only the goods come back: an item no pack has left out, prices in range, at most 60.
    const s16       *list = shop::BeginVisit(2);
    std::vector<int> items;
    for (int i = 0; i < shop::kMostGoods && list[i] >= 0; i++) {
        items.push_back(list[i]);
    }
    EXPECT_EQ(list[shop::kMostGoods], -1);
    ASSERT_EQ(items.size(), static_cast<std::size_t>(shop::kMostGoods));
    EXPECT_EQ(items[0], ITEM_CHEESE);
    EXPECT_EQ(items[1], ITEM_BREAD);
    EXPECT_EQ(items[2], ITEM_PREMIUM_CHICKEN);
    EXPECT_EQ(shop::VisitPrice(ITEM_CHEESE), 9);
    EXPECT_FALSE(shop::VisitPrice(ITEM_BREAD).has_value());
    EXPECT_EQ(shop::VisitPrice(ITEM_PREMIUM_CHICKEN), 0x7FFF);
    shop::EndVisit();
    ASSERT_EQ(told.size(), 1u);
    EXPECT_EQ(told[0], std::format("vanilla:ruty 2 false {}", retail.size()));
    // A save's placeholder for an item no pack has isn't sold.
    shop::ShopStockHook().Clear();
    const int orphan = item::OrphanNumber("gone:herb");
    ASSERT_TRUE(item::IsOrphan(orphan));
    shop::ShopStockHook().Add([orphan](shop::ShopStock &stock) { stock.goods = {{.item = orphan}, {.item = ITEM_CHEESE}}; }, 0, "orphan");
    EXPECT_EQ(Visited(2), std::vector<int>{ITEM_CHEESE});
    // An item twice: the first price given is every copy's, as in a document.
    shop::ShopStockHook().Clear();
    shop::ShopStockHook().Add([](shop::ShopStock &stock) { stock.goods = {
                                                               {.item = ITEM_BREAD},
                                                               {.item = ITEM_BREAD, .price = 5},
                                                               {.item = ITEM_BREAD, .price = 8}
 }; }, 0,
                              "twice");
    EXPECT_EQ(Visited(2), (std::vector<int>{ITEM_BREAD, ITEM_BREAD, ITEM_BREAD}));
    shop::BeginVisit(2);
    EXPECT_EQ(shop::VisitPrice(ITEM_BREAD), 5);
    shop::EndVisit();
    // Without handlers, the documents' list.
    shop::ShopStockHook().Clear();
    EXPECT_EQ(Visited(2), retail);
}

TEST_F(ShopStock, AQuestsShopOfAStockReachesTheHook) {
    Pack("herbs", "shops/shops.patch.json",
         Patch({
             {{"shop", "herbs:stall"}, {"items", {"vanilla:holy_water"}}}
    }));
    Order(R"("herbs")");
    std::vector<std::string> told;
    shop::ShopStockHook().Add(
        [&told](shop::ShopStock &stock) {
            told.push_back(std::format("{} {}", stock.shop, stock.shop_no));
            stock.goods.push_back({.item = ITEM_BREAD, .price = 3});
        },
        0, "test");
    quest::CustomShop shop;
    shop.look = 2;
    shop.stock = "herbs:stall";
    quest::CustomShopBegin(shop);
    EXPECT_EQ(GetItemShopList(2)[0], ITEM_HOLY_WATER);
    EXPECT_EQ(GetItemShopList(2)[1], ITEM_BREAD);
    EXPECT_EQ(GetItemShopList(2)[2], -1);
    EXPECT_EQ(shop::VisitPrice(ITEM_BREAD), 3);
    quest::CustomShopEnd();
    shop::EndVisit();
    ASSERT_FALSE(told.empty());
    EXPECT_EQ(told[0], "herbs:stall -1");
    // A quest's shop of its own goods doesn't reach it.
    told.clear();
    quest::CustomShop own;
    own.look = 2;
    own.goods = {
        {ITEM_CHEESE, 4}
    };
    quest::CustomShopBegin(own);
    EXPECT_EQ(GetItemShopList(2)[0], ITEM_CHEESE);
    EXPECT_EQ(GetItemShopList(2)[1], -1);
    quest::CustomShopEnd();
    EXPECT_TRUE(told.empty());
}

TEST_F(ShopStock, APriceIsWorkedOutOnceAVisit) {
    Order("");
    int asked = 0;
    shop::ShopPriceHook().Add(
        [&asked](shop::ShopPrice &price) {
            asked++;
            price.price = price.sell ? price.price * 2 : 40000;
        },
        0, "test");
    // No visit: the game's price.
    EXPECT_EQ(shop::VisitItemPrice(ITEM_BREAD, true, 15), 15);
    EXPECT_EQ(asked, 0);
    shop::BeginVisit(2);
    EXPECT_EQ(shop::VisitItemPrice(ITEM_BREAD, true, 15), 30);
    EXPECT_EQ(shop::VisitItemPrice(ITEM_BREAD, true, 15), 30);
    EXPECT_EQ(shop::VisitItemPrice(ITEM_BREAD, false, 30), 0x7FFF) << "at most 32,767";
    EXPECT_EQ(asked, 2) << "once a visit for each item and side";
    // Another price from the game for the item (a quest's own price laid over): worked out again.
    EXPECT_EQ(shop::VisitItemPrice(ITEM_BREAD, true, 20), 40);
    EXPECT_EQ(asked, 3);
    // The visit starts again after a deal: worked out again.
    shop::BeginVisit(2);
    EXPECT_EQ(shop::VisitItemPrice(ITEM_BREAD, true, 15), 30);
    EXPECT_EQ(asked, 4);
    shop::EndVisit();
    shop::ShopPriceHook().Clear();
    shop::BeginVisit(2);
    EXPECT_EQ(shop::VisitItemPrice(ITEM_BREAD, true, 15), 15) << "no handlers: the game's";
    shop::EndVisit();
}

TEST_F(ShopStock, ARuleChangesAPriceByShopItemAndSide) {
    const auto rule = [](const std::string &id, nlohmann::json body) {
        body["schema_version"] = 2;
        body["kind"] = "hook_rule";
        body["id"] = id;
        body["hook"] = "vanilla:shop.price";
        return body;
    };
    Pack("a", "hooks/a.cheap_bread.json", rule("a:cheap_bread", {
                                                                    {"if",       {{"item", "vanilla:bread"}, {"side", "sell"}}},
                                                                    {"multiply", {{"price", 0.5}}                             }
    }));
    Pack("a", "hooks/a.ruty_dear.json", rule("a:ruty_dear", {
                                                                {"if",  {{"shop", "vanilla:ruty"}, {"side", "buy"}}},
                                                                {"add", {{"price", 3}}                             }
    }));
    Pack("a", "hooks/a.nowhere.json", rule("a:nowhere", {
                                                            {"if",  {{"shop", "b:stall"}}},
                                                            {"set", {{"price", 1}}       }
    }));
    Pack("a", "hooks/a.wrong_side.json", rule("a:wrong_side", {
                                                                  {"if",  {{"side", "steal"}}},
                                                                  {"set", {{"price", 1}}     }
    }));
    Order(R"("a")");
    hooks::LoadRules();
    // Another pack's shop not loaded: said and left out, leaving nothing to match, so refused (two lines); a side no price has:
    // refused.
    EXPECT_EQ(Of(mod_report::Kind::Problem).size(), 3u);
    shop::BeginVisit(2); // vanilla:ruty
    EXPECT_EQ(shop::VisitItemPrice(ITEM_BREAD, true, 15), 8);
    EXPECT_EQ(shop::VisitItemPrice(ITEM_BREAD, false, 30), 33);
    EXPECT_EQ(shop::VisitItemPrice(ITEM_CHEESE, true, 20), 20);
    shop::EndVisit();
    shop::BeginVisit(0);
    EXPECT_EQ(shop::VisitItemPrice(ITEM_BREAD, false, 30), 30) << "another shop";
    // A price no rule changes stays the game's, below 0 too.
    EXPECT_EQ(shop::VisitItemPrice(ITEM_CHEESE, false, -100), -100);
    shop::EndVisit();
}

TEST_F(ShopStock, APriceRuleMatchesKeeperTagsAndACopysItem) {
    const auto rule = [](const std::string &id, nlohmann::json body) {
        body["schema_version"] = 2;
        body["kind"] = "hook_rule";
        body["id"] = id;
        body["hook"] = "vanilla:shop.price";
        return body;
    };
    Pack("a", "tags/a.snacks.json", {
                                        {"schema_version", 2                 },
                                        {"kind",           "tag"             },
                                        {"id",             "a:snacks"        },
                                        {"of",             "item"            },
                                        {"values",         {"vanilla:cheese"}}
    });
    Pack("a", "hooks/a.snacks.json", rule("a:snacks", {
                                                          {"if",  {{"item", "#a:snacks"}}},
                                                          {"add", {{"price", 1}}         }
    }));
    Pack("a", "hooks/a.charm.json", rule("a:charm", {
                                                        {"if",       {{"item", "test:charm"}}},
                                                        {"multiply", {{"price", 3}}          }
    }));
    Pack("a", "hooks/a.keeper.json", rule("a:keeper", {
                                                          {"if",  {{"keeper", "vanilla:keeper/gaffer"}}},
                                                          {"add", {{"price", 100}}                     }
    }));
    Pack("a", "hooks/a.no_keeper.json", rule("a:no_keeper", {
                                                                {"if",  {{"keeper", "vanilla:keeper/rutty"}}},
                                                                {"set", {{"price", 1}}                      }
    }));
    Pack("a", "hooks/a.typo.json", rule("a:typo", {
                                                      {"if",  {{"shop", "vanilla:rutty"}}},
                                                      {"set", {{"price", 1}}             }
    }));
    Order(R"("a")");
    // An item with state lies in the bag under a handle: priced as its item.
    item::ClearCopies();
    item::Register(item::Def{.id = "test:charm", .number = item::kCustomFirst, .state = {{"luck", 1.0}}});
    hooks::LoadRules();
    // A keeper or a game's shop that isn't one: refused.
    EXPECT_EQ(Of(mod_report::Kind::Problem).size(), 2u);
    const int handle = item::NewCopy(*item::Find("test:charm"));
    ASSERT_GE(handle, item::kHandleFirst);
    shop::BeginVisit(2); // Ruty's
    EXPECT_EQ(shop::VisitItemPrice(ITEM_CHEESE, true, 10), 11);
    EXPECT_EQ(shop::VisitItemPrice(handle, true, 10), 30);
    shop::EndVisit();
    const shop::Stock *gaffer = nullptr;
    for (int shop_no = 0; shop_no < shop::kRetailShops && gaffer == nullptr; shop_no++) {
        if (shop::Find(shop_no)->keeper == "vanilla:keeper/gaffer") {
            gaffer = shop::Find(shop_no);
        }
    }
    ASSERT_NE(gaffer, nullptr);
    shop::BeginVisit(*gaffer);
    EXPECT_EQ(shop::VisitItemPrice(ITEM_BREAD, false, 30), 130);
    shop::EndVisit();
    item::ClearCopies();
}

TEST(ShopBoard, ABoardOfMoreThan20GoodsGrowsInRowsOfFive) {
    EXPECT_EQ(ShopBoardCellsFor(0), 30);
    EXPECT_EQ(ShopBoardCellsFor(20), 30);
    EXPECT_EQ(ShopBoardCellsFor(21), 35);
    EXPECT_EQ(ShopBoardCellsFor(25), 35);
    EXPECT_EQ(ShopBoardCellsFor(26), 40);
    EXPECT_EQ(ShopBoardCellsFor(60), 70);
}

TEST(ShopBoard, AShorterBoardKeepsTheCursorOnItButLeavesThePlayersOwn) {
    const ShopMenuWork were = ShopMenu;
    ShopMenu.side = SHOP_SIDE_STOCK;
    ShopMenu.board.cursor = 52;
    ShopMenu.stock_top_row = 7;
    ShopFitCursorToBoard(35);
    EXPECT_EQ(ShopMenu.board.cursor, 32);
    EXPECT_EQ(ShopMenu.stock_top_row, 3);
    // On the player's own board the cursor counts that board's cells.
    ShopMenu.side = SHOP_SIDE_PERSONAL;
    ShopMenu.board.cursor = 52;
    ShopMenu.stock_top_row = 1;
    ShopFitCursorToBoard(30);
    EXPECT_EQ(ShopMenu.board.cursor, 52);
    EXPECT_EQ(ShopMenu.stock_top_row, 1);
    ShopMenu = were;
}

} // namespace dc::test
