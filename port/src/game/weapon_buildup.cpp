#include "weapon_buildup.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <vector>

#include "app/gameloop.hpp"
#include "battlemenu.hpp"
#include "item/buildup.hpp"
#include "item/hooks.hpp"
#include "item/host.hpp"
#include "itemdata.hpp"
#include "menu_draw.hpp"
#include "menu_dungeon.hpp"
#include "menu_inventory.hpp"
#include "menu_save.hpp"
#include "shop.hpp"

namespace dc::game {

namespace {

// A non-negative requirement is a minimum; a negative one is a maximum of its magnitude.
int BuildMenuCompVolume(char requirement, char value) {
    if (requirement >= 0) {
        return value >= requirement ? 1 : 0;
    }

    requirement = static_cast<char>(-requirement);
    return requirement < value ? 0 : 1;
}

int BuildMenuCompVolume(short requirement, short value) {
    if (requirement >= 0) {
        return value >= requirement ? 1 : 0;
    }

    requirement = static_cast<short>(-requirement);
    return requirement < value ? 0 : 1;
}


// Port: the target's own values a link takes its needs from, as WepDataListToHaveCopy copies them, without that copy's draw of a
// new weapon's Durable or Fragile, which no need reads: the build-up page asked for it several times a frame, stirring rand() for
// the rest of the game (docs/DECISIONS.md).
void TargetValues(int weapon_no, WEAPON_HAVE *target) {
    if (weapon_no <= 0) {
        return;
    }

    if (weapon_no < ITEM_ATTACH_START) {
        weapon_no += 0x100;
    }

    const WEAPON_DATA *data = GetWeaponData(weapon_no);
    if (data == nullptr) {
        return;
    }

    target->item_no = weapon_no;
    target->attack = data->attack;
    target->magic = data->magic;

    for (int i = 0; i < 5; i++) {
        target->elem[i] = data->elem[i];
    }

    for (int monster = 0; monster < 10; monster++) {
        target->vs_monster[monster] = data->vs_monster[monster];
    }
}

// Whether a held weapon meets a link's needs: each stated one, and each unstated one as the target's own value where the
// link takes them from it, compared as retail's CompareBuildUpModelData2 compares them (attack and magic 16-bit,
// elements and families 8-bit). Retail's Mardan rule counts the fish caught alone.
bool MeetsNeeds(const item::BuildUpLink &link, WEAPON_HAVE *weapon) {
    const item::BuildUpNeeds &needs = link.needs;
    if (needs.mardan_caught && GetFishMardanGarayanNum() < *needs.mardan_caught) {
        return false;
    }

    WEAPON_HAVE target{};
    if (needs.from_target) {
        TargetValues(link.into, &target);
    }

    WEAPON_HAVE held_values;
    WeaponAllValueSet(weapon, &held_values, 1);

    const auto required = [&needs](const std::optional<int> &stated, int target_value) -> std::optional<int> {
        return stated ? stated : (needs.from_target ? std::optional<int>(target_value) : std::nullopt);
    };

    const std::array<std::optional<int>, 2> required_status = {required(needs.attack, target.attack), required(needs.magic, target.magic)};
    const std::array<s16, 2>                held_status = {held_values.attack, held_values.magic};
    for (std::size_t i = 0; i < required_status.size(); i++) {
        if (required_status[i] && !BuildMenuCompVolume(static_cast<short>(*required_status[i]), held_status[i])) {
            return false;
        }
    }

    for (std::size_t i = 0; i < needs.elements.size(); i++) {
        const std::optional<int> requirement = required(needs.elements[i], target.elem[i]);
        if (requirement && !BuildMenuCompVolume(static_cast<char>(*requirement), static_cast<char>(held_values.elem[i]))) {
            return false;
        }
    }

    for (std::size_t i = 0; i < needs.families.size(); i++) {
        const std::optional<int> requirement = required(needs.families[i], target.vs_monster[i]);
        if (requirement && !BuildMenuCompVolume(static_cast<char>(*requirement), held_values.vs_monster[i])) {
            return false;
        }
    }

    return true;
}

// vanilla:weapon.can_build_up's answers for a weapon as it was asked: kept while the weapon, the Mardan count, the game's own answers
// and the handlers stay as they are and the menu goes on asking each frame (it asks several times a frame), asked afresh once any
// changes or the asking stops for a frame.
struct Asked {
    WEAPON_HAVE                   weapon{};
    int                           mardan = 0;
    std::uint64_t                 signature = 0;
    std::int64_t                  frame = -1;
    std::vector<WEP_BUILDUP_INFO> game;
    std::vector<WEP_BUILDUP_INFO> choices;
};

bool SameChoices(const std::vector<WEP_BUILDUP_INFO> &a, const std::vector<WEP_BUILDUP_INFO> &b) {
    return std::ranges::equal(a, b, [](const WEP_BUILDUP_INFO &x, const WEP_BUILDUP_INFO &y) { return x.weapon_no == y.weapon_no && x.enabled == y.enabled; });
}
std::array<std::optional<Asked>, 4> g_asked;

std::vector<WEP_BUILDUP_INFO> AskedChoices(const WEAPON_HAVE &weapon, std::vector<WEP_BUILDUP_INFO> choices) {
    const std::int64_t  frame = app::GameFrameCount();
    const int           mardan = GetFishMardanGarayanNum();
    const std::uint64_t signature = item::BuildUpAllowedHook().Signature();
    std::optional<Asked> *oldest = &g_asked[0];
    for (std::optional<Asked> &asked : g_asked) {
        if (asked && asked->frame >= frame - 1 && asked->mardan == mardan && asked->signature == signature &&
            std::memcmp(&asked->weapon, &weapon, sizeof(WEAPON_HAVE)) == 0 && SameChoices(asked->game, choices)) {
            asked->frame = frame;
            return asked->choices;
        }
        if (!asked || (*oldest && asked->frame < (*oldest)->frame)) {
            oldest = &asked;
        }
    }

    std::vector<WEP_BUILDUP_INFO> game = choices;
    const int                     character = item::WeaponOwner(weapon.item_no);
    for (WEP_BUILDUP_INFO &choice : choices) {
        choice.enabled = static_cast<s16>(item::BuildUpAllowedAnswer(weapon.item_no, choice.weapon_no, character, weapon.level, choice.enabled != 0) ? 1 : 0);
    }

    *oldest = Asked{.weapon = weapon, .mardan = mardan, .signature = signature, .frame = frame, .game = std::move(game), .choices = choices};
    return choices;
}

} // namespace

int IsLastWeapon(int weapon_no) {
    return item::TraitsOf(weapon_no).last_form ? 1 : 0;
}

int IsNotBuildUpWeapon(int weapon_no) {
    if (weapon_no < ITEM_WEAPON_START) {
        return 1;
    }

    return item::BuildUpLinks(weapon_no).empty() ? 1 : 0;
}

void SetWeaponBuildValue(WEAPON_HAVE *weapon, int destination_no) {
    const WEAPON_DATA *destination = GetWeaponData(destination_no);

    weapon->endurance = std::max(weapon->endurance, destination->endurance);
    weapon->speed = std::max(weapon->speed, destination->speed);
    weapon->durability = std::max(weapon->durability, destination->durability);
}

std::vector<WEP_BUILDUP_INFO> BuildUpChoices(WEAPON_HAVE *weapon) {
    std::vector<WEP_BUILDUP_INFO> choices;
    if (weapon == nullptr) {
        return choices;
    }

    for (const item::BuildUpLink &link : item::BuildUpLinks(weapon->item_no)) {
        choices.push_back({.weapon_no = static_cast<s16>(link.into), .enabled = static_cast<s16>(MeetsNeeds(link, weapon) ? 1 : 0)});
    }

    // Port: packs may allow or refuse each (vanilla:weapon.can_build_up), asked once while the weapon stays as it is.
    if (!choices.empty() && item::BuildUpAllowedHook().Active()) {
        return AskedChoices(*weapon, std::move(choices));
    }

    return choices;
}

} // namespace dc::game
