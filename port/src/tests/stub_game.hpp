#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include "item/host.hpp"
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
    std::optional<double> stamina;  /**< The action gauge, in a dungeon; none elsewhere. */
    int                floor = -1;   /**< Its floor, counted from 1; -1 none. */
    // What scripts' calls read and change (script_calls_test.cpp).
    bool                                     in_play = true;
    bool                                     free_play = true;
    int                                      active = 0;
    std::array<quest::Life, 6>               lives{};
    int                                      money = 0;
    std::map<int, bool>                      game_flags;
    std::map<int, int>                       game_numbers;
    std::map<int, bool>                      map_flags;    // by map * kMapFlags + flag
    int                                      bag_room = 0; // items GiveItem may still put in
    std::map<int, quest::WeaponCopy>         weapons;      // by character * kWeaponSlots + slot
    std::array<int, 6>                       ailments{};   // bits 1 << quest::Ailment
    quest::Switch                            refusal = quest::Switch::Allowed;
    std::vector<std::pair<int, std::string>> asked;    // AskSwitch's, in order
    std::vector<std::pair<int, int>>         sounds;   // PlaySound's effect and volume, in order
    std::set<int>                            silent;   // effects PlaySound finds no sound for
    int                                      slot = 0; // SaveSlot's
    int                                      character = 0; // SaveCharacter's
    std::map<int, int>                       deepest;  // DeepestFloor's by dungeon, 0 where not given
    std::map<int, quest::MonsterState>       monsters; // Monster's by slot: live ones only
    std::vector<std::tuple<int, float, float, float>> knocked; // KnockMonster's slot, direction and speed, in order

    [[nodiscard]] bool InPlay() const override { return in_play; }

    [[nodiscard]] bool FreePlay() const override { return in_play && free_play; }

    [[nodiscard]] int ActiveCharacter() const override { return active; }

    [[nodiscard]] std::optional<quest::MonsterState> Monster(int slot) const override {
        const auto found = monsters.find(slot);
        return found != monsters.end() ? std::optional(found->second) : std::nullopt;
    }

    bool SetMonsterStats(int slot, const quest::MonsterStats &stats) override {
        const auto found = monsters.find(slot);
        if (found == monsters.end()) {
            return false;
        }
        quest::MonsterState &monster = found->second;
        if (stats.max_hp) {
            if (!stats.hp) {
                const double share = static_cast<double>(monster.hp) / static_cast<double>(std::max(monster.max_hp, 1));
                monster.hp = std::clamp(static_cast<int>(std::lround(share * *stats.max_hp)), 1, *stats.max_hp);
            }
            monster.max_hp = *stats.max_hp;
        }
        if (stats.hp) {
            monster.hp = std::clamp(*stats.hp, 1, monster.max_hp);
        }
        monster.defense = stats.defense.value_or(monster.defense);
        monster.reward_exp = stats.reward_exp.value_or(monster.reward_exp);
        monster.reward_money = stats.reward_money.value_or(monster.reward_money);
        monster.drop_item = stats.drop_item.value_or(monster.drop_item);
        return true;
    }

    std::map<int, std::pair<int, int>> statuses; // GiveMonsterStatus's timers by slot: slow, stop

    std::optional<quest::MonsterStatusResult> GiveMonsterStatus(int slot, quest::MonsterStatus status, int frames) override {
        if (!monsters.contains(slot)) {
            return std::nullopt;
        }
        auto &[slow, stop] = statuses[slot];
        int  &timer = status == quest::MonsterStatus::Slow ? slow : stop;
        if (status == quest::MonsterStatus::Slow && stop > 0) {
            return quest::MonsterStatusResult{.refused = quest::MonsterStatusResult::Refused::OtherStatus};
        }
        if (status == quest::MonsterStatus::Stop && stop <= 0) {
            slow = 0;
        }
        const int previous = timer;
        timer = std::max(timer, frames);
        return quest::MonsterStatusResult{.previous = previous, .frames = timer};
    }

    bool KnockMonster(int slot, float x, float z, float speed) override {
        if (!monsters.contains(slot)) {
            return false;
        }
        knocked.emplace_back(slot, x, z, speed);
        return true;
    }

    struct Played {
        quest::Burst kind;
        float        x, y, z, scale;
    };
    std::vector<Played> bursts;          // PlayBurst's, in order
    bool                on_floor = true; // PlayBurst finds a dungeon floor

    bool PlayBurst(quest::Burst kind, float x, float y, float z, float scale) override {
        if (!on_floor) {
            return false;
        }
        bursts.push_back({kind, x, y, z, scale});
        return true;
    }

    std::vector<std::pair<quest::TransitionTo, int>> transitions;                 // AskTransition's asked, in order
    quest::Transition                                transition_answer = quest::Transition::Asked;

    quest::Transition AskTransition(quest::TransitionTo kind, int number) override {
        if (transition_answer == quest::Transition::Asked) {
            transitions.emplace_back(kind, number);
        }
        return transition_answer;
    }

    bool PlaySound(int effect, int volume) override {
        if (silent.contains(effect)) {
            return false;
        }
        sounds.emplace_back(effect, volume);
        return true;
    }

    [[nodiscard]] int SaveSlot() const override { return slot; }

    [[nodiscard]] int SaveCharacter() const override { return character; }

    [[nodiscard]] int Ailments(int character) const override { return ailments.at(static_cast<std::size_t>(character)); }

    bool CureAilment(int character, quest::Ailment ailment) override {
        int       &held = ailments.at(static_cast<std::size_t>(character));
        const int  bit = 1 << static_cast<int>(ailment);
        const bool had = (held & bit) != 0;
        held &= ~bit;
        return had;
    }

    [[nodiscard]] quest::Switch SwitchRefusal(int character) const override {
        return character >= party ? quest::Switch::NotInParty : lives.at(static_cast<std::size_t>(character)).hp <= 0 ? quest::Switch::KnockedOut
                                                                                                                      : refusal;
    }

    void AskSwitch(int character, std::string_view pack) override { asked.emplace_back(character, std::string(pack)); }

    [[nodiscard]] quest::Life CharacterLife(int character) const override { return lives.at(static_cast<std::size_t>(character)); }

    void SetCharacterHp(int character, int hp) override {
        quest::Life &life = lives.at(static_cast<std::size_t>(character));
        life.hp = std::clamp(hp, 1, life.max_hp);
    }

    void SetCharacterWater(int character, double water) override {
        quest::Life &life = lives.at(static_cast<std::size_t>(character));
        life.water = std::clamp(water, 0.0, life.max_water);
    }

    [[nodiscard]] std::optional<quest::WeaponCopy> Weapon(int character, int slot) const override {
        const auto found = weapons.find((character * quest::kWeaponSlots) + slot);
        return found != weapons.end() ? std::optional(found->second) : std::nullopt;
    }

    // Into the owner's first empty slot, with the copy's numbers zero but a most durability of 10 and 50 ABS to the next level.
    int GiveWeapon(int item) override {
        const int owner = item::WeaponOwner(item);
        for (int slot = 0; owner >= 0 && slot < quest::kWeaponSlots; slot++) {
            if (!weapons.contains((owner * quest::kWeaponSlots) + slot)) {
                weapons[(owner * quest::kWeaponSlots) + slot] =
                    quest::WeaponCopy{.item = item, .max_durability = 10, .durability = 10.0, .abs_max = 50};
                return slot;
            }
        }
        return -1;
    }

    bool SetWeapon(int character, int slot, const quest::WeaponCopy &copy) override {
        const auto found = weapons.find((character * quest::kWeaponSlots) + slot);
        if (found == weapons.end()) {
            return false;
        }
        quest::WeaponCopy      &held = found->second;
        const quest::WeaponCopy kept = held;
        held = copy;
        held.item = kept.item;
        held.level = kept.level;
        held.abs_max = kept.abs_max;
        held.synthesis = kept.synthesis;
        held.equipped = kept.equipped;
        held.durability = std::clamp(copy.durability, 1.0, static_cast<double>(held.max_durability));
        held.abs = std::clamp(copy.abs, 0, held.abs_max);
        return true;
    }

    [[nodiscard]] int Dungeon() const override { return dungeon; }

    [[nodiscard]] int Floor() const override { return floor; }
    [[nodiscard]] std::optional<double> Stamina() const override { return stamina; }
    bool                                SetStamina(double value) override {
        if (!stamina) {
            return false;
        }
        stamina = value;
        return true;
    }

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

    [[nodiscard]] int DeepestFloor(int dungeon) const override { return deepest.contains(dungeon) ? deepest.at(dungeon) : 0; }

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
