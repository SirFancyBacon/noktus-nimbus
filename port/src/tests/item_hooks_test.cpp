// nlohmann/json before the game headers, whose one-letter macros it cannot stand.
#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#include <optional>
#include <print>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

#include "battlemenu.hpp"
#include "character.hpp"
#include "dngstatusdata.hpp"
#include "dun/gameloop.hpp"
#include "item/framework.hpp"
#include "item/hooks.hpp"
#include "item/host.hpp"
#include "itembombeffect.hpp"
#include "itemdata.hpp"
#include "mainitemmodel.hpp"
#include "menu_draw.hpp"
#include "menu_inventory.hpp"
#include "menu_misc.hpp"
#include "menu_save.hpp"
#include "platform/datapacks.hpp"
#include "platform/mod_report.hpp"
#include "randomitem.hpp"
#include "savedata.hpp"
#include "tags/tags.hpp"
#include "tests/platform_fixture.hpp"
#include "userstatus.hpp"

namespace dc::game {
extern PERSONAL_BOARD *PerBoardPt;       // menu_draw.cpp
extern CUserStatus    *PerBoardStatusPt; // menu_draw.cpp
} // namespace dc::game

namespace dc::test {

using namespace dc::game;
using namespace dc::platform;

namespace {

namespace fs = std::filesystem;

std::vector<mod_report::Entry> Problems() {
    std::vector<mod_report::Entry> found;
    for (const mod_report::Entry &entry : mod_report::Entries()) {
        if (entry.kind == mod_report::Kind::Problem) {
            found.push_back(entry);
        }
    }
    return found;
}

// The items loaded with no packs, and a save of the party in a dungeon whose bag the game's room checks read.
class ItemPickupTest : public ::testing::Test {
protected:
    alignas(64) static inline CSaveData save;
    fs::path     directory = fs::canonical(fs::temp_directory_path()) / std::format("dc_item_hooks_{}", ProcessId());
    CSaveData   *saved_data = nullptr;
    CUserStatus *saved_status = nullptr;
    int          saved_map = 0;

    void SetUp() override {
        fs::remove_all(directory);
        fs::create_directories(directory / "data");
        fs::create_directories(directory / "datapacks");
        std::ofstream(directory / "datapacks/datapacks.json") << R"({ "schema_version": 1, "load_order": [] })";
        mod_report::Clear();
        datapacks::Load(directory / "data", {});
        item::Load();
        saved_data = SaveData;
        saved_status = UserStatus;
        saved_map = selectMapNo;
        save.Initialize();
        SaveData = &save;
        UserStatus = save.GetDngStatus();
        UserStatus->party_size = 1;
        UserStatus->cur_chara = 0;
    }

    void TearDown() override {
        item::ItemPickupHook().Clear();
        item::ForgetSteals();
        SaveData = saved_data;
        UserStatus = saved_status;
        selectMapNo = saved_map;
        datapacks::Clear();
        item::Clear();
        mod_report::Clear();
        fs::remove_all(directory);
    }

    static CDngStatusData &Status() { return *save.GetDngStatus(); }

