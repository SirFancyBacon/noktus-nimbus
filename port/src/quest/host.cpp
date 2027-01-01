#include "quest/host.hpp"

#include <libvu0.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <optional>
#include <print>
#include <string>
#include <utility>
#include <vector>

#include "battlemenu.hpp"
#include "btactstatus.hpp"
#include "combat/control.hpp"
#include "dialog/framework.hpp"
#include "dialog/npc.hpp"
#include "dngstatusdata.hpp"
#include "economy/hooks.hpp"
#include "economy/wallet.hpp"
#include "dun/gameloop.hpp"
#include "dungeon/party.hpp"
#include "ebattle.hpp"
#include "edit.hpp"
#include "edit_in.hpp"
#include "editground.hpp"
#include "editloop.hpp"
#include "editloop3.hpp"
#include "editmapscript.hpp"
#include "editmenu.hpp"
#include "editpartsinfo.hpp"
#include "gamemode.hpp"
#include "healeffect.hpp"
#include "hit_machingun_effect.hpp"
#include "item/host.hpp"
#include "itembombeffect.hpp"
#include "itemdata.hpp"
#include "localize/localize.hpp"
#include "main.hpp"
#include "menu_dungeon.hpp"
#include "menu_inventory.hpp"
#include "menu_misc.hpp"
#include "menu_save.hpp"
#include "menuetc.hpp"
#include "monstorunit.hpp"
#include "platform/files.hpp"
#include "quest/custom_shop.hpp"
#include "quest/framework.hpp"
#include "quest/quests.hpp"
#include "runscript.hpp"
#include "save/characters.hpp"
#include "save/save_slots.hpp"
#include "savedata.hpp"
#include "script/bridges.hpp"
#include "snd.hpp"
#include "stockitem.hpp"
#include "text/gametext.hpp"
#include "world/hooks.hpp"
#include "world/transition.hpp"

namespace dc::quest {

using namespace dc::game;
using namespace dc::dialog;
using namespace dc::localize;

namespace {

namespace fs = std::filesystem;

constexpr const char *kFileName = "quests.json";
constexpr int         kMostMoney = 0xFFFF;

// The party's characters, Toan to Osmond.
constexpr int kCharacters = 6;

// An ailment's bit of CUserStatus::ailments.
int AilmentBit(Ailment ailment) {
    switch (ailment) {
        case Ailment::Freeze:
            return AILMENT_FREEZE;
        case Ailment::Stamina:
            return AILMENT_STAMINA;
        case Ailment::Poison:
            return AILMENT_POISON;
        case Ailment::Curse:
            return AILMENT_CURSE;
        case Ailment::Goo:
            return AILMENT_GOO;
    }
    return 0;
}

// Whether a character's life is 0 or headed there.
bool Dying(const CDngStatusData &status, int character) {
    return character < 0 || character >= kCharacters || status.hp[character] <= 0 || (status.life_step[character] != 0 && status.next_hp[character] <= 0);
}

CDngStatusData *Status() {
    return SaveData != nullptr ? SaveData->GetDngStatus() : nullptr;
}

bool InPack(int item) {
    return item::KindOf(item) == item::Kind::Item;
}

bool IsWeapon(int item) {
    return item::KindOf(item) == item::Kind::Weapon;
}

// Counted as CDngStatusData::GetItem counts: fewer than ten weapons in the owner's first ten slots
// (an eleventh is the overflow the game makes them throw one away from).
bool WeaponHasRoom(const CDngStatusData &status, int owner) {
    int count = 0;
    for (int slot = 0; slot < 10; ++slot) {
        count += status.chara_weapons[owner][slot].item_no >= ITEM_WEAPON_START ? 1 : 0;
    }
    return count < 10;
}

// The weapon in a character's slot, or null where none is held there or no save is played.
WEAPON_HAVE *Held(int character, int slot) {
    CDngStatusData *status = Status();
    if (status == nullptr || character < 0 || character >= static_cast<int>(std::size(status->chara_weapons)) || slot < 0 ||
        slot >= kWeaponSlots) {
        return nullptr;
    }
    WEAPON_HAVE &held = status->chara_weapons[character][slot];
    return held.item_no >= ITEM_WEAPON_START ? &held : nullptr;
}

// Counted as CDngStatusData::GetItem counts: the items in the pack's slots and in its quick-use slots.
bool PackHasRoom(const CDngStatusData &status) {
    int count = 0;
    for (s16 item : status.item_pack.item) {
        count += item >= ITEM_DUNGEON_START ? 1 : 0;
    }
    for (int slot = 0; slot < 3; ++slot) {
        if (status.item_pack.quick_item_slot[slot] != -1) {
            count += status.item_pack.quick_item_qty[slot];
        }
    }
    return count + 1 <= status.item_pack.num;
}

// The live parts for the town the player is in; any other town's are read from its save into a copy
// kept for the question.
CEditPartsInfo *TownParts(int town) {
    if (SaveData == nullptr || town < 0 || town >= TOWN_COUNT) {
        return nullptr;
    }
    if (town == NowEditMap) {
        return &EditPartsInfo;
    }
    static CEditPartsInfo saved;
    saved.Load(town, SaveData, 1);
    return &saved;
}

const EDITPARTS_INFO *TownPart(int town, int part) {
    const CEditPartsInfo *parts = TownParts(town);
    return parts != nullptr && part >= 0 && std::cmp_less(part, std::size(parts->parts)) ? &parts->parts[part]
                                                                                         : nullptr;
}

// Retail's PlayerAllItemCheck.
bool HasAnywhere(int item) {
    if (SaveData == nullptr) {
        return false;
    }
    return SaveData->GetDngStatus()->SearchItemIndexNo(item) >= 0 || SaveData->GetStockItem()->SearchItem(item) != 0;
}

// Holds back the Mayor's supplies from his talk script, from QuestHostTalkStarting until QuestHostTalkOpened.
bool g_hold_mayor_supplies = false;

// The save data in play, as the quests see it.
class SaveGame final : public IGame {
public:
    [[nodiscard]] int ItemCount(int item) const override {
        const CDngStatusData *status = Status();
        if (status == nullptr) {
            return 0;
        }
        // What the pack carries, which TakeItem takes from; the game counts other kinds its own way.
        if (InPack(item)) {
            return static_cast<int>(std::ranges::count(status->item_pack.item, item));
        }
        return GetNumHowManyItemsHave(item);
    }

