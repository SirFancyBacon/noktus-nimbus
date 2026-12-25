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

std::vector<hooks::FieldAccess<MonsterDamage>> MonsterDamageFields() {
    std::vector<std::string_view> characters(kCharacters.begin(), kCharacters.end());
    characters.emplace_back("item");
    std::vector<std::string_view> elements(item::kWeaponElements.begin(), item::kWeaponElements.end());
    elements.emplace_back("none");
    return {
        {.field = {.name = "character", .type = "character"},
         .text =
             [](const MonsterDamage &hit) {
                 return hit.character >= 0 && hit.character < static_cast<int>(kCharacters.size()) ? std::string(kCharacters[static_cast<std::size_t>(hit.character)])
                                                                                                   : std::string("item");
             },
         .fits = OneOf(characters)},
        {.field = {.name = "weapon", .type = "item"},
         .tags = tags::Of::Item,
         .text =
             [](const MonsterDamage &hit) {
                 const item::Def *def = hit.weapon >= 0 ? item::Find(hit.weapon) : nullptr;
                 return def != nullptr ? def->id : std::string();
             },
         .fits =
             [](const std::string &value) {
                 if (!item::ValidId(value)) {
                     return hooks::Fit::Wrong;
                 }
                 const item::Def *def = item::Find(value);
                 return def == nullptr ? hooks::Fit::Unknown : def->Has<item::Weapon>() ? hooks::Fit::Fits
                                                                                        : hooks::Fit::Wrong;
             }},
        {.field = {.name = "element", .type = "element"},
         .text =
             [](const MonsterDamage &hit) {
                 return hit.element >= 0 && hit.element < static_cast<int>(item::kWeaponElements.size())
                            ? std::string(item::kWeaponElements[static_cast<std::size_t>(hit.element)])
                            : std::string("none");
             },
         .fits = OneOf(elements)},
        {.field = {.name = "species", .type = "species"},
         .tags = tags::Of::Monster,
         .text = [](const MonsterDamage &hit) { return hit.species >= 0 ? enemies::SpeciesId(hit.species) : std::string(); },
         // Packs add no species, so one the game lacks is a mistake, not another pack's.
         .fits = [](const std::string &value) { return enemies::SpeciesEntry(value) >= 0 ? hooks::Fit::Fits : hooks::Fit::Wrong; }},
        {.field = {.name = "hp", .type = "number"}, .number = [](const MonsterDamage &hit) { return static_cast<double>(hit.hp); }},
        {.field = {.name = "max_hp", .type = "number"}, .number = [](const MonsterDamage &hit) { return static_cast<double>(hit.max_hp); }},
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

} // namespace dc::combat