    // The bag's room for items taken: its places all held.
    static void FillTheBag() {
        Status().item_pack.num = 3;
        for (int slot = 0; slot < 3; slot++) {
            Status().item_pack.item[slot] = ITEM_BREAD;
        }
    }
};

const auto kRoom = [](int) { return true; };
const auto kNoRoom = [](int) { return false; };

} // namespace

TEST_F(ItemPickupTest, GoesAheadUnlessTheLastWordCancels) {
    hooks::Event<item::ItemPickup> &hook = item::ItemPickupHook();
    ASSERT_FALSE(hook.Active()) << "no handler: the one branch";

    std::vector<std::string> heard;
    hook.AddBefore(
        [&](item::ItemPickup &pickup) {
            heard.push_back("first");
            pickup.cancelled = true;
            pickup.item = ITEM_CHEESE;
            // Not outputs: the game keeps its own.
            pickup.count = 9;
            pickup.dungeon = 6;
            pickup.volume = 3;
        },
        5, "first");
    hook.AddBefore([](item::ItemPickup &) { throw std::runtime_error("broken"); }, 3, "broken");
    hook.AddAfter([&](const item::ItemPickup &pickup) { heard.push_back(std::format("after {} volume {}", pickup.item, pickup.volume)); }, 0, "after");
    hook.AddCancelled([&](const item::ItemPickup &pickup) { heard.push_back(std::format("cancelled {} count {}", pickup.item, pickup.count)); }, 0, "cancelled");

    // Cancelled: the cancelled handlers hear the pickup as the game has it, the after ones nothing.
    item::ItemPickup pickup{.source = item::PickupSource::Floor, .item = ITEM_BREAD, .dungeon = 1, .floor = 3};
    EXPECT_FALSE(item::ItemPickupGoesAhead(pickup, kRoom));
    EXPECT_TRUE(pickup.cancelled);
    EXPECT_EQ(pickup.item, ITEM_BREAD);
    EXPECT_EQ(pickup.dungeon, 1);
    EXPECT_EQ(heard, (std::vector<std::string>{"first", std::format("cancelled {} count 1", static_cast<int>(ITEM_BREAD))}));
    ASSERT_EQ(Problems().size(), 1u) << "the broken handler is switched off and reported";
    EXPECT_TRUE(Problems()[0].message.contains("broken"));

    // A later handler undoes the cancel: it goes ahead with the item the first gave, and only the item comes back.
    heard.clear();
    hook.AddBefore([](item::ItemPickup &pickup) { pickup.cancelled = false; }, -1, "undo");
    pickup = {.source = item::PickupSource::Floor, .item = ITEM_BREAD, .dungeon = 1, .floor = 3};
    EXPECT_TRUE(item::ItemPickupGoesAhead(pickup, kRoom));
    EXPECT_FALSE(pickup.cancelled);
    EXPECT_EQ(pickup.item, ITEM_CHEESE);
    EXPECT_EQ(pickup.count, 1);
    EXPECT_EQ(pickup.dungeon, 1);
    EXPECT_EQ(pickup.volume, -1);
    pickup.volume = 2;
    item::ItemWasPickedUp(pickup);
    EXPECT_EQ(heard, (std::vector<std::string>{"first", std::format("after {} volume 2", static_cast<int>(ITEM_CHEESE))}));
}

TEST_F(ItemPickupTest, AKeyOrAStoryItemIsNeitherCancelledNorChanged) {
    // Every floor exit's key the dungeon takes (DunMoveChara's gate key items) is one.
    for (const int key : {ITEM_DRAN_S_CREST, ITEM_SHINY_STONE, ITEM_RED_BERRY, ITEM_HOOK, ITEM_KING_S_SLATE, ITEM_GUN_POWDER, ITEM_CLOCK_HANDS, ITEM_POINTY_CHESTNUT,
                          ITEM_BLACK_KNIGHT_CREST}) {
        EXPECT_TRUE(item::IsProtectedPickup(key)) << key;
    }
    ASSERT_FALSE(item::With<item::KeyItem>().empty());
    ASSERT_FALSE(item::With<item::QuestItem>().empty());
    EXPECT_TRUE(item::IsProtectedPickup(item::With<item::KeyItem>().front()->number));
    EXPECT_TRUE(item::IsProtectedPickup(item::With<item::QuestItem>().front()->number));
    EXPECT_FALSE(item::IsProtectedPickup(ITEM_BREAD));
    EXPECT_FALSE(item::IsProtectedPickup(ITEM_WEAPON_DAGGER));

    bool cancel = true;
    int  heard = 0;
    item::ItemPickupHook().AddBefore(
        [&](item::ItemPickup &pickup) {
            heard++;
            pickup.cancelled = cancel;
            pickup.item = ITEM_BREAD;
        },
        0, "test");
    item::ItemPickup pickup{.item = ITEM_HOOK};
    EXPECT_TRUE(item::ItemPickupGoesAhead(pickup, kRoom));
    EXPECT_EQ(pickup.item, ITEM_HOOK);
    cancel = false;
    pickup = {.source = item::PickupSource::Chest, .item = item::With<item::KeyItem>().front()->number};
    EXPECT_TRUE(item::ItemPickupGoesAhead(pickup, kRoom));
    EXPECT_EQ(pickup.item, item::With<item::KeyItem>().front()->number);
    EXPECT_EQ(heard, 2) << "its handlers still hear it";
}

TEST_F(ItemPickupTest, AChangedItemThatDoesntFitLeavesTheGames) {
    int given = -1;
    item::ItemPickupHook().AddBefore([&given](item::ItemPickup &pickup) { pickup.item = given; }, 0, "test");
    const auto picked = [&given](item::ItemPickup pickup, int item, bool room = true) {
        given = item;
        EXPECT_TRUE(item::ItemPickupGoesAhead(pickup, room ? std::function<bool(int)>(kRoom) : std::function<bool(int)>(kNoRoom)));
        return pickup.item;
    };
    const item::ItemPickup floor{.source = item::PickupSource::Floor, .item = ITEM_BREAD};
    const item::ItemPickup small{.source = item::PickupSource::Chest, .item = ITEM_BREAD};
    const item::ItemPickup large{.source = item::PickupSource::Chest, .item = ITEM_WEAPON_DAGGER, .large = true};

    EXPECT_EQ(picked(floor, ITEM_CHEESE), ITEM_CHEESE);
    EXPECT_EQ(picked(floor, ITEM_CHEESE, false), ITEM_BREAD) << "no room for it";
    EXPECT_EQ(picked(floor, -1), ITEM_BREAD) << "never none: a cancel stops a pickup";
    constexpr int kNothing = 0x0FFF; // past the custom items a test loads, short of the copies' handles
    ASSERT_EQ(item::Find(kNothing), nullptr);
    EXPECT_EQ(picked(floor, kNothing), ITEM_BREAD) << "no pack has it";
    const int orphan = item::OrphanNumber("test:gone");
    ASSERT_GE(orphan, 0);
    EXPECT_EQ(picked(floor, orphan), ITEM_BREAD) << "a save's placeholder";
    EXPECT_EQ(picked(floor, ITEM_WEAPON_DAGGER), ITEM_WEAPON_DAGGER) << "a weapon off the floor, where it fits";

    // A box gives what its kind holds.
    EXPECT_EQ(picked(small, ITEM_WEAPON_DAGGER), ITEM_BREAD);
    EXPECT_EQ(picked(small, ITEM_ATTACH_FIRE), ITEM_ATTACH_FIRE);
    EXPECT_EQ(picked(large, ITEM_CHEESE), ITEM_WEAPON_DAGGER);
    EXPECT_EQ(picked(large, ITEM_WEAPON_BONE_SLINGSHOT), ITEM_WEAPON_BONE_SLINGSHOT);

    // The Map and the Magical Crystal only from a small box, where the game sets them rather than bagging them.
    EXPECT_EQ(picked(small, ITEM_MAP), ITEM_MAP);
    EXPECT_EQ(picked(small, ITEM_MAGICAL_CRYSTAL), ITEM_MAGICAL_CRYSTAL);
    EXPECT_EQ(picked(floor, ITEM_MAP), ITEM_BREAD);
    EXPECT_EQ(picked({.source = item::PickupSource::TownBox, .item = ITEM_BREAD}, ITEM_MAGICAL_CRYSTAL), ITEM_BREAD);

    // Nor a key or a story item: given early, it could break the floor or the story.
    EXPECT_EQ(picked(floor, ITEM_HOOK), ITEM_BREAD);
    EXPECT_EQ(picked(small, item::With<item::KeyItem>().front()->number), ITEM_BREAD);
    EXPECT_EQ(picked(small, item::With<item::QuestItem>().front()->number), ITEM_BREAD);

    // The room check is for one: a town box of several gives no weapon, whose copies past the row would be lost.
    EXPECT_EQ(picked({.source = item::PickupSource::TownBox, .item = ITEM_BREAD, .count = 3}, ITEM_WEAPON_DAGGER), ITEM_BREAD);
    EXPECT_EQ(picked({.source = item::PickupSource::TownBox, .item = ITEM_BREAD, .count = 3}, ITEM_CHEESE), ITEM_CHEESE);
    EXPECT_EQ(picked({.source = item::PickupSource::TownBox, .item = ITEM_BREAD}, ITEM_WEAPON_DAGGER), ITEM_WEAPON_DAGGER);
}

TEST_F(ItemPickupTest, ThereIsRoomAsTheGameChecksIt) {
    EXPECT_TRUE(item::PickupFits(ITEM_BREAD));
    FillTheBag();
    EXPECT_FALSE(item::PickupFits(ITEM_BREAD));
    EXPECT_TRUE(item::PickupFits(ITEM_MAP)) << "the game always takes the Map";

    EXPECT_TRUE(item::PickupFits(ITEM_ATTACH_FIRE));
    for (auto &attachment : Status().consumable_items) {
        attachment.id = ITEM_ATTACH_FIRE;
    }
    EXPECT_FALSE(item::PickupFits(ITEM_ATTACH_FIRE));

    // A weapon needs a place in its owner's row of ten, which CheckItemGet doesn't ask.
    EXPECT_TRUE(item::PickupFits(ITEM_WEAPON_DAGGER));
    for (int slot = 0; slot < 10; slot++) {
        Status().chara_weapons[0][slot].item_no = ITEM_WEAPON_DAGGER;
    }
    EXPECT_EQ(Status().CheckItemGet(ITEM_WEAPON_DAGGER), 0);
    EXPECT_FALSE(item::PickupFits(ITEM_WEAPON_DAGGER));
    EXPECT_TRUE(item::PickupFits(ITEM_WEAPON_BONE_SLINGSHOT)) << "another character's row";
}

TEST_F(ItemPickupTest, ADungeonPickupHearsWhereItIs) {
    int item = ITEM_BREAD;
    EXPECT_TRUE(item::DungeonPickupGoesAhead(item::PickupSource::Floor, item)) << "no handler: at once";
    EXPECT_EQ(item, ITEM_BREAD);

    selectMapNo = 2;
    Status().cur_floor = 4;
    Status().cur_chara = 3;
    std::vector<item::ItemPickup> heard;
    item::ItemPickupHook().AddBefore(
        [&heard](item::ItemPickup &pickup) {
            heard.push_back(pickup);
            pickup.item = ITEM_CHEESE;
        },
        0, "before");
    item::ItemPickupHook().AddAfter([&heard](const item::ItemPickup &pickup) { heard.push_back(pickup); }, 0, "after");
    EXPECT_TRUE(item::DungeonPickupGoesAhead(item::PickupSource::Floor, item));
    EXPECT_EQ(item, ITEM_CHEESE);
    item::DungeonItemPickedUp(item::PickupSource::Floor, item, 0);
    item::DungeonItemPickedUp(item::PickupSource::Chest, ITEM_ATTACH_ATTACK, 2);
    ASSERT_EQ(heard.size(), 3u);
    EXPECT_EQ(heard[0].source, item::PickupSource::Floor);
    EXPECT_EQ(heard[0].item, ITEM_BREAD);
    EXPECT_EQ(heard[0].dungeon, 2);
    EXPECT_EQ(heard[0].floor, 5);
    EXPECT_EQ(heard[0].character, 3);
    EXPECT_EQ(heard[0].roll, -1);
    EXPECT_FALSE(heard[0].back);
    EXPECT_EQ(heard[1].item, ITEM_CHEESE);
    EXPECT_EQ(heard[1].volume, -1) << "an item that rolls no value";
    EXPECT_EQ(heard[2].volume, 2);
}

TEST_F(ItemPickupTest, OnlyAnAfterHandlerLeavesThePickupAsTheGames) {
    int heard = 0;
    item::ItemPickupHook().AddAfter([&heard](const item::ItemPickup &) { heard++; }, 0, "quest");
    ASSERT_TRUE(item::ItemPickupHook().Active());
    int item = ITEM_BREAD;
    EXPECT_TRUE(item::DungeonPickupGoesAhead(item::PickupSource::Chest, item));
    EXPECT_EQ(item, ITEM_BREAD);
    int stolen = ITEM_CHEESE;
    EXPECT_TRUE(item::StealGoesAhead(stolen, 3, 0));
    EXPECT_EQ(stolen, ITEM_CHEESE);
    int script_item = ITEM_BREAD;
    EXPECT_TRUE(item::TownBoxGoesAhead(script_item, 2));
    EXPECT_EQ(script_item, ITEM_BREAD);
    EXPECT_EQ(heard, 0) << "nothing is in the bag yet";
}

TEST_F(ItemPickupTest, AStealIsAskedOnlyWhenTheGameWouldSteal) {
    int asked = 0;
    item::ItemPickupHook().AddBefore([&asked](item::ItemPickup &) { asked++; }, 0, "test");
    int stolen = ITEM_BREAD;
    EXPECT_FALSE(item::StealGoesAhead(stolen, 10, 0)) << "a roll of 10 or more steals nothing";
    EXPECT_EQ(asked, 0);
    EXPECT_TRUE(item::StealGoesAhead(stolen, 9, 0));
    EXPECT_EQ(asked, 1);
    FillTheBag();
    EXPECT_FALSE(item::StealGoesAhead(stolen, 0, 0)) << "no room: no steal, and no message";
    EXPECT_EQ(asked, 1);
}

TEST_F(ItemPickupTest, WithoutHandlersAStealIsTheGames) {
    // Retail's roll and room checks, moved out of CheckDmg: under 10 with room steals, the item unchanged.
    ASSERT_FALSE(item::ItemPickupHook().Active());
    int stolen = ITEM_BREAD;
    EXPECT_FALSE(item::StealGoesAhead(stolen, 10, 0));
    EXPECT_FALSE(item::StealGoesAhead(stolen, 99, 0));
    EXPECT_TRUE(item::StealGoesAhead(stolen, 9, 0));
    EXPECT_TRUE(item::StealGoesAhead(stolen, 0, -1)) << "a full set of flying items still steals: Set drops it, as retail";
    EXPECT_EQ(stolen, ITEM_BREAD);
    FillTheBag();
    EXPECT_FALSE(item::StealGoesAhead(stolen, 0, 0));
}

TEST_F(ItemPickupTest, AStealsAfterHalfHearsTheHitsRollAndCharacter) {
    selectMapNo = 1;
    Status().cur_chara = 2;
    std::vector<item::ItemPickup> after;
    item::ItemPickupHook().AddBefore([](item::ItemPickup &pickup) { pickup.item = ITEM_CHEESE; }, 0, "before");
    item::ItemPickupHook().AddAfter([&after](const item::ItemPickup &pickup) { after.push_back(pickup); }, 0, "after");
    int stolen = ITEM_BREAD;
    ASSERT_TRUE(item::StealGoesAhead(stolen, 7, 3));
    ASSERT_EQ(stolen, ITEM_CHEESE);
    // By the time it has flown home, another character leads.
    Status().cur_chara = 4;
    item::StolenItemPickedUp(3, stolen, 0);
    ASSERT_EQ(after.size(), 1u);
    EXPECT_EQ(after[0].source, item::PickupSource::Stolen);
    EXPECT_EQ(after[0].item, ITEM_CHEESE);
    EXPECT_EQ(after[0].roll, 7);
    EXPECT_EQ(after[0].character, 2);
    EXPECT_EQ(after[0].dungeon, 1);
    // Taken once: the slot's next arrival, made while no handler kept it, is rebuilt.
    item::StolenItemPickedUp(3, stolen, 2);
    ASSERT_EQ(after.size(), 2u);
    EXPECT_EQ(after[1].roll, -1);
    EXPECT_EQ(after[1].character, 4);
    EXPECT_EQ(after[1].volume, 2);
    // Forgotten as the stolen items are freed: nothing stale reaches a later steal.
    stolen = ITEM_BREAD;
    ASSERT_TRUE(item::StealGoesAhead(stolen, 1, 5));
    item::ForgetSteals();
    item::StolenItemPickedUp(5, ITEM_CHEESE, 0);
    EXPECT_EQ(after.back().roll, -1);
}

TEST_F(ItemPickupTest, ATownBoxsAfterHalfHearsItsCountAndValue) {
    std::vector<item::ItemPickup> after;
    item::ItemPickupHook().AddAfter([&after](const item::ItemPickup &pickup) { after.push_back(pickup); }, 0, "after");
    item::TownBoxPickedUp(ITEM_ATTACH_ATTACK, 2, 3);
    item::TownBoxPickedUp(1, -1, -1);
    item::TownBoxPickedUp(ITEM_BREAD, 0, -1);
    ASSERT_EQ(after.size(), 2u) << "a box of none of its item gives nothing";
    EXPECT_EQ(after[0].source, item::PickupSource::TownBox);
    EXPECT_EQ(after[0].item, ITEM_ATTACH_ATTACK);
    EXPECT_EQ(after[0].count, 2);
    EXPECT_EQ(after[0].volume, 3);
    EXPECT_EQ(after[1].item, ITEM_WEAPON_DAGGER_BROKEN);
    EXPECT_EQ(after[1].count, 1);
    EXPECT_EQ(after[1].volume, -1);
}

TEST_F(ItemPickupTest, ATownBoxIsInTheScriptsNumbers) {
    std::vector<item::ItemPickup> heard;
    int                           given = -1;
    item::ItemPickupHook().AddBefore(
        [&](item::ItemPickup &pickup) {
            heard.push_back(pickup);
            if (given >= 0) {
                pickup.item = given;
            }
        },
        0, "test");
    // The scripts' old weapon number 1 is the broken Dagger; left alone, the script's number stays.
    int script_item = 1;
    EXPECT_TRUE(item::TownBoxGoesAhead(script_item, -1));
    EXPECT_EQ(script_item, 1);
    ASSERT_EQ(heard.size(), 1u);
    EXPECT_EQ(heard[0].source, item::PickupSource::TownBox);
    EXPECT_EQ(heard[0].item, ITEM_WEAPON_DAGGER_BROKEN);
    EXPECT_EQ(heard[0].count, 1);
    EXPECT_EQ(heard[0].dungeon, -1);
    EXPECT_EQ(heard[0].floor, 0);
    // Changed, it's the item's own number, which the scripts' numbering passes unchanged.
    given = ITEM_CHEESE;
    script_item = ITEM_BREAD;
    EXPECT_TRUE(item::TownBoxGoesAhead(script_item, 3));
    EXPECT_EQ(script_item, ITEM_CHEESE);
    EXPECT_EQ(TransWepNo(script_item), ITEM_CHEESE);
    EXPECT_EQ(heard.back().count, 3);
    // A box of none of its item gives nothing, and asks nobody.
    EXPECT_TRUE(item::TownBoxGoesAhead(script_item, 0));
    EXPECT_EQ(heard.size(), 2u);
}

TEST_F(ItemPickupTest, AFloorItemCancelledStaysUntilThePlayerWalksAway) {
    CRandomItem floor{};
    for (int slot = 0; slot < 32; slot++) {
        floor.id[slot] = -1;
    }
    float where[4] = {CharaMain.pos[0], CharaMain.pos[1] - 1.75f, CharaMain.pos[2], 1.0f};
    floor.Set(where, 1, -1, ITEM_BREAD);
    floor.state[0] = RandomItemState::WAITING;

    // No handler: it's queued and gone from the floor, drawing no random number.
    std::srand(77);
    const int next = std::rand();
    std::srand(77);
    EXPECT_EQ(floor.CheckPosition(), 0);
    EXPECT_EQ(floor.pickup_event[0], ITEM_BREAD);
    EXPECT_EQ(floor.id[0], -1);
    EXPECT_EQ(std::rand(), next);

    // Cancelled: it stays, held as told (no message), and isn't asked again while the player stands there.
    floor.Set(where, 1, -1, ITEM_BREAD);
    floor.state[0] = RandomItemState::WAITING;
    int asked = 0;
    item::ItemPickupHook().AddBefore(
        [&asked](item::ItemPickup &pickup) {
            asked++;
            pickup.cancelled = true;
        },
        0, "test");
    floor.CheckPosition();
    EXPECT_EQ(asked, 1);
    EXPECT_EQ(floor.id[0], 1);
    EXPECT_EQ(floor.pickup_event[0], -1);
    EXPECT_EQ(floor.pickup_blocked[0], 3);
    EXPECT_EQ(floor.checkErr(), 0);
    floor.CheckPosition();
    EXPECT_EQ(asked, 1);
    // Walked away and back: asked once more.
    const float saved_x = CharaMain.pos[0];
    CharaMain.pos[0] += 9.0f;
    floor.CheckPosition();
    CharaMain.pos[0] = saved_x;
    EXPECT_EQ(floor.pickup_blocked[0], 0);
    floor.CheckPosition();
    EXPECT_EQ(asked, 2);

    // Changed: the new item is queued.
    item::ItemPickupHook().Clear();
    item::ItemPickupHook().AddBefore([](item::ItemPickup &pickup) { pickup.item = ITEM_CHEESE; }, 0, "test");
    floor.pickup_blocked[0] = 0;
    floor.CheckPosition();
    EXPECT_EQ(floor.pickup_event[0], ITEM_CHEESE);
    EXPECT_EQ(floor.id[0], -1);

    // A full bag: the game's refusal, no handler asked.
    asked = 0;
    item::ItemPickupHook().AddBefore([&asked](item::ItemPickup &) { asked++; }, 0, "count");
    FillTheBag();
    floor.Set(where, 1, -1, ITEM_BREAD);
    floor.state[0] = RandomItemState::WAITING;
    floor.CheckPosition();
    EXPECT_EQ(asked, 0);
    EXPECT_EQ(floor.pickup_blocked[0], 1);
    EXPECT_EQ(floor.id[0], 1);
}

namespace {

// A party member to use items on, the items loaded with no packs and no QoL pack.
class ItemUseAmountTest : public ItemPickupTest {
protected:
    void SetUp() override {
        ItemPickupTest::SetUp();
        UserStatus->max_hp[0] = 100;
        UserStatus->hp[0] = 10;
        UserStatus->next_hp[0] = 10;
        UserStatus->water_max[0] = 60.0f;
        UserStatus->water_now[0] = 10.0f;
        UserStatus->defense[0] = 10;
        UserStatus->item_pack.num = 20;
    }