    bool GiveItem(int item) override {
        const bool given = Give(item);
        // A quest's step or the Mayor's supplies; a script's call posts its own.
        if (given && !script::InItemCall() && script::Listens(script::Event::ItemGiven)) {
            script::PostItemGiven(item, 1, "quest");
        }
        return given;
    }

    bool Give(int item) {
        CDngStatusData *status = Status();
        if (status == nullptr) {
            return false;
        }
        if (InPack(item)) {
            if (!PackHasRoom(*status)) {
                return false;
            }
            status->GetItem(item, 1);
            return true;
        }
        if (IsWeapon(item)) {
            return GiveWeapon(item) >= 0;
        }
        if (item::KindOf(item) == item::Kind::Attachment) {
            // Among the attachments carried, forty at most; a value-rolling one comes with the least value, as a prize's does.
            if (status->CheckItemGet(item) == 2) {
                return false;
            }
            status->GetItem(item, 0);
            return true;
        }
        return false;
    }

    bool TakeItem(int item) override {
        CDngStatusData *status = Status();
        const bool      taken = status != nullptr && InPack(item) && status->LostItem(item) >= 0;
        if (taken && !script::InItemCall() && script::Listens(script::Event::ItemRemoved)) {
            script::PostItemRemoved(item, 1, "quest");
        }
        return taken;
    }

    [[nodiscard]] int Money() const override {
        const CDngStatusData *status = Status();
        return status != nullptr ? status->money : 0;
    }

    bool SpendMoney(int amount) override {
        CDngStatusData *status = Status();
        if (status == nullptr || amount < 0 || std::cmp_less(status->money, amount)) {
            return false;
        }
        // A quest's spend may be changed by vanilla:economy.spend; a script's economy.spend isn't asked.
        amount = economy::AskSpend(amount, economy::MoneySource::Quest, status->money);
        economy::SetMoney(status, status->money - amount, economy::MoneySource::Quest);
        return true;
    }

    void EarnMoney(int amount) override {
        CDngStatusData *status = Status();
        if (status != nullptr && amount > 0) {
            // A quest's reward may be changed by vanilla:economy.gain; a script's economy.add isn't asked.
            amount = economy::AskGain(amount, economy::MoneySource::Quest);
            economy::SetMoney(status, std::min(kMostMoney, status->money + amount), economy::MoneySource::Quest);
        }
    }

    [[nodiscard]] int DeepestFloor(int dungeon) const override {
        const CDngStatusData *status = Status();
        if (status == nullptr || dungeon < 0 || std::cmp_greater_equal(dungeon, std::size(status->floor_reached))) {
            return -1;
        }
        return status->floor_reached[dungeon];
    }

