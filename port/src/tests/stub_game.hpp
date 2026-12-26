#pragma once

#include <algorithm>
#include <array>
#include <map>
#include <string>

#include "quest/framework.hpp"

namespace dc::test {

// A game for tests whose documents' conditions and scripts' calls ask it (quest::SetGame): the items carried (and given and taken while the
// bag has room), the money, the flags and numbers, the party's size and lives, and the dungeon and floor the player is in answer; the rest
// says no.
class StubGame final : public quest::IGame {
public:
    std::map<int, int> items;
    int                party = 1;
    int                dungeon = -1; /**< The dungeon the player is in; -1 none. */
    int                floor = -1;   /**< Its floor, counted from 1; -1 none. */
    // What scripts' calls read and change (script_calls_test.cpp).
    bool                       in_play = true;
    bool                       free_play = true;
    int                        active = 0;
    std::array<quest::Life, 6> lives{};
    int                        money = 0;
    std::map<int, bool>        game_flags;
    std::map<int, int>         game_numbers;
    std::map<int, bool>        map_flags;    // by map * kMapFlags + flag
    int                        bag_room = 0; // items GiveItem may still put in

    [[nodiscard]] bool InPlay() const override { return in_play; }

    [[nodiscard]] bool FreePlay() const override { return in_play && free_play; }

    [[nodiscard]] int ActiveCharacter() const override { return active; }

    [[nodiscard]] quest::Life CharacterLife(int character) const override { return lives.at(static_cast<std::size_t>(character)); }

    void SetCharacterHp(int character, int hp) override {
        quest::Life &life = lives.at(static_cast<std::size_t>(character));
        life.hp = std::clamp(hp, 1, life.max_hp);
    }

    void SetCharacterWater(int character, double water) override {
        quest::Life &life = lives.at(static_cast<std::size_t>(character));
        life.water = std::clamp(water, 0.0, life.max_water);
    }

    [[nodiscard]] int Dungeon() const override { return dungeon; }

    [[nodiscard]] int Floor() const override { return floor; }

    [[nodiscard]] int ItemCount(int item) const override {
        const auto found = items.find(item);
        return found != items.end() ? found->second : 0;
    }

    bool GiveItem(int item) override {
        if (bag_room <= 0) {
            return false;
        }
        bag_room--;
        items[item]++;
        return true;
    }

    bool TakeItem(int item) override {
        const auto found = items.find(item);
        if (found == items.end() || found->second == 0) {
            return false;
        }
        found->second--;
        bag_room++;
        return true;
    }

    [[nodiscard]] int Money() const override { return money; }

    bool SpendMoney(int amount) override {
        if (amount > money) {
            return false;
        }
        money -= amount;
        return true;
    }

    void EarnMoney(int amount) override { money = std::min(money + amount, 65535); }

    [[nodiscard]] bool HasItemAnywhere(int item) const override { return ItemCount(item) > 0; }

    [[nodiscard]] int DeepestFloor(int) const override { return 0; }

    [[nodiscard]] int DungeonCount(int) const override { return 0; }

    [[nodiscard]] bool GameFlag(int flag) const override { return game_flags.contains(flag) && game_flags.at(flag); }

    void SetGameFlag(int flag, bool on) override { game_flags[flag] = on; }

    [[nodiscard]] int GameNumber(int slot) const override { return game_numbers.contains(slot) ? game_numbers.at(slot) : 0; }

    void SetGameNumber(int slot, int value) override { game_numbers[slot] = value; }

    [[nodiscard]] bool MapFlag(int map, int flag) const override {
        const int key = (map * quest::kMapFlags) + flag;
        return map_flags.contains(key) && map_flags.at(key);
    }

    void SetMapFlag(int map, int flag, bool on) override { map_flags[(map * quest::kMapFlags) + flag] = on; }

    [[nodiscard]] bool PartObtained(int, int) const override { return false; }

    [[nodiscard]] int PartPlaced(int, int) const override { return 0; }

    [[nodiscard]] bool PartComplete(int, int) const override { return false; }

    [[nodiscard]] bool PartEventDone(int, int) const override { return false; }

    [[nodiscard]] bool RequestMet(int, int) const override { return false; }

    [[nodiscard]] bool VillagerHome(int, int) const override { return false; }

    [[nodiscard]] int PartySize() const override { return party; }

    [[nodiscard]] std::string TalkLine(int) const override { return {}; }

    [[nodiscard]] std::string SystemText(int) const override { return {}; }

    void OpenShop(quest::ShopSpec) override {}

    bool ShowItemReceived(int) override { return false; }
};

} // namespace dc::test