    void TearDown() override {
        item::ItemUseAmountHook().Clear();
        ItemPickupTest::TearDown();
    }

    static const ITEM_DATA &Data(int item) { return *GetItemData(item); }

    // Toan's HP, put back at 10 with nothing moving.
    static void Hurt() {
        UserStatus->hp[0] = 10;
        UserStatus->next_hp[0] = 10;
        UserStatus->life_step[0] = 0;
    }

    static int Use(int item) { return ItemUseFunc(UserStatus, item, 0, ITEM_USE_ON_CHARA, nullptr); }

    // An item's row changed for the while, as an item patch would; put back as it goes.
    struct Patched {
        ITEM_DATA &data;
        ITEM_DATA  saved;

        explicit Patched(int item) : data(*GetItemData(item)), saved(data) {}

        ~Patched() { data = saved; }

        Patched(const Patched &) = delete;
        Patched &operator=(const Patched &) = delete;
    };
};

} // namespace

TEST_F(ItemUseAmountTest, TheGameKeepsTheSignAndTheRangeOfAChangedAmount) {
    std::optional<int> to;
    item::ItemUseAmountHook().Add(
        [&to](item::ItemUseAmount &use) {
            if (to) {
                use.amount = *to;
            }
            // Not the output: the game keeps its own.
            use.most = 1;
            use.now = 5000;
        },
        0, "test");
    const auto run = [&to](item::UseEffect effect, int amount, std::optional<int> given, int now = 0, int most = 100, int item = ITEM_BREAD) {
        to = given;
        return item::RunItemUseAmount({.item = item, .effect = effect, .now = now, .most = most, .amount = amount});
    };
    using enum item::UseEffect;
    EXPECT_EQ(run(Heal, 30, std::nullopt), 30) << "unchanged: the game's";
    EXPECT_EQ(run(Heal, 30, 75), 75);
    EXPECT_EQ(run(Heal, 30, -50), 0) << "a heal never does damage";
    EXPECT_EQ(run(Heal, 30, 100000), 9999);
    EXPECT_EQ(run(Water, -20, 5), 0) << "the Banana's water cost never turns into a drink";
    EXPECT_EQ(run(Water, -20, -10, 50), -10) << "a loss made smaller";
    EXPECT_EQ(run(Water, -20, -40, 50), -20) << "never larger";
    EXPECT_EQ(run(MaxHp, 10, 5000), 999);
    EXPECT_EQ(run(MaxWater, 10, 5000, 95), 25) << "up to 120 in all, what the menus draw";
    EXPECT_EQ(run(MaxWater, 10, 5000, 130), 10) << "past 120 already: the game's own amount";
    EXPECT_EQ(run(MaxWater, 10, -3), 0);
    EXPECT_EQ(run(Defense, 5, 500), 99);
    EXPECT_EQ(run(Bag, 5, 500, 95), 5) << "the places left to 100";
    EXPECT_EQ(run(Bag, 5, -5, 95), 0) << "no smaller bag";
    // The bag gains whole rows of 5.
    EXPECT_EQ(run(Bag, 10, 12, 20), 10);
    EXPECT_EQ(run(Bag, 10, 19, 20), 15);
    EXPECT_EQ(run(Bag, 10, 9, 20), 5);
    EXPECT_EQ(run(Bag, 7, 8, 20), 7) << "a patch's own amount stays what it is";
    // A gain's cap is never below the game's own amount: a patched Gourd of 50 used at 90.
    EXPECT_EQ(run(MaxWater, 50, 100, 90), 50);
    EXPECT_EQ(run(MaxWater, 50, 40, 90), 40);
    // A loss (an item patch's) may be made smaller, never larger, nor a gain.
    EXPECT_EQ(run(Heal, -5, -500, 30), -5);
    EXPECT_EQ(run(Heal, -5, -2, 30), -2);
    EXPECT_EQ(run(Heal, -5, 20, 30), 0);
    EXPECT_EQ(run(Bag, -5, -50, 20), -5);
    EXPECT_EQ(run(MaxHp, -5, -500, 100), -5);
    EXPECT_EQ(run(MaxWater, -5, -500, 60), -5);
    EXPECT_EQ(run(Defense, -1, -50, 10), -1);
    // Revival Powder revives with 1 HP to max HP.
    EXPECT_EQ(run(Heal, 50, 0, 0, 100, ITEM_REVIVAL_POWDER), 1);
    EXPECT_EQ(run(Heal, 50, 400, 0, 100, ITEM_REVIVAL_POWDER), 100);
    EXPECT_EQ(run(Heal, 50, 70, 0, 100, ITEM_REVIVAL_POWDER), 70);

    // A failing handler is switched off, and the game's amount stays.
    item::ItemUseAmountHook().Add([](item::ItemUseAmount &) { throw std::runtime_error("broken"); }, -1, "broken");
    EXPECT_EQ(run(Heal, 30, std::nullopt), 30);
    ASSERT_EQ(Problems().size(), 1u);
    EXPECT_TRUE(Problems()[0].message.contains("broken"));
}

TEST_F(ItemUseAmountTest, WithoutHandlersAUseGivesTheGamesAmounts) {
    ASSERT_FALSE(item::ItemUseAmountHook().Active()) << "no handler: the one branch";

    // The menu: Bread's heal, then a water's drink.
    EXPECT_EQ(Use(ITEM_BREAD), 1);
    EXPECT_EQ(UserStatus->next_hp[0], 10 + Data(ITEM_BREAD).vol);
    EXPECT_EQ(Use(ITEM_REGULAR_WATER), 1);
    EXPECT_EQ(UserStatus->water_now[0], std::min(10.0f + static_cast<float>(Data(ITEM_REGULAR_WATER).vol), 60.0f));

    // An item that heals and quenches (none of the game's but the Banana: Bread made to, for the while), used with HP full, gives
    // its heal's amount as water (retail's).
    {
        Patched bread(ITEM_BREAD);
        bread.data.use_flags |= ITEMUSE_DRINK;
        UserStatus->hp[0] = 100;
        UserStatus->next_hp[0] = 100;
        UserStatus->life_step[0] = 0;
        UserStatus->water_now[0] = 10.0f;
        EXPECT_EQ(Use(ITEM_BREAD), 1);
        EXPECT_EQ(UserStatus->water_now[0], std::min(10.0f + static_cast<float>(bread.data.vol), 60.0f));
    }

    // The favourite food: one draw, as retail draws it.
    const ITEM_DATA &doughnut = Data(ITEM_FLUFFY_DOUGHNUT);
    std::srand(41);
    const int draw = std::rand() % std::max<int>(doughnut.vol_range, 1);
    const int after = std::rand();
    std::srand(41);
    EXPECT_EQ(Use(ITEM_FLUFFY_DOUGHNUT), 1);
    EXPECT_EQ(UserStatus->defense[0], 10 + doughnut.vol + draw);
    EXPECT_EQ(GetMenuItemUseVolume(), doughnut.vol + draw);
    EXPECT_EQ(std::rand(), after);

    // Pocket, the Fruit of Eden, the Gourd.
    EXPECT_EQ(Use(ITEM_POCKET), 1);
    EXPECT_EQ(UserStatus->item_pack.num, 20 + Data(ITEM_POCKET).vol);
    Hurt();
    EXPECT_EQ(Use(ITEM_FRUIT_OF_EDEN), 1);
    EXPECT_EQ(UserStatus->max_hp[0], 100 + Data(ITEM_FRUIT_OF_EDEN).vol);
    UserStatus->water_max[0] = 60.0f;
    EXPECT_EQ(Use(ITEM_GOURD), 1);
    EXPECT_EQ(UserStatus->water_max[0], 60.0f + static_cast<float>(Data(ITEM_GOURD).vol));

    // Revival Powder: half max HP.
    UserStatus->hp[0] = 0;
    UserStatus->max_hp[0] = 101;
    EXPECT_EQ(Use(ITEM_REVIVAL_POWDER), 1);
    EXPECT_EQ(UserStatus->hp[0], 50);

    // A quick slot: Bread, then the Banana.
    UserStatus->max_hp[0] = 100;
    Hurt();
    usedActiveItem(UserStatus, ITEM_BREAD);
    EXPECT_EQ(UserStatus->next_hp[0], 10 + Data(ITEM_BREAD).vol);
    Hurt();
    UserStatus->water_now[0] = 30.0f;
    UserStatus->drink_step[0] = 0;
    usedActiveItem(UserStatus, ITEM_MELLOW_BANANA);
    EXPECT_EQ(UserStatus->next_hp[0], 100) << "200 more, up to max HP";
    EXPECT_EQ(UserStatus->drink_next[0], 10);
}

TEST_F(ItemUseAmountTest, HandlersChangeEachAmountOnBothPathsAndSeeWhatItIs) {
    std::vector<std::string> seen;
    item::ItemUseAmountHook().Add(
        [&seen](item::ItemUseAmount &use) {
            seen.push_back(std::format("{} {} {} {} now {} most {} roll {} amount {}", use.item, static_cast<int>(use.source), static_cast<int>(use.effect),
                                       use.character, use.now, use.most, use.roll, use.amount));
            use.amount *= 2;
        },
        0, "double");
    UserStatus->max_hp[0] = 300;
    const int bread = Data(ITEM_BREAD).vol;

    EXPECT_EQ(Use(ITEM_BREAD), 1);
    EXPECT_EQ(UserStatus->next_hp[0], 10 + 2 * bread);
    Hurt();
    usedActiveItem(UserStatus, ITEM_BREAD);
    EXPECT_EQ(UserStatus->next_hp[0], 10 + 2 * bread);
    EXPECT_EQ(seen, (std::vector<std::string>{std::format("{} 0 0 0 now 10 most 300 roll -1 amount {}", static_cast<int>(ITEM_BREAD), bread),
                                              std::format("{} 1 0 0 now 10 most 300 roll -1 amount {}", static_cast<int>(ITEM_BREAD), bread)}));

    // The Banana's water cost doubles too: its sign is the game's.
    seen.clear();
    Hurt();
    UserStatus->drink_step[0] = 0;
    EXPECT_EQ(Use(ITEM_MELLOW_BANANA), 1);
    EXPECT_EQ(UserStatus->next_hp[0], 300) << "400 more, up to max HP";
    EXPECT_EQ(UserStatus->drink_next[0], 0) << "10 less 40, no lower than 0";
    ASSERT_EQ(seen.size(), 2u);
    EXPECT_TRUE(seen[1].ends_with("now 10 most 60 roll -1 amount -20")) << seen[1];

    // Pocket: the bag gains no more than the places left to 100.
    UserStatus->item_pack.num = 90;
    EXPECT_EQ(Use(ITEM_POCKET), 1);
    EXPECT_EQ(UserStatus->item_pack.num, std::min(90 + 2 * Data(ITEM_POCKET).vol, 100));
}

TEST_F(ItemUseAmountTest, TheFavouriteFoodsDrawStaysWhereItIs) {
    std::optional<int> roll;
    item::ItemUseAmountHook().Add(
        [&roll](item::ItemUseAmount &use) {
            roll = use.roll;
            use.amount = 3;
        },
        0, "three");
    const ITEM_DATA &doughnut = Data(ITEM_FLUFFY_DOUGHNUT);
    std::srand(41);
    const int draw = std::rand() % std::max<int>(doughnut.vol_range, 1);
    const int after = std::rand();
    std::srand(41);
    EXPECT_EQ(Use(ITEM_FLUFFY_DOUGHNUT), 1);
    EXPECT_EQ(roll, draw);
    EXPECT_EQ(UserStatus->defense[0], 13);
    EXPECT_EQ(GetMenuItemUseVolume(), 3) << "the menu's message follows the amount";
    EXPECT_EQ(std::rand(), after) << "the game's random numbers run on as retail's";

    // Another's favourite food does nothing for Toan, and never reaches the hook.
    roll.reset();
    EXPECT_EQ(Use(ITEM_FLUFFY_DOUGHNUT + 1), 0);
    EXPECT_FALSE(roll.has_value());
}

TEST_F(ItemUseAmountTest, RevivalPowderRevivesWithAtLeastOneHp) {
    item::ItemUseAmountHook().Add([](item::ItemUseAmount &use) { use.amount = 0; }, 0, "none");
    UserStatus->hp[0] = 0;
    UserStatus->ailments[0] = AILMENT_KNOCKED_OUT;
    EXPECT_EQ(Use(ITEM_REVIVAL_POWDER), 1);
    EXPECT_EQ(UserStatus->hp[0], 1);
    EXPECT_EQ(UserStatus->ailments[0], 0);
}

TEST_F(ItemUseAmountTest, AHealAndDrinkItemDrinksItsSecondAmountUnlessHpIsFullOrNone) {
    // None of the game's items heals and quenches but the Banana: Bread made to.
    Patched bread(ITEM_BREAD);
    bread.data.use_flags |= ITEMUSE_DRINK;
    bread.data.vol_range = 7;
    UserStatus->water_max[0] = 600.0f;

    // No handler, HP not full: the heal, then the second amount as water.
    EXPECT_EQ(Use(ITEM_BREAD), 1);
    EXPECT_EQ(UserStatus->next_hp[0], std::min(10 + bread.data.vol, 100));
    EXPECT_EQ(UserStatus->water_now[0], 17.0f);

    // No handler, HP none (knocked out): no heal, and the first amount as water.
    UserStatus->hp[0] = 0;
    UserStatus->next_hp[0] = 0;
    UserStatus->life_step[0] = 0;
    UserStatus->ailments[0] = AILMENT_KNOCKED_OUT;
    UserStatus->water_now[0] = 10.0f;
    EXPECT_EQ(Use(ITEM_BREAD), 1);
    EXPECT_EQ(UserStatus->hp[0], 0);
    EXPECT_EQ(UserStatus->next_hp[0], 0);
    EXPECT_EQ(UserStatus->water_now[0], 10.0f + static_cast<float>(bread.data.vol));
    UserStatus->ailments[0] = 0;

    // A quick slot drinks its second amount, as a handler sees it.
    std::vector<int> waters;
    item::ItemUseAmountHook().Add(
        [&waters](item::ItemUseAmount &use) {
            if (use.effect == item::UseEffect::Water) {
                waters.push_back(use.amount);
                use.amount += 3;
            }
        },
        0, "water");
    Hurt();
    UserStatus->water_now[0] = 10.0f;
    UserStatus->drink_step[0] = 0;
    usedActiveItem(UserStatus, ITEM_BREAD);
    EXPECT_EQ(UserStatus->drink_next[0], 20);

    // A plain water from a quick slot: its own amount.
    UserStatus->water_now[0] = 10.0f;
    UserStatus->drink_step[0] = 0;
    usedActiveItem(UserStatus, ITEM_REGULAR_WATER);
    EXPECT_EQ(UserStatus->drink_next[0], 10 + Data(ITEM_REGULAR_WATER).vol + 3);
    EXPECT_EQ(waters, (std::vector<int>{7, Data(ITEM_REGULAR_WATER).vol}));
}

TEST_F(ItemUseAmountTest, AQuickSlotsNowIsWhereAMovingGaugeIsHeaded) {
    std::vector<int> nows;
    item::ItemUseAmountHook().Add([&nows](item::ItemUseAmount &use) { nows.push_back(use.now); }, 0, "now");
    UserStatus->hp[0] = 10;
    UserStatus->next_hp[0] = 40;
    UserStatus->life_step[0] = 1;
    UserStatus->water_now[0] = 10.0f;
    UserStatus->drink_next[0] = 25;
    UserStatus->drink_step[0] = 1;
    usedActiveItem(UserStatus, ITEM_MELLOW_BANANA);
    EXPECT_EQ(nows, (std::vector<int>{40, 25}));
}

TEST_F(ItemUseAmountTest, TheGourdAndTheFruitKeepTheirCapsWhateverAHandlerGives) {
    item::ItemUseAmountHook().Add([](item::ItemUseAmount &use) { use.amount = 500; }, 0, "five hundred");
    EXPECT_EQ(Use(ITEM_GOURD), 1);
    EXPECT_EQ(UserStatus->water_max[0], 120.0f) << "what the menus draw";
    EXPECT_EQ(Use(ITEM_FRUIT_OF_EDEN), 1);
    EXPECT_EQ(UserStatus->max_hp[0], 170) << "Toan's limit";
}

TEST_F(ItemUseAmountTest, ARuleNeverDeepensALoss) {
    // A patch's Pocket and Fruit of Eden that take away, and a handler that would take far more: the game's loss, no more.
    Patched pocket(ITEM_POCKET);
    pocket.data.vol = -3;
    Patched fruit(ITEM_FRUIT_OF_EDEN);
    fruit.data.vol = -5;
    item::ItemUseAmountHook().Add([](item::ItemUseAmount &use) { use.amount *= 100; }, 0, "hundredfold");
    EXPECT_EQ(Use(ITEM_POCKET), 1);
    EXPECT_EQ(UserStatus->item_pack.num, 17);
    EXPECT_EQ(Use(ITEM_FRUIT_OF_EDEN), 1);
    EXPECT_EQ(UserStatus->max_hp[0], 95);
    EXPECT_EQ(UserStatus->hp[0], 95);
}

namespace {

// The party member of ItemUseAmountTest, with the menu's mode, the quick slots, the board and the weapon in hand put back as they
// were.
class ItemUseTest : public ItemUseAmountTest {
protected:
    int             saved_mode = 0;
    CActiveItemPack saved_active{};
    PERSONAL_BOARD *saved_board = nullptr;
    CUserStatus    *saved_board_status = nullptr;
    CTexture       *saved_board_picture = nullptr;
    WEAPON_HAVE    *saved_weapon = nullptr;