    [[nodiscard]] bool HasItemAnywhere(int item) const override {
        return HasAnywhere(item);
    }

    [[nodiscard]] int DungeonCount(int dungeon) const override {
        return SaveData != nullptr ? SaveData->QuestDungeon(dungeon, 0) : 0;
    }

    [[nodiscard]] bool GameFlag(int flag) const override {
        return SaveData != nullptr && SaveData->GetGameFlag(flag) != 0;
    }

    void SetGameFlag(int flag, bool on) override {
        if (SaveData != nullptr) {
            SaveData->SetGameFlag(flag, on ? 1 : 0);
        }
    }

    [[nodiscard]] int GameNumber(int slot) const override {
        return SaveData != nullptr && slot >= 0 ? SaveData->GetGameIntFlag(slot) : 0;
    }

    void SetGameNumber(int slot, int value) override {
        if (SaveData != nullptr && slot >= 0) {
            SaveData->SetGameIntFlag(slot, value);
        }
    }

    // The scripts' map flags are the save's turned over (_SGET_MAP_FLAG, _SSET_MAP_FLAG); the map the
    // player is on goes through EdGetMapFlag, which shares Treant's chest flags between its two maps.
    [[nodiscard]] bool MapFlag(int map, int flag) const override {
        if (SaveData == nullptr || flag <= 0) {
            return false;
        }
        const int stored = map == MapNo ? EdGetMapFlag(flag) : SaveData->GetMapFlag(map, flag);
        return stored == 0;
    }

    void SetMapFlag(int map, int flag, bool on) override {
        if (SaveData == nullptr || flag <= 0) {
            return;
        }
        if (map == MapNo) {
            EdSetMapFlag(flag, on ? 0 : 1);
        } else {
            SaveData->SetMapFlag(map, flag, on ? 0 : 1);
        }
    }

    [[nodiscard]] bool PartObtained(int town, int part) const override {
        const EDITPARTS_INFO *info = TownPart(town, part);
        return info != nullptr && info->obtained != 0;
    }

    [[nodiscard]] int PartPlaced(int town, int part) const override {
        const EDITPARTS_INFO *info = TownPart(town, part);
        return info != nullptr ? info->placed : 0;
    }

    [[nodiscard]] bool PartComplete(int town, int part) const override {
        CEditPartsInfo *parts = TownParts(town);
        return parts != nullptr && part >= 0 && std::cmp_less(part, std::size(parts->parts)) &&
               parts->CheckComplete(part) != 0;
    }

    [[nodiscard]] bool PartEventDone(int town, int part) const override {
        const EDITPARTS_INFO *info = TownPart(town, part);
        return info != nullptr && (info->completion_flags & 1) != 0;
    }

    [[nodiscard]] bool RequestMet(int town, int request) const override {
        const CEditPartsInfo *parts = TownParts(town);
        return parts != nullptr && request >= 0 && std::cmp_less(request, std::size(parts->request)) &&
               parts->request[request] != 0;
    }

    [[nodiscard]] bool VillagerHome(int town, int villager) const override {
        // Asked as _CHECK_VILLAGER asks it, of the sixteen villagers a town's script knows (GetVillagerInfo).
        if (town != NowEditMap || EdEventInfo.edit_ground == nullptr || EdEventInfo.villagers == nullptr ||
            villager < 0 || villager >= 16) {
            return false;
        }
        return EdCheckVillager(villager, &EdEventInfo.villagers[villager], EdEventInfo.edit_ground) != 0;
    }

    [[nodiscard]] int PartySize() const override {
        const CDngStatusData *status = Status();
        return status != nullptr ? status->party_size : 0;
    }

    [[nodiscard]] int Dungeon() const override { return mode == GAME_MODE_DUNGEON ? selectMapNo : -1; }

    [[nodiscard]] int Floor() const override { return mode == GAME_MODE_DUNGEON && UserStatus != nullptr ? UserStatus->cur_floor + 1 : -1; }

    [[nodiscard]] std::optional<double> Stamina() const override {
        return mode == GAME_MODE_DUNGEON ? std::optional<double>(BtActStatus.action_gauge) : std::nullopt;
    }

    bool SetStamina(double stamina) override {
        if (mode != GAME_MODE_DUNGEON) {
            return false;
        }
        const bool was_full = BtActStatus.action_gauge >= 100.0f;
        BtActStatus.action_gauge = static_cast<float>(std::clamp(stamina, 0.0, 100.0));
        // As the refill and the drains leave it: filled, it flashes (once: not again for a gauge already full) and Osmond's guns are
        // ready again; empty, it has run out.
        if (BtActStatus.action_gauge >= 100.0f) {
            if (!was_full) {
                BtActStatus.gauge_flash = 10;
            }
            BtActStatus.gauge_exhausted = 0;
        } else if (BtActStatus.action_gauge <= 0.0f) {
            BtActStatus.gauge_exhausted = 1;
        }
        return true;
    }

