// nlohmann/json (through tags) before the game headers, whose one-letter macros it cannot stand.
#include "combat/hooks.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "enemies/species.hpp"
#include "item/framework.hpp"
#include "item/host.hpp"
#include "tags/tags.hpp"

namespace dc::combat {

namespace {

constexpr std::array<std::string_view, 6> kCharacters = {"toan", "xiao", "goro", "ruby", "ungaga", "osmond"};

hooks::Declaration MonsterDamageDeclared() {
    return {
        .id = "vanilla:combat.monster_damage",
        .kind = hooks::Kind::Value,
        .input = {{.name = "character", .type = "character"},
                  {.name = "weapon", .type = "item"},
                  {.name = "element", .type = "element"},
                  {.name = "species", .type = "species"},
                  {.name = "hp", .type = "number"},
                  {.name = "max_hp", .type = "number"},
                  {.name = "damage", .type = "number"}},
        .output = {{.name = "damage", .type = "number"}},
        .summary = "What a hit on a monster does, after the game's formula and before it's rounded up and taken from its HP.",
    };
}

// A match value among a fixed list of words.
std::function<hooks::Fit(const std::string &)> OneOf(std::vector<std::string_view> words) {
    return [words = std::move(words)](const std::string &value) { return std::ranges::contains(words, value) ? hooks::Fit::Fits : hooks::Fit::Wrong; };
}

// The fields hooks share, read from a context's member.
template <class Context>
hooks::FieldAccess<Context> CharacterField(int Context::*member) {
    std::vector<std::string_view> characters(kCharacters.begin(), kCharacters.end());
    characters.emplace_back("item");
    hooks::FieldAccess<Context> access{
        .field = {.name = "character", .type = "character"}
    };
    access.text = [member](const Context &context) {
        const int character = context.*member;
        return character >= 0 && character < static_cast<int>(kCharacters.size()) ? std::string(kCharacters[static_cast<std::size_t>(character)]) : std::string("item");
    };
    access.fits = OneOf(characters);
    return access;
}

template <class Context>
hooks::FieldAccess<Context> WeaponField(int Context::*member) {
    hooks::FieldAccess<Context> access{
        .field = {.name = "weapon", .type = "item"},
        .tags = tags::Of::Item
    };
    access.text = [member](const Context &context) {
        const item::Def *def = context.*member >= 0 ? item::Find(context.*member) : nullptr;
        return def != nullptr ? def->id : std::string();
    };
    access.fits = [](const std::string &value) {
        if (!item::ValidId(value)) {
            return hooks::Fit::Wrong;
        }
        const item::Def *def = item::Find(value);
        if (def == nullptr) {
            return hooks::Fit::Unknown;
        }
        return def->Has<item::Weapon>() ? hooks::Fit::Fits : hooks::Fit::Wrong;
    };
    return access;
}

template <class Context>
hooks::FieldAccess<Context> SpeciesField(int Context::*member) {
    hooks::FieldAccess<Context> access{
        .field = {.name = "species", .type = "species"},
        .tags = tags::Of::Monster
    };
    access.text = [member](const Context &context) { return context.*member >= 0 ? enemies::SpeciesId(context.*member) : std::string(); };
    // Packs add no species, so one the game lacks is a mistake, not another pack's.
    access.fits = [](const std::string &value) { return enemies::SpeciesEntry(value) >= 0 ? hooks::Fit::Fits : hooks::Fit::Wrong; };
    return access;
}

template <class Context, class Number>
hooks::FieldAccess<Context> NumberField(std::string name, Number Context::*member) {
    hooks::FieldAccess<Context> access{
        .field = {.name = std::move(name), .type = "number"}
    };
    access.number = [member](const Context &context) { return static_cast<double>(context.*member); };
    return access;
}

std::vector<hooks::FieldAccess<MonsterDamage>> MonsterDamageFields() {
    std::vector<std::string_view> elements(item::kWeaponElements.begin(), item::kWeaponElements.end());
    elements.emplace_back("none");
    return {
        CharacterField(&MonsterDamage::character),
        WeaponField(&MonsterDamage::weapon),
        {.field = {.name = "element", .type = "element"},
                                  .text =
             [](const MonsterDamage &hit) {
                 return hit.element >= 0 && hit.element < static_cast<int>(item::kWeaponElements.size())
                            ? std::string(item::kWeaponElements[static_cast<std::size_t>(hit.element)])
                            : std::string("none");
             },
                                  .fits = OneOf(elements)},
        SpeciesField(&MonsterDamage::species),
        NumberField("hp", &MonsterDamage::hp),
        NumberField("max_hp", &MonsterDamage::max_hp),
        {.field = {.name = "damage", .type = "number"},
                                  .number = [](const MonsterDamage &hit) { return static_cast<double>(hit.damage); },
                                  .set = [](MonsterDamage &hit, double value) { hit.damage = static_cast<float>(value); }},
    };
}

hooks::Point<MonsterDamage> g_monster_damage(MonsterDamageDeclared(), MonsterDamageFields());

hooks::Declaration MonsterKilledDeclared() {
    return {
        .id = "vanilla:combat.monster_killed",
        .kind = hooks::Kind::Event,
        .input = {{.name = "slot", .type = "number"},
                  {.name = "source", .type = "kill_source"},
                  {.name = "character", .type = "character"},
                  {.name = "weapon", .type = "item"},
                  {.name = "element", .type = "element"},
                  {.name = "species", .type = "species"},
                  {.name = "max_hp", .type = "number"},
                  {.name = "overkill", .type = "number"},
                  {.name = "hp", .type = "number"}},
        .output = {{.name = "hp", .type = "number"}},
        .cancellable = true,
        .summary = "A monster's HP has come to 0, by a hit or its poison, before the game counts the kill. Cancelled, it lives on with hp "
                   "(at least 1); after handlers hear the kill once it's counted.",
    };
}

hooks::Event<MonsterKilled> g_monster_killed(MonsterKilledDeclared());

constexpr std::array<std::string_view, 5> kDropKinds = {"none", "key", "rare", "attachment", "money"};
constexpr int                             kMostMoney = 0xFFFF; // the wallet's most (the dungeon loop's pick-up)

hooks::Declaration EnemyDropsDeclared() {
    return {
        .id = "vanilla:enemy.drops",
        .kind = hooks::Kind::Value,
        .input = {{.name = "slot", .type = "number"},
                  {.name = "species", .type = "species"},
                  {.name = "character", .type = "character"},
                  {.name = "weapon", .type = "item"},
                  {.name = "drop", .type = "drop_kind"},
                  {.name = "rare_roll", .type = "number"},
                  {.name = "attachment_roll", .type = "number"},
                  {.name = "attachment_pick_roll", .type = "number"},
                  {.name = "money_roll", .type = "number"},
                  {.name = "item", .type = "item_or_none"},
                  {.name = "money", .type = "number"}},
        .output = {{.name = "item", .type = "item_or_none"}, {.name = "money", .type = "number"}},
        .summary = "What a monster's death leaves on the floor, after the game's rolls (each given, -1 where not made) and before anything "
                   "is placed: an item (or none) and money, both of which may drop. A key the monster drops stays.",
    };
}

std::vector<hooks::FieldAccess<EnemyDrops>> EnemyDropsFields() {
    hooks::FieldAccess<EnemyDrops> drop{
        .field = {.name = "drop", .type = "drop_kind"}
    };
    drop.text = [](const EnemyDrops &drops) { return std::string(kDropKinds[static_cast<std::size_t>(drops.drop)]); };
    drop.fits = OneOf(std::vector<std::string_view>(kDropKinds.begin(), kDropKinds.end()));

    hooks::FieldAccess<EnemyDrops> dropped{
        .field = {.name = "item", .type = "item_or_none"},
        .tags = tags::Of::Item
    };
    dropped.text = [](const EnemyDrops &drops) {
        if (drops.item < 0) {
            return std::string("none");
        }
        const item::Def *def = item::Find(drops.item);
        return def != nullptr ? def->id : std::string();
    };
    dropped.fits = [](const std::string &value) {
        if (value == "none") {
            return hooks::Fit::Fits;
        }
        if (!item::ValidId(value)) {
            return hooks::Fit::Wrong;
        }
        return item::Find(value) != nullptr ? hooks::Fit::Fits : hooks::Fit::Unknown;
    };
    dropped.set_id = [](EnemyDrops &drops, const std::string &value) {
        const item::Def *def = value == "none" ? nullptr : item::Find(value);
        drops.item = def != nullptr ? def->number : -1;
    };

    hooks::FieldAccess<EnemyDrops> money = NumberField("money", &EnemyDrops::money);
    money.set = [](EnemyDrops &drops, double value) { drops.money = static_cast<int>(std::lround(std::clamp(value, 0.0, static_cast<double>(kMostMoney)))); };

    return {
        NumberField("slot", &EnemyDrops::slot),
        SpeciesField(&EnemyDrops::species),
        CharacterField(&EnemyDrops::character),
        WeaponField(&EnemyDrops::weapon),
        std::move(drop),
        NumberField("rare_roll", &EnemyDrops::rare_roll),
        NumberField("attachment_roll", &EnemyDrops::attachment_roll),
        NumberField("attachment_pick_roll", &EnemyDrops::attachment_pick_roll),
        NumberField("money_roll", &EnemyDrops::money_roll),
        std::move(dropped),
        std::move(money),
    };
}

hooks::Point<EnemyDrops> g_enemy_drops(EnemyDropsDeclared(), EnemyDropsFields());

} // namespace

hooks::Point<MonsterDamage> &MonsterDamageHook() {
    return g_monster_damage;
}

float RunMonsterDamage(MonsterDamage hit, int &immune) {
    const float before = hit.damage;
    g_monster_damage.Run(hit);
    // A handler's number that isn't one leaves retail's.
    const float damage = std::isfinite(hit.damage) ? std::max(hit.damage, 0.0f) : before;
    // The "no damage" mark follows only a crossing the handlers made: retail also marks some hits that do damage (an item's whose
    // poison or slow didn't take), which keep their mark.
    if (before <= 0.0f && damage > 0.0f) {
        immune = 0;
    } else if (before > 0.0f && damage <= 0.0f) {
        immune = 1;
    }
    return damage;
}

hooks::Event<MonsterKilled> &MonsterKilledHook() {
    return g_monster_killed;
}

bool MonsterKillGoesAhead(MonsterKilled &kill) {
    kill.hp = 0;
    kill.cancelled = false;
    MonsterKilled told = kill;
    g_monster_killed.RunBefore(told);
    // Only the outputs come back (hp, and the cancel): what the kill was stays the game's.
    if (!told.cancelled) {
        return true;
    }
    // Cancelled: it keeps at least 1 HP, and no more than its most.
    kill.cancelled = true;
    kill.hp = std::clamp(told.hp, 1, std::max(kill.max_hp, 1));
    g_monster_killed.RunCancelled(kill);
    return false;
}

void MonsterWasKilled(const MonsterKilled &kill) {
    g_monster_killed.RunAfter(kill);
}

hooks::Point<EnemyDrops> &EnemyDropsHook() {
    return g_enemy_drops;
}

void RunEnemyDrops(EnemyDrops &drops) {
    EnemyDrops told = drops;
    g_enemy_drops.Run(told);
    // Only the outputs come back. A key the floor needs isn't the handlers' to take; an item no pack has leaves retail's.
    if (drops.drop != DropKind::Key && (told.item < 0 || item::Find(told.item) != nullptr)) {
        drops.item = told.item < 0 ? -1 : told.item;
    }
    drops.money = std::clamp(told.money, 0, kMostMoney);
}

DropsPlaced WhatDropsPlace(const EnemyDrops &game, const EnemyDrops &left) {
    return {.stack = left.item != -1 && left.item == game.item && (game.drop == DropKind::Key || game.drop == DropKind::Rare),
            .money = left.money > 0 || (game.drop == DropKind::Money && left.money == game.money)};
}

} // namespace dc::combat