    void SetUp() override {
        ItemUseAmountTest::SetUp();
        saved_mode = BtlMenuMode;
        saved_active = activeItem;
        saved_board = PerBoardPt;
        saved_board_status = PerBoardStatusPt;
        saved_board_picture = PerBoardTex;
        saved_weapon = NowWeaponHave;
        BtlMenuMode = BATTLE_MENU_MODE_DUNGEON;
    }

    void TearDown() override {
        item::ItemUseHook().Clear();
        // Forgets a use kept for an after half no test reached.
        item::MenuItemUsed();
        item::QuickUseGoesAhead(item::UseAction::Use);
        BtlMenuMode = saved_mode;
        activeItem = saved_active;
        PerBoardPt = saved_board;
        PerBoardStatusPt = saved_board_status;
        PerBoardTex = saved_board_picture;
        NowWeaponHave = saved_weapon;
        ItemUseAmountTest::TearDown();
    }

    // Three custom items for the use's branches: one that heals and quenches, a thrown one that ails, one that cures and gives
    // stamina. Loaded with the game's.
    void LoadCustomItems() const {
        const auto write = [this](const std::string &id, int kind_flags, int use_flags) {
            const nlohmann::json item = {
                {"schema_version", 2                                                           },
                {"kind",           "item"                                                      },
                {"id",             "test:" + id                                                },
                {"text",           {{"en_gb", {{"name", id}, {"description", "A test item."}}}}},
                {"kind_flags",     kind_flags                                                  },
                {"use_flags",      use_flags                                                   },
                {"vol",            30                                                          },
                {"vol_range",      10                                                          }
            };
            const fs::path file = directory / "datapacks/test/gameplay/items/custom" / ("test." + id + ".json");
            fs::create_directories(file.parent_path());
            std::ofstream(file) << item.dump();
        };
        write("tonic", ITEMKINDF_CONSUMABLE, ITEMUSE_HEAL_HP | ITEMUSE_DRINK);
        write("hex", ITEMKINDF_USABLE | ITEMKINDF_THROWN, 0x100 | 0x200 | 0x400 | 0x800);
        write("salve", ITEMKINDF_USABLE, ITEMUSE_STATUS | 0x1000 | 0x3C000);
        std::ofstream(directory / "datapacks/datapacks.json") << R"({ "schema_version": 1, "load_order": ["test"] })";
        datapacks::Load(directory / "data", {});
        item::Load();
    }