    [[nodiscard]] bool InPlay() const override { return SaveData != nullptr && (mode == GAME_MODE_EDIT || mode == GAME_MODE_DUNGEON); }

    [[nodiscard]] bool FreePlay() const override {
        if (mode == GAME_MODE_EDIT) {
            // An interior runs inside the town's map jump, with a mode of its own.
            const bool walking = EdInteriorFlag != 0 ? EditInWalking() : GameMode == ED_MODE_WALK && EdMoveCharaInfo.fishing == 0;
            return InPlay() && walking && key_lock == 0;
        }
        // In a dungeon, under the player's control (not a menu, the floor select, an event), and not on the way to a game over.
        const CDngStatusData *status = Status();
        return InPlay() && gameTask == GAME_TASK_PLAY && status != nullptr && !Dying(*status, status->cur_chara);
    }

    [[nodiscard]] int ActiveCharacter() const override {
        const CDngStatusData *status = Status();
        return status != nullptr ? status->cur_chara : 0;
    }

    // A gauge still moving counts as where it's headed: damage drains the life gauge over frames, and a character whose gauge is headed
    // to 0 is already on the way to being knocked out (CUserStatus::CheckLife).
    [[nodiscard]] Life CharacterLife(int character) const override {
        const CDngStatusData *status = Status();
        if (status == nullptr || character < 0 || character >= kCharacters) {
            return {};
        }
        return {.hp = status->life_step[character] != 0 ? status->next_hp[character] : status->hp[character],
                .max_hp = status->max_hp[character],
                .water = status->drink_step[character] != 0 ? status->drink_next[character] : status->water_now[character],
                .max_water = status->water_max[character]};
    }

    void SetCharacterHp(int character, int hp) override {
        CDngStatusData *status = Status();
        if (status != nullptr && character >= 0 && character < kCharacters) {
            status->SetNextLife(character, static_cast<s16>(std::clamp<int>(hp, 1, std::max<int>(1, status->max_hp[character]))), 0.0f);
        }
    }

    void SetCharacterWater(int character, double water) override {
        CDngStatusData *status = Status();
        if (status != nullptr && character >= 0 && character < kCharacters) {
            status->AddDrink(character, 0, 0.0f); // a gauge moving settles where it was headed first
            status->water_now[character] = static_cast<float>(std::clamp(water, 0.0, static_cast<double>(status->water_max[character])));
        }
    }

    [[nodiscard]] int Ailments(int character) const override {
        const CDngStatusData *status = Status();
        if (status == nullptr || character < 0 || character >= kCharacters) {
            return 0;
        }
        int ailments = 0;
        for (int ailment = 0; ailment < kAilments; ailment++) {
            if ((status->ailments[character] & AilmentBit(static_cast<Ailment>(ailment))) != 0) {
                ailments |= 1 << ailment;
            }
        }
        return ailments;
    }

    // As the item menu's cures clear one (UseItem), and the freeze and stamina timer stopped where neither is left, which ticks only
    // under one of them and clears every ailment as it ends.
    bool CureAilment(int character, Ailment ailment) override {
        CDngStatusData *status = Status();
        if (status == nullptr || character < 0 || character >= kCharacters || (status->ailments[character] & AilmentBit(ailment)) == 0) {
            return false;
        }
        status->ailments[character] &= ~AilmentBit(ailment);
        if ((status->ailments[character] & (AILMENT_FREEZE | AILMENT_STAMINA)) == 0) {
            status->ailment_frames[character] = 0;
        }
        return true;
    }

    // The floor's monster in slot, alive, in play or held out of it (beyond its clip distance, past the view limit, a mimic in its chest):
    // none out of a dungeon, between floors, or in an empty place.
    [[nodiscard]] static MONSTOR *LiveMonster(int slot) {
        if (mode != GAME_MODE_DUNGEON || NowMonstorUnit == nullptr || slot < 0 || slot >= 16) {
            return nullptr;
        }
        MONSTOR &monster = NowMonstorUnit->monster[slot];
        return monster.state != -1 && monster.hp > 0 ? &monster : nullptr;
    }

