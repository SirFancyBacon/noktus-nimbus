// nlohmann/json before the game headers, whose one-letter macros it cannot stand.
#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "character.hpp"
#include "dngstatusdata.hpp"
#include "dun/gameloop.hpp"
#include "item/framework.hpp"
#include "item/hooks.hpp"
#include "item/host.hpp"
#include "itemdata.hpp"
#include "menu_save.hpp"
#include "platform/datapacks.hpp"
#include "platform/mod_report.hpp"
#include "randomitem.hpp"
#include "savedata.hpp"
#include "tests/platform_fixture.hpp"
#include "userstatus.hpp"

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

} // namespace dc::test