    // A weapon as the save holds it: worn (durability 1) or whole, at a level and an ABS.
    static WEAPON_HAVE Weapon(int item, bool worn, int level = 1, bool abs_full = false) {
        WEAPON_HAVE weapon{};
        WepDataListToHaveCopy(item, &weapon);
        weapon.level = static_cast<s16>(level);
        weapon.durability_f = worn ? 1.0f : static_cast<float>(weapon.durability);
        weapon.experience = static_cast<s16>(abs_full ? GetWeaponMaxExp(&weapon) : 0);
        return weapon;
    }
};

} // namespace

TEST_F(ItemUseTest, WouldUseAnswersAsItemUseFuncForEveryItemInEveryState) {
    LoadCustomItems();
    // No tags loaded: item::KindIs reads the rows' kind flags, as the patched rows below need to reach the eaten and thrown
    // branches (with the trait tags loaded it reads those instead).
    tags::Clear();
    ASSERT_EQ(tags::ItemNumbers("vanilla:trait/consumable"), nullptr);
    ASSERT_EQ(tags::ItemNumbers("vanilla:trait/throwable"), nullptr);

    // An item, with its row's kind and use flags changed for the while as an items patch would, or as it is.
    struct Variant {
        int                item;
        std::optional<s16> kind_flags;
        u32                use_flags = 0;
    };

    std::vector<Variant> variants;
    std::vector<int>     retail;
    for (int item = 0; item < ITEM_WEAPON_START; item++) {
        if (GetItemData(item) != nullptr) {
            retail.push_back(item);
        }
    }
    // Every row as it is, and with every flag a branch tests, so each branch runs after every other.
    constexpr s16 kEveryKind = ITEMKINDF_USABLE | ITEMKINDF_THROWN | ITEMKINDF_CONSUMABLE | ITEMKINDF_RANDOM;
    constexpr u32 kEveryUse = ITEMUSE_STATUS | ITEMUSE_HEAL_HP | ITEMUSE_DRINK | 0x100 | 0x200 | 0x400 | 0x800 | 0x1000 | 0x4000 | 0x8000 | 0x10000 | 0x20000;
    for (const int item : retail) {
        variants.push_back({.item = item});
        variants.push_back({.item = item, .kind_flags = kEveryKind, .use_flags = kEveryUse});
    }

    // The items the game names, each with one branch's flags at a time, and branches that follow one another.
    struct Flags {
        s16 kind;
        u32 use;
    };

    constexpr std::array<Flags, 14> kOneAtATime = {
        {{ITEMKINDF_CONSUMABLE, ITEMUSE_HEAL_HP | ITEMUSE_DRINK},
         {ITEMKINDF_CONSUMABLE | ITEMKINDF_RANDOM, ITEMUSE_HEAL_HP | ITEMUSE_STATUS},
         {ITEMKINDF_USABLE | ITEMKINDF_CONSUMABLE, ITEMUSE_HEAL_HP | ITEMUSE_STATUS},
         {ITEMKINDF_USABLE, 0x4000},
         {ITEMKINDF_USABLE, 0x8000},
         {ITEMKINDF_USABLE, 0x10000},
         {ITEMKINDF_USABLE, 0x20000},
         {ITEMKINDF_USABLE, 0x1000},
         {ITEMKINDF_USABLE | ITEMKINDF_THROWN, 0x100},
         {ITEMKINDF_USABLE | ITEMKINDF_THROWN, 0x200},
         {ITEMKINDF_USABLE | ITEMKINDF_THROWN, 0x400},
         {ITEMKINDF_USABLE | ITEMKINDF_THROWN, 0x800},
         {ITEMKINDF_USABLE | ITEMKINDF_THROWN, 0x4000 | 0x100},
         {ITEMKINDF_USABLE | ITEMKINDF_THROWN, 0x1000 | 0x200}}
    };
    for (const int item : std::to_array<int>({ITEM_BREAD, ITEM_MELLOW_BANANA, ITEM_FLUFFY_DOUGHNUT, ITEM_FLUFFY_DOUGHNUT + 4, ITEM_POCKET, ITEM_FRUIT_OF_EDEN,
                                              ITEM_GOURD, ITEM_REVIVAL_POWDER, ITEM_MIGHTY_HEALING, ITEM_REPAIR_POWDER, ITEM_POWERUP_POWDER})) {
        for (const Flags &flags : kOneAtATime) {
            variants.push_back({.item = item, .kind_flags = flags.kind, .use_flags = flags.use});
        }
    }
    std::vector<int> customs;
    for (const char *id : {"test:tonic", "test:hex", "test:salve"}) {
        const item::Def *def = item::Find(id);
        ASSERT_NE(def, nullptr) << id;
        customs.push_back(def->number);
        variants.push_back({.item = def->number});
    }
    // An attachment and a weapon: no item row.
    variants.push_back({.item = ITEM_ATTACH_START});
    variants.push_back({.item = ITEM_WEAPON_DAGGER});
    // A save's placeholder for an item whose pack is gone: a row of nothing, used by no branch.
    const int orphan = item::OrphanNumber("test:gone");
    ASSERT_GE(orphan, 0);
    variants.push_back({.item = orphan});

    constexpr std::array<int, 6> kLimit = {170, 140, 170, 140, 180, 160}; // the Fruit of Eden's, by character

    // HP: knocked out, none without the mark, the mark with HP, half, full.
    struct Life {
        bool knocked_out;
        int  half; // 0 none, 1 half, 2 full
    };

    constexpr std::array<Life, 5> kLives = {
        {{true, 0}, {false, 0}, {true, 1}, {false, 1}, {false, 2}}
    };
    // Water, now and most: low, high but below the menu's 2 to spare, at it, full, and the Gourd's 90 and 91.
    constexpr std::array<std::array<float, 2>, 6> kWaters = {
        {{10.0f, 60.0f}, {57.0f, 60.0f}, {58.0f, 60.0f}, {60.0f, 60.0f}, {10.0f, 90.0f}, {10.0f, 91.0f}}
    };
    constexpr std::array<int, 12> kAilments = {0,
                                               AILMENT_FREEZE,
                                               AILMENT_POISON,
                                               AILMENT_CURSE,
                                               AILMENT_GOO,
                                               AILMENT_STAMINA,
                                               AILMENT_FREEZE | AILMENT_STAMINA,
                                               AILMENT_STAMINA | AILMENT_POISON,
                                               AILMENT_POISON | AILMENT_GOO,
                                               AILMENT_POISON | AILMENT_CURSE,
                                               AILMENT_CURSE | AILMENT_GOO,
                                               AILMENT_FREEZE | AILMENT_POISON | AILMENT_CURSE | AILMENT_GOO | AILMENT_STAMINA};

    std::vector<std::string> wrong;
    long                     cases = 0;
    std::array<long, 3>      answers{};
    std::set<int>            used;
    u32                      reached = 0;
    const auto               check = [&](const Variant &variant, int chara, int target, const WEAPON_HAVE *held, const std::string &state) {
        ITEM_DATA      *row = variant.kind_flags ? GetItemData(variant.item) : nullptr;
        const ITEM_DATA saved = row != nullptr ? *row : ITEM_DATA{};
        if (row != nullptr) {
            row->kind_flags = *variant.kind_flags;
            row->use_flags = variant.use_flags;
        }
        // ItemUseFunc changes the weapon it's given: a fresh copy for both.
        WEAPON_HAVE  copy = held != nullptr ? *held : WEAPON_HAVE{};
        WEAPON_HAVE *weapon = held != nullptr ? &copy : nullptr;
        const int    would = WouldUse(*UserStatus, variant.item, chara, target, weapon, BtlMenuMode, &reached);
        const int    did = ItemUseFunc(UserStatus, variant.item, chara, target, weapon);
        if (row != nullptr) {
            *row = saved;
        }
        cases++;
        if (did >= 0 && did < static_cast<int>(answers.size())) {
            answers[static_cast<std::size_t>(did)]++;
        }
        if (did != 0) {
            used.insert(variant.item);
        }
        if (would != did) {
            wrong.push_back(std::format("item {} (flags {:#x} {:#x}) chara {} target {} mode {} {}: WouldUse {}, ItemUseFunc {}", variant.item,
                                        variant.kind_flags.value_or(-1), variant.use_flags, chara, target, BtlMenuMode, state, would, did));
        }
    };
    // Each use starts from the state given: ItemUseFunc changes what it uses.
    const auto set = [](int chara, int hp, int max_hp, std::array<float, 2> water, int ailments, int bag) {
        UserStatus->hp[chara] = static_cast<s16>(hp);
        UserStatus->next_hp[chara] = static_cast<s16>(hp);
        UserStatus->life_step[chara] = 0;
        UserStatus->max_hp[chara] = static_cast<s16>(max_hp);
        UserStatus->water_now[chara] = water[0];
        UserStatus->water_max[chara] = water[1];
        UserStatus->drink_step[chara] = 0;
        UserStatus->ailments[chara] = ailments;
        UserStatus->defense[chara] = 10;
        UserStatus->item_pack.num = static_cast<s16>(bag);
    };

    for (const int mode : {BATTLE_MENU_MODE_DUNGEON, BATTLE_MENU_MODE_TOWN}) {
        BtlMenuMode = mode;
        for (int chara = 0; chara < 6; chara++) {
            // ItemUseFunc says each item it's given on stdout: kept a character at a time, and dropped.
            testing::internal::CaptureStdout();
            // On the character: max HP below the Fruit's limit with the bag at 95, and at it with the bag at 96.
            for (const bool at_limit : {false, true}) {
                const int max_hp = at_limit ? kLimit[static_cast<std::size_t>(chara)] : 100;
                for (const Life &life : kLives) {
                    const int hp = life.half * max_hp / 2;
                    for (const std::array<float, 2> &water : kWaters) {
                        for (const int ailments : kAilments) {
                            const int         condition = ailments | (life.knocked_out ? AILMENT_KNOCKED_OUT : 0);
                            const std::string state =
                                std::format("hp {}/{} water {}/{} ailments {:#x} bag {}", hp, max_hp, water[0], water[1], condition, at_limit ? 96 : 95);
                            for (const Variant &variant : variants) {
                                set(chara, hp, max_hp, water, condition, at_limit ? 96 : 95);
                                check(variant, chara, ITEM_USE_ON_CHARA, nullptr, state);
                            }
                        }
                    }
                }
            }
            // On a weapon, equipped or on the board: none, whole, worn, the broken starting weapon worn and whole, the whole
            // starting weapon worn, the Serpent Sword sealed, level 99, ABS full.
            const int                      broken = GetDefaultWeaponNo(chara);
            const std::vector<WEAPON_HAVE> weapons = {Weapon(ITEM_WEAPON_DAGGER, false),
                                                      Weapon(ITEM_WEAPON_DAGGER, true),
                                                      Weapon(broken, true),
                                                      Weapon(broken, false),
                                                      Weapon(broken + 1, true),
                                                      Weapon(ITEM_WEAPON_SERPENT_SWORD, true),
                                                      Weapon(ITEM_WEAPON_DAGGER, true, 99),
                                                      Weapon(ITEM_WEAPON_DAGGER, true, 1, true)};
            for (const int target : {ITEM_USE_ON_EQUIP_WEAPON, ITEM_USE_ON_BOARD_WEAPON}) {
                for (const Variant &variant : variants) {
                    set(chara, 50, 100, {10.0f, 60.0f}, 0, 20);
                    check(variant, chara, target, nullptr, "no weapon");
                    for (std::size_t index = 0; index < weapons.size(); index++) {
                        set(chara, 50, 100, {10.0f, 60.0f}, 0, 20);
                        check(variant, chara, target, &weapons[index], std::format("weapon {}", index));
                    }
                }
            }
            testing::internal::GetCapturedStdout();
        }
    }

    EXPECT_TRUE(wrong.empty()) << wrong.size() << " of " << cases << " differ, the first: " << wrong.front();
    std::println("WouldUse answered as ItemUseFunc in {} uses of {} items and patched rows: {} refused, {} used, {} repairs", cases, variants.size(), answers[0],
                 answers[1], answers[2]);
    EXPECT_GT(answers[1], 0);
    EXPECT_GT(answers[2], 0);
    // Every branch of WouldUse answered somewhere in the grid: a branch it never reaches would be a copy nothing checks.
    EXPECT_EQ(reached, static_cast<u32>(WOULD_USE_ALL)) << std::format("branches never reached: {:#x}", WOULD_USE_ALL & ~reached);
    for (const int custom : customs) {
        EXPECT_TRUE(used.contains(custom)) << custom << " was never used: the grid misses its branches";
    }
    EXPECT_FALSE(used.contains(orphan));
}

TEST_F(ItemUseTest, TheMenuAsksOnlyForAUseTheGameWouldMakeAndACancelChangesNothing) {
    std::vector<std::string> heard;
    bool                     cancel = true;
    item::ItemUseHook().AddBefore(
        [&](item::ItemUse &use) {
            heard.push_back(std::format("before {} {} {} {} weapon {} dungeon {}", use.item, static_cast<int>(use.source), static_cast<int>(use.action), use.character,
                                        use.weapon, use.dungeon));
            use.cancelled = cancel;
        },
        0, "test");
    item::ItemUseHook().AddAfter([&](const item::ItemUse &use) { heard.push_back(std::format("after {}", use.item)); }, 0, "after");
    item::ItemUseHook().AddCancelled([&](const item::ItemUse &use) { heard.push_back(std::format("cancelled {}", use.item)); }, 0, "cancelled");

    // Cancelled: nothing used, nothing heard after.
    const int bread = ITEM_BREAD;
    EXPECT_EQ(ItemUseHooked(UserStatus, ITEM_BREAD, 0, ITEM_USE_ON_CHARA, nullptr), 0);
    EXPECT_EQ(UserStatus->next_hp[0], 10);
    item::MenuItemUsed();
    EXPECT_EQ(heard, (std::vector<std::string>{std::format("before {} 0 0 0 weapon -1 dungeon true", bread), std::format("cancelled {}", bread)}));

    // A favourite food cancelled draws nothing.
    heard.clear();
    std::srand(41);
    const int next = std::rand();
    std::srand(41);
    EXPECT_EQ(ItemUseHooked(UserStatus, ITEM_FLUFFY_DOUGHNUT, 0, ITEM_USE_ON_CHARA, nullptr), 0);
    EXPECT_EQ(std::rand(), next);
    EXPECT_EQ(UserStatus->defense[0], 10);

    // A use the game refuses (HP full) is never asked: ItemUseFunc refuses it as before.
    heard.clear();
    UserStatus->hp[0] = 100;
    EXPECT_EQ(ItemUseHooked(UserStatus, ITEM_BREAD, 0, ITEM_USE_ON_CHARA, nullptr), 0);
    EXPECT_TRUE(heard.empty());
    Hurt();

    // Going ahead: used, and the after half comes once, as the menu spends the item.
    heard.clear();
    cancel = false;
    BtlMenuMode = BATTLE_MENU_MODE_TOWN;
    EXPECT_EQ(ItemUseHooked(UserStatus, ITEM_BREAD, 0, ITEM_USE_ON_CHARA, nullptr), 1);
    EXPECT_EQ(UserStatus->next_hp[0], 10 + Data(ITEM_BREAD).vol);
    EXPECT_EQ(heard.size(), 1u) << "no after half until the item is spent";
    item::MenuItemUsed();
    item::MenuItemUsed();
    EXPECT_EQ(heard, (std::vector<std::string>{std::format("before {} 0 0 0 weapon -1 dungeon false", bread), std::format("after {}", bread)}));

    // Repair Powder on the broken starting weapon: a repair, of the weapon as it was before.
    heard.clear();
    const int   broken = GetDefaultWeaponNo(0);
    WEAPON_HAVE weapon = Weapon(broken, true);
    EXPECT_EQ(ItemUseHooked(UserStatus, ITEM_REPAIR_POWDER, 0, ITEM_USE_ON_BOARD_WEAPON, &weapon), 2);
    EXPECT_EQ(weapon.item_no, broken + 1);
    item::MenuItemUsed();
    EXPECT_EQ(heard, (std::vector<std::string>{std::format("before {} 0 3 0 weapon {} dungeon false", static_cast<int>(ITEM_REPAIR_POWDER), broken),
                                               std::format("after {}", static_cast<int>(ITEM_REPAIR_POWDER))}));

    // Powerup Powder on a weapon: a level-up.
    heard.clear();
    WEAPON_HAVE dagger = Weapon(ITEM_WEAPON_DAGGER, false);
    EXPECT_EQ(ItemUseHooked(UserStatus, ITEM_POWERUP_POWDER, 0, ITEM_USE_ON_EQUIP_WEAPON, &dagger), 1);
    EXPECT_EQ(dagger.level, 2);
    ASSERT_FALSE(heard.empty());
    EXPECT_EQ(heard[0], std::format("before {} 0 5 0 weapon {} dungeon false", static_cast<int>(ITEM_POWERUP_POWDER), static_cast<int>(ITEM_WEAPON_DAGGER)));
}

TEST_F(ItemUseTest, WithoutHandlersTheMenuUsesAsTheGameDoes) {
    ASSERT_FALSE(item::ItemUseHook().Active()) << "no handler: the one branch";
    const ITEM_DATA &doughnut = Data(ITEM_FLUFFY_DOUGHNUT);
    std::srand(41);
    const int draw = std::rand() % std::max<int>(doughnut.vol_range, 1);
    const int after = std::rand();
    std::srand(41);
    EXPECT_EQ(ItemUseHooked(UserStatus, ITEM_FLUFFY_DOUGHNUT, 0, ITEM_USE_ON_CHARA, nullptr), 1);
    EXPECT_EQ(UserStatus->defense[0], 10 + doughnut.vol + draw);
    EXPECT_EQ(std::rand(), after);
    EXPECT_EQ(ItemUseHooked(UserStatus, ITEM_BREAD, 0, ITEM_USE_ON_CHARA, nullptr), 1);
    EXPECT_EQ(UserStatus->next_hp[0], 10 + Data(ITEM_BREAD).vol);
    EXPECT_TRUE(item::MenuUseGoesAhead(ITEM_BREAD, item::UseAction::Use, 0, -1, true));
    EXPECT_TRUE(item::QuickUseGoesAhead(item::UseAction::Eat));
}

TEST_F(ItemUseTest, GoesAheadUnlessTheLastWordCancels) {
    hooks::Event<item::ItemUse> &hook = item::ItemUseHook();
    std::vector<std::string>     heard;
    hook.AddBefore(
        [&](item::ItemUse &use) {
            heard.push_back("first");
            use.cancelled = true;
            // Not outputs: the game keeps its own.
            use.item = ITEM_CHEESE;
            use.character = 5;
        },
        5, "first");
    hook.AddBefore([](item::ItemUse &) { throw std::runtime_error("broken"); }, 3, "broken");
    hook.AddAfter([&](const item::ItemUse &use) { heard.push_back(std::format("after {} {}", use.item, use.character)); }, 0, "after");
    hook.AddCancelled([&](const item::ItemUse &use) { heard.push_back(std::format("cancelled {} {}", use.item, use.character)); }, 0, "cancelled");

    item::ItemUse use{.item = ITEM_BREAD, .character = 1};
    EXPECT_FALSE(item::ItemUseGoesAhead(use));
    EXPECT_TRUE(use.cancelled);
    EXPECT_EQ(heard, (std::vector<std::string>{"first", std::format("cancelled {} 1", static_cast<int>(ITEM_BREAD))}));
    ASSERT_EQ(Problems().size(), 1u) << "the broken handler is switched off and reported";

    // A later handler undoes the cancel: the last word wins.
    heard.clear();
    hook.AddBefore([](item::ItemUse &use) { use.cancelled = false; }, 1, "undo");
    EXPECT_TRUE(item::ItemUseGoesAhead(use));
    EXPECT_FALSE(use.cancelled);
    EXPECT_EQ(use.item, ITEM_BREAD);
    item::ItemWasUsed(use);
    EXPECT_EQ(heard, (std::vector<std::string>{"first", std::format("after {} 1", static_cast<int>(ITEM_BREAD))}));
}

TEST_F(ItemUseTest, AQuickSlotsAfterHalfIsItsOwnPresssOnce) {
    std::vector<std::string> heard;
    bool                     cancel = false;
    item::ItemUseHook().AddBefore(
        [&](item::ItemUse &use) {
            heard.push_back(std::format("before {} {} {} {} dungeon {} weapon {}", use.item, static_cast<int>(use.source), static_cast<int>(use.action), use.character,
                                        use.dungeon, use.weapon));
            use.cancelled = cancel;
        },
        0, "test");
    item::ItemUseHook().AddAfter(
        [&](const item::ItemUse &use) { heard.push_back(std::format("after {} {} weapon {}", use.item, static_cast<int>(use.action), use.weapon)); }, 0, "after");
    UserStatus->cur_chara = 0;
    activeItem.now = 1;
    activeItem.item[1] = ITEM_BREAD;

    // Eaten: the after half as the item is spent, once.
    EXPECT_TRUE(item::QuickUseGoesAhead(item::UseAction::Eat));
    item::QuickItemUsed(item::UseAction::Eat, ITEM_BREAD);
    item::QuickItemUsed(item::UseAction::Eat, ITEM_BREAD);
    const int bread = ITEM_BREAD;
    EXPECT_EQ(heard, (std::vector<std::string>{std::format("before {} 1 1 0 dungeon true weapon -1", bread), std::format("after {} 1 weapon -1", bread)}));

    // A throw a hit interrupts is never spent: the next press forgets it, and its spend is the drink's alone.
    heard.clear();
    activeItem.item[1] = ITEM_BOMB;
    EXPECT_TRUE(item::QuickUseGoesAhead(item::UseAction::Throw));
    activeItem.item[1] = ITEM_REGULAR_WATER;
    EXPECT_TRUE(item::QuickUseGoesAhead(item::UseAction::Drink));
    item::QuickItemUsed(item::UseAction::Throw, ITEM_BOMB);
    EXPECT_EQ(heard.size(), 2u) << "no after half for the throw";
    item::QuickItemUsed(item::UseAction::Drink, ITEM_REGULAR_WATER);
    ASSERT_EQ(heard.size(), 3u);
    EXPECT_EQ(heard[2], std::format("after {} 2 weapon -1", static_cast<int>(ITEM_REGULAR_WATER)));

    // A repair (a pack's item patch lets Repair Powder into a slot) is of the weapon equipped, as it was before it was mended: the
    // broken starting weapon, which the repair makes the whole one.
    heard.clear();
    WEAPON_HAVE in_hand{};
    NowWeaponHave = &in_hand;
    const int broken = GetDefaultWeaponNo(0);
    UserStatus->equipped_weapon_slot[0] = 0;
    UserStatus->chara_weapons[0][0] = Weapon(broken, true);
    activeItem.item[1] = ITEM_REPAIR_POWDER;
    EXPECT_TRUE(item::QuickUseGoesAhead(item::UseAction::Repair));
    RepairEquippedWeapon(UserStatus);
    EXPECT_EQ(UserStatus->chara_weapons[0][0].item_no, broken + 1);
    item::QuickItemUsed(item::UseAction::Repair, ITEM_REPAIR_POWDER);
    const int powder = ITEM_REPAIR_POWDER;
    EXPECT_EQ(heard, (std::vector<std::string>{std::format("before {} 1 3 0 dungeon true weapon {}", powder, broken), std::format("after {} 3 weapon {}", powder, broken)}));

    // Cancelled: false, and no after half.
    heard.clear();
    cancel = true;
    EXPECT_FALSE(item::QuickUseGoesAhead(item::UseAction::Drink));
    item::QuickItemUsed(item::UseAction::Drink, ITEM_REGULAR_WATER);
    EXPECT_EQ(heard.size(), 1u);
}

TEST_F(ItemUseTest, ACancelledRepairOnTheBoardIsRefusedAndTheWeaponStaysWorn) {
    CTexture picture{};
    picture.block = -1;
    PerBoardTex = &picture;

    // The item menu's own board: the menu's mode says where it is (a shop's is a town's).
    struct Kept {
        PERSONAL_BOARD board = ItemMenuMode.board;

        Kept() = default;

        ~Kept() { ItemMenuMode.board = board; }

        Kept(const Kept &) = delete;
        Kept &operator=(const Kept &) = delete;
    } kept;

    InitPersonalBoardMode(UserStatus, &ItemMenuMode.board, PERSONAL_BOARD_ITEM, BOARD_PAGE_WEAPON);
    UserStatus->chara_weapons[0][0] = Weapon(ITEM_WEAPON_DAGGER, true);

    std::vector<std::string> heard;
    bool                     cancel = true;
    item::ItemUseHook().AddBefore(
        [&](item::ItemUse &use) {
            heard.push_back(std::format("before {} {} weapon {} dungeon {}", use.item, static_cast<int>(use.action), use.weapon, use.dungeon));
            use.cancelled = cancel;
        },
        0, "test");
    item::ItemUseHook().AddAfter([&](const item::ItemUse &use) { heard.push_back(std::format("after {}", use.item)); }, 0, "after");

    IHAVEITEM held{};
    InitHaveData(&held);
    held.item_no = ITEM_REPAIR_POWDER;
    EXPECT_EQ(PersonalBoardWeaponPush(&held, 0), 0) << "refused, as a whole weapon";
    EXPECT_EQ(held.item_no, ITEM_REPAIR_POWDER) << "still in hand";
    EXPECT_EQ(UserStatus->chara_weapons[0][0].durability_f, 1.0f);

    cancel = false;
    EXPECT_EQ(PersonalBoardWeaponPush(&held, 0), 2);
    EXPECT_EQ(held.item_no, -1) << "spent";
    EXPECT_EQ(UserStatus->chara_weapons[0][0].durability_f, static_cast<float>(UserStatus->chara_weapons[0][0].durability));
    const int powder = ITEM_REPAIR_POWDER;
    const int dagger = ITEM_WEAPON_DAGGER;
    EXPECT_EQ(heard, (std::vector<std::string>{std::format("before {} 3 weapon {} dungeon true", powder, dagger),
                                               std::format("before {} 3 weapon {} dungeon true", powder, dagger), std::format("after {}", powder)}));
}

} // namespace dc::test