    [[nodiscard]] std::optional<MonsterState> Monster(int slot) const override {
        const MONSTOR *monster = LiveMonster(slot);
        if (monster == nullptr) {
            return std::nullopt;
        }
        sceVu0FVECTOR position;
        NowMonstorUnit->chara[slot][0].GetPosition(position);
        return MonsterState{.hp = monster->hp,
                            .max_hp = monster->max_hp,
                            .defense = monster->defense,
                            .reward_exp = monster->exp,
                            .reward_money = monster->money,
                            .drop_item = monster->drop_item,
                            .x = position[0],
                            .y = position[1],
                            .z = position[2],
                            .revealed = monster->revealed == -1,
                            .in_play = monster->state == 2,
                            .knockback = monster->knockback[2]};
    }

    bool SetMonsterStats(int slot, const MonsterStats &stats) override {
        MONSTOR *monster = LiveMonster(slot);
        if (monster == nullptr) {
            return false;
        }
        if (stats.max_hp) {
            // A most alone keeps the share of life the monster had, at least 1.
            if (!stats.hp) {
                const double share = static_cast<double>(monster->hp) / static_cast<double>(std::max(monster->max_hp, 1));
                monster->hp = std::clamp(static_cast<int>(std::lround(share * *stats.max_hp)), 1, *stats.max_hp);
            }
            monster->max_hp = *stats.max_hp;
        }
        if (stats.hp) {
            monster->hp = std::clamp(*stats.hp, 1, monster->max_hp);
        }
        if (stats.defense) {
            monster->defense = static_cast<s16>(*stats.defense);
        }
        if (stats.reward_exp) {
            monster->exp = *stats.reward_exp;
        }
        if (stats.reward_money) {
            monster->money = *stats.reward_money;
        }
        if (stats.drop_item) {
            monster->drop_item = static_cast<s16>(*stats.drop_item);
        }
        return true;
    }

    bool KnockMonster(int slot, float x, float z, float speed) override {
        MONSTOR *monster = LiveMonster(slot);
        if (monster == nullptr || !std::isfinite(x) || !std::isfinite(z) || !std::isfinite(speed)) {
            return false;
        }
        // As a blow's: the direction along the ground, the speed and its fall each tick scaled by the species' knockback (CheckDmg),
        // the fall taken by the movement step.
        monster->knockback_direction[0] = x;
        monster->knockback_direction[1] = 0.0f;
        monster->knockback_direction[2] = z;
        monster->knockback_direction[3] = 0.0f;
        monster->knockback[0] = speed * monster->knockback[2];
        monster->knockback[1] = speed / 10.0f * monster->knockback[2];
        return true;
    }

    std::optional<MonsterStatusResult> GiveMonsterStatus(int slot, MonsterStatus status, int frames) override {
        MONSTOR *monster = LiveMonster(slot);
        if (monster == nullptr) {
            return std::nullopt;
        }
        using Refused = MonsterStatusResult::Refused;
        if (monster->status_chance == 0) {
            return MonsterStatusResult{.refused = Refused::Immune};
        }
        if (status == MonsterStatus::Stop) {
            const int previous = std::max(monster->stop_timer, 0);
            // As CheckDmg's stop: starting, it ends the others and stands the monster still.
            if (monster->stop_timer <= 0) {
                monster->poison_timer = 0;
                monster->slow_timer = 0;
                monster->anger_timer = 0;
                monster->movement_speed = 0.0f;
            }
            monster->stop_timer = std::max(monster->stop_timer, frames);
            combat::SetScriptSlow(slot, 0);
            return MonsterStatusResult{.previous = previous, .frames = monster->stop_timer};
        }
        if (monster->stop_timer > 0 || monster->poison_timer > 0 || monster->anger_timer > 0) {
            return MonsterStatusResult{.refused = Refused::OtherStatus};
        }
        const int previous = combat::ScriptSlow(slot);
        // The game's own slow, from a slowing hit, has no end of its own: a script's count would cut it short.
        if (monster->slow_timer > 0 && previous == 0) {
            return MonsterStatusResult{.refused = Refused::Slowed};
        }
        monster->slow_timer = 180; // a slowing hit's
        combat::SetScriptSlow(slot, std::max(previous, frames));
        return MonsterStatusResult{.previous = previous, .frames = combat::ScriptSlow(slot)};
    }

