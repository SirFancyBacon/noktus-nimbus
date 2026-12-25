#pragma once

#include <map>
#include <string>

#include "quest/framework.hpp"

namespace dc::test {

// A game for tests whose documents' conditions ask it (quest::SetGame): the items carried, the party's size and the dungeon and floor
// the player is in answer; the rest says no.
class StubGame final : public quest::IGame {
public:
    std::map<int, int> items;
    int                party = 1;
    int                dungeon = -1; /**< The dungeon the player is in; -1 none. */
    int                floor = -1;   /**< Its floor, counted from 1; -1 none. */

    [[nodiscard]] int Dungeon() const override { return dungeon; }

    [[nodiscard]] int Floor() const override { return floor; }

    [[nodiscard]] int ItemCount(int item) const override {
        const auto found = items.find(item);
        return found != items.end() ? found->second : 0;
    }

    bool GiveItem(int) override { return false; }

    bool TakeItem(int) override { return false; }

    [[nodiscard]] int Money() const override { return 0; }

    bool SpendMoney(int) override { return false; }

    void EarnMoney(int) override {}

    [[nodiscard]] bool HasItemAnywhere(int item) const override { return ItemCount(item) > 0; }

    [[nodiscard]] int DeepestFloor(int) const override { return 0; }

    [[nodiscard]] int DungeonCount(int) const override { return 0; }

    [[nodiscard]] bool GameFlag(int) const override { return false; }

    void SetGameFlag(int, bool) override {}

    [[nodiscard]] int GameNumber(int) const override { return 0; }

    void SetGameNumber(int, int) override {}

    [[nodiscard]] bool MapFlag(int, int) const override { return false; }

    void SetMapFlag(int, int, bool) override {}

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