    bool PlayBurst(Burst kind, float x, float y, float z, float scale) override {
        // The floor's effects are set up (and cleared) as it loads; between floors their pointers name the last one's. Only under the
        // player's control: not in a menu, a pause or a treasure box, and never as a floor is built, whose seeded random numbers the
        // marks' and sparkles' own draws would move.
        if (mode != GAME_MODE_DUNGEON || gameTask != GAME_TASK_PLAY || NowMonstorUnit == nullptr || NowBombEffect == nullptr ||
            NowShockWave == nullptr) {
            return false;
        }
        float at[4] = {x, y, z, 1.0f};
        switch (kind) {
            case Burst::Explosion: {
                char blast[] = "bomb_ex"; // the game's lookup takes a char *
                if (TexManager.GetTexture(blast, -1) == nullptr) {
                    return false;
                }
                // As SetBombEffect's blast, without its strike or its sound; a bomb takes its place back.
                SetScriptBomb(at, scale);
                return true;
            }
            case Burst::Heal:
                HealEffect.Set(at);
                return true;
            case Burst::Sparks:
            case Burst::Guard: {
                // A blow's marks and a guarded blow's, as CheckDmg throws them (the speed there moves nothing: each mark's velocity is
                // its scatter), the next of the sixteen in turn, as blows take them.
                const bool guard = kind == Burst::Guard;
                float      direction[4] = {0.0f, guard ? 2.5f : 1.1f, 0.0f, 1.0f};
                HitMark[hitCnt].Set(at, direction, guard ? HIT_MARK_GUARD : HIT_MARK_HIT, (guard ? 0.8f : 0.5f) * scale, guard ? 0.005f : 0.01f,
                                    0.02f, guard ? 1.3f : 1.0f, 32, y - 10.0f);
                HitPointMark[hitCnt].Set(at);
                hitCnt = hitCnt == 15 ? 0 : hitCnt + 1;
                return true;
            }
            case Burst::Impact: {
                // Osmond's bullet's hit; with none of the sixteen free, the one nearest its end.
                if (std::ranges::none_of(OzumondShotEffect.timer, [](s32 timer) { return timer < 0; })) {
                    *std::ranges::min_element(OzumondShotEffect.timer) = -1;
                }
                OzumondShotEffect.Set(at);
                return true;
            }
        }
        return false;
    }

    Transition AskTransition(TransitionTo kind, int number) override {
        if (mode != GAME_MODE_EDIT || EdInteriorFlag != 0) {
            return Transition::NotInTown;
        }
        // Each ask replaces the one before, one for where the player is calling it off; one refused changes nothing.
        const int map = world::TransitionMap(kind == TransitionTo::Dungeon, number);
        if (map >= 0 && map == MapNo) {
            world::ForgetTransition();
            return Transition::Here;
        }
        const int place = map >= 0 ? world::WorldPlace(map) : -1;
        if (place < 0 || !WorldMapOffers(place)) {
            return Transition::NotOffered;
        }
        world::AskTransition(map);
        return Transition::Asked;
    }

    bool PlaySound(int effect, int volume) override {
        if (!SndSePlayable(effect)) {
            return false;
        }
        SndSePlay(effect, std::clamp(volume, -1, 127), 0);
        return true;
    }

    [[nodiscard]] int SaveSlot() const override { return save::SlotInPlay(); }

    [[nodiscard]] int SaveCharacter() const override { return save::CharacterPlayed(); }

    [[nodiscard]] Switch SwitchRefusal(int character) const override {
        return SaveData != nullptr ? dungeon::SwitchRefusal(character) : Switch::NotInDungeon;
    }

    void AskSwitch(int character, std::string_view pack) override { dungeon::AskSwitch(character, pack); }

    [[nodiscard]] std::optional<WeaponCopy> Weapon(int character, int slot) const override {
        WEAPON_HAVE *held = Held(character, slot);
        if (held == nullptr) {
            return std::nullopt;
        }
        WeaponCopy copy;
        copy.item = held->item_no;
        copy.level = held->level;
        copy.attack = held->attack;
        copy.endurance = held->endurance;
        copy.speed = held->speed;
        copy.magic = held->magic;
        copy.max_durability = held->durability;
        copy.durability = held->durability_f;
        copy.abs = held->experience;
        copy.abs_max = GetWeaponMaxExp(held);
        std::ranges::copy(held->elem, copy.elements.begin());
        std::ranges::copy(held->vs_monster, copy.families.begin());
        copy.synthesis = held->synthesis_count;
        copy.equipped = Status()->equipped_weapon_slot[character] == slot;
        return copy;
    }

    int GiveWeapon(int item) override {
        CDngStatusData *status = Status();
        const int       owner = IsWeapon(item) ? item::WeaponOwner(item) : -1;
        if (status == nullptr || owner < 0 || owner >= static_cast<int>(std::size(status->chara_weapons)) ||
            GetWeaponData(item) == nullptr || !WeaponHasRoom(*status, owner)) {
            return -1;
        }
        // The first empty slot of the row, which WeaponHasRoom has made one of the ten; the tenth weapon opens the menu (GetItem's
        // overflow flag), as a treasure box's does.
        return status->GetItem(item, 0);
    }

    bool SetWeapon(int character, int slot, const WeaponCopy &copy) override {
        WEAPON_HAVE       *held = Held(character, slot);
        const WEAPON_DATA *data = held != nullptr ? GetWeaponData(held->item_no) : nullptr;
        if (data == nullptr) {
            return false;
        }
        // Only what differs from the copy held is written, each within retail's caps, so a call changing one thing leaves the rest as
        // they were: a pack's weapon past a cap, durability worn below 1.
        const auto set = [](s16 &field, int value, int least, int most) {
            if (value != field) {
                field = static_cast<s16>(std::clamp(value, least, std::max(least, most)));
            }
        };
        set(held->attack, copy.attack, 1, data->attack_max);
        set(held->endurance, copy.endurance, 0, 99);
        set(held->speed, copy.speed, 0, 99);
        set(held->magic, copy.magic, 0, data->magic_max);
        if (copy.max_durability != held->durability) {
            // As retail's trap gates: the durability left is kept, cut to a lower most.
            held->durability = static_cast<s16>(std::clamp(copy.max_durability, 1, 99));
            held->durability_f = std::min(held->durability_f, static_cast<float>(held->durability));
        }
        if (copy.durability != static_cast<double>(held->durability_f)) {
            held->durability_f = static_cast<float>(std::clamp(copy.durability, 1.0, std::max(1.0, static_cast<double>(held->durability))));
        }
        set(held->experience, copy.abs, 0, GetWeaponMaxExp(held));
        bool elements_changed = false;
        for (std::size_t i = 0; i < copy.elements.size(); ++i) {
            if (copy.elements[i] != held->elem[i]) {
                held->elem[i] = static_cast<s8>(std::clamp(copy.elements[i], 0, 99));
                elements_changed = true;
            }
        }
        for (std::size_t i = 0; i < copy.families.size(); ++i) {
            if (copy.families[i] != held->vs_monster[i]) {
                held->vs_monster[i] = static_cast<char>(std::clamp(copy.families[i], 0, 99));
            }
        }
        if (elements_changed) {
            // The element in use is the player's choice (best_elem; 5 none): kept while the weapon and its attachments still give it, as
            // retail's weapon menu has it (WeaponMenuCheckElemValue), and one that must have an element takes its strongest.
            WEAPON_HAVE total{};
            WeaponAllValueSet(held, &total, 0);
            const int chosen = held->best_elem;
            if (chosen >= 0 && chosen < 5 && total.elem[chosen] <= 0) {
                held->best_elem = 5;
            }
            if (held->best_elem == 5 && item::TraitsOf(held->item_no).needs_element) {
                SetWeaponElementStatus(held);
            }
        }
        // The weapon in hand in a dungeon is its own copy, with the attachments' values and a last-stand weapon's rate (which follows
        // durability): built again, as a trap gate's change has it.
        CDngStatusData *status = Status();
        if (mode == GAME_MODE_DUNGEON && NowWeaponHave != nullptr && character == status->cur_chara &&
            status->equipped_weapon_slot[character] == slot) {
            SetWeaponAttachStatus(NowWeaponHave);
        }
        return true;
    }

    [[nodiscard]] std::string TalkLine(int message) const override {
        return DialogNpcTalkLine(message);
    }

    [[nodiscard]] std::string SystemText(int message) const override {
        if (SystemMes == nullptr) {
            return {};
        }
        short *saved = CommonMenuMes3.buff;
        CommonMenuMes3.buff = SystemMes;
        const short *codes = CommonMenuMes3.GetTextLineDataTop(message);
        CommonMenuMes3.buff = saved;
        std::string text = codes != nullptr ? text::GameTextDecode(codes) : std::string();
        return text.substr(0, text.find('\n'));
    }

    void OpenShop(ShopSpec shop) override;
    bool ShowItemReceived(int item) override;
};

// A quest's shop, from the choice that opened it until the conversation has ended.
std::optional<ShopSpec> g_pending_shop;
// An item a quest shows the player receiving, likewise; -1 for none.
int g_pending_item_shown = -1;

CustomShopLine ToCustomLine(ShopLine line) {
    switch (line) {
        case ShopLine::Greeting:
            return CustomShopLine::Greeting;
        case ShopLine::Browsing:
            return CustomShopLine::Browsing;
        case ShopLine::Selling:
            return CustomShopLine::Selling;
        case ShopLine::NotEnoughMoney:
            return CustomShopLine::NotEnoughMoney;
        case ShopLine::NoRoom:
            return CustomShopLine::NoRoom;
        case ShopLine::Confirm:
            return CustomShopLine::Confirm;
        case ShopLine::Thanks:
            return CustomShopLine::Thanks;
        case ShopLine::Goodbye:
            return CustomShopLine::Goodbye;
    }
    return CustomShopLine::Greeting;
}

void SaveGame::OpenShop(ShopSpec shop) {
    g_pending_shop = std::move(shop);
}

bool SaveGame::ShowItemReceived(int item) {
    if (!EventScriptHasItemGet()) {
        return false;
    }
    g_pending_item_shown = item;
    return true;
}

} // namespace

void QuestHostSetup() {
    // The save's game every time (a test may have set another); the rest once.
    static SaveGame game;
    SetGame(&game);
    static bool done = false;
    if (done) {
        return;
    }
    done = true;

    RegisterAllQuests();
    dialog::RegisterOptionProvider(
        [](const dialog::NpcContext &npc, std::vector<dialog::ChoiceItem> &out) { CollectOptions(npc, out); });
}

void QuestHostTalkStarting(int map_no, int npc_id) {
    QuestHostSetup();
    g_pending_item_shown = -1;
    dialog::NpcContext npc;
    npc.map_no = map_no;
    npc.npc_id = npc_id;
    g_hold_mayor_supplies = TakesOver(npc, Retail::MayorSupplies);
}

void QuestHostTalkOpened() {
    g_hold_mayor_supplies = false;
}

int QuestHostPlayerAllItemCheck(int item) {
    // The script hands out nothing it believes the player already has.
    if (g_hold_mayor_supplies && std::ranges::contains(kNoruneMayorSupplies, item)) {
        return 1;
    }
    return HasAnywhere(item) ? 1 : 0;
}

void QuestHostNewGame() {
    QuestHostSetup();
    g_hold_mayor_supplies = false;
    ResetProgress();
    g_pending_shop.reset();
    CustomShopEnd();
}

bool QuestHostSave(const fs::path &save_directory) {
    QuestHostSetup();
    const std::string text = SaveJson();
    if (FilesWrite(save_directory / kFileName, text.data(), text.size(), true) != FilesResult::kWritten) {
        std::println(stderr, "quests: could not write {}", (save_directory / kFileName).string());
        return false;
    }
    return true;
}

void QuestHostLoad(const fs::path &save_directory) {
    QuestHostSetup();
    g_pending_shop.reset();
    CustomShopEnd();

    std::ifstream stream(save_directory / kFileName, std::ios::binary);
    if (!stream) {
        ResetProgress();
        return;
    }
    const std::string text{std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
    if (!LoadJson(text)) {
        std::println(stderr, "quests: {} is not a quest file; every quest starts again",
                     (save_directory / kFileName).string());
    }
}

void QuestHostDelete(const fs::path &save_directory) {
    std::error_code error;
    fs::remove(save_directory / kFileName, error);
}

bool QuestHostTakeItemShown(int *event_no) {
    if (g_pending_item_shown < 0) {
        return false;
    }
    EventScriptSetItemGet(g_pending_item_shown);
    g_pending_item_shown = -1;
    *event_no = kEventItemGet;
    return true;
}

bool QuestHostTakeShop(const char *speaker_model, int *shop_no) {
    if (!g_pending_shop) {
        return false;
    }
    ShopSpec spec = std::move(*g_pending_shop);
    g_pending_shop.reset();

    CustomShop shop;
    shop.look = spec.look_of_shop;
    for (const ShopGood &good : spec.goods) {
        shop.goods.emplace_back(good.item, good.price);
    }
    shop.stock = spec.stock;
    if (spec.keeper == Shopkeeper::Speaker && speaker_model != nullptr) {
        shop.keeper = speaker_model;
    }
    // DC_DIALOG_TEST=1 traces who stands behind the counter, beside the dialog framework's test choice.
    if (std::getenv("DC_DIALOG_TEST") != nullptr) {
        std::println(stderr, "quests: shop {}, speaker model {}", spec.look_of_shop,
                     speaker_model != nullptr ? speaker_model : "(none)");
    }
    for (const auto &[line, text] : spec.lines) {
        shop.lines[ToCustomLine(line)] = LocalizeText(text.key, text.english);
    }
    *shop_no = CustomShopBegin(std::move(shop));
    return true;
}

} // namespace dc::quest
