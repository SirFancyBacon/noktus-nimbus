// nlohmann/json (through tags) before the game headers, whose one-letter macros it cannot stand.
#include "combat/hooks.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <format>
#include <functional>
#include <limits>
#include <print>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "enemies/custom.hpp"
#include "enemies/species.hpp"
#include "item/framework.hpp"
#include "item/host.hpp"
#include "platform/mod_report.hpp"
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
                  {.name = "move", .type = "move"},
                  {.name = "step", .type = "move_step"},
                  {.name = "damage", .type = "number"}},
        .output = {{.name = "damage", .type = "number"}},
        .summary = "What a hit on a monster does, after the game's formula and before it's rounded up and taken from its HP.",
    };
}

// The fields hooks share, read from a context's member.
template <class Context>
hooks::FieldAccess<Context> CharacterField(int Context::*member) {
    std::vector<std::string_view> characters(kCharacters.begin(), kCharacters.end());
    characters.emplace_back("item");
    characters.emplace_back("none");
    hooks::FieldAccess<Context> access{
        .field = {.name = "character", .type = "character"}
    };
    // -1 an item's hit; -2 nobody's (a script's damage, game.combat.damage).
    access.text = [member](const Context &context) {
        const int character = context.*member;
        return character >= 0 && character < static_cast<int>(kCharacters.size()) ? std::string(kCharacters[static_cast<std::size_t>(character)])
               : character == -2                                                   ? std::string("none")
                                                                                   : std::string("item");
    };
    access.fits = hooks::OneOf(characters);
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

// The move that made a hit (combat/hits.hpp): its name, "none" where undescribed.
template <class Context>
hooks::FieldAccess<Context> MoveField(hits::Move Context::*member) {
    hooks::FieldAccess<Context> access{
        .field = {.name = "move", .type = "move"}
    };
    access.text = [member](const Context &context) {
        const std::string_view name = hits::MoveName(context.*member);
        return std::string(name.empty() ? "none" : name);
    };
    access.fits = [](const std::string &value) { return value == "none" || hits::MoveNamed(value) ? hooks::Fit::Fits : hooks::Fit::Wrong; };
    return access;
}

template <class Context>
hooks::FieldAccess<Context> SpeciesField(int Context::*member) {
    hooks::FieldAccess<Context> access{
        .field = {.name = "species", .type = "species"},
        .tags = tags::Of::Monster
    };
    access.text = [member](const Context &context) { return context.*member >= 0 ? enemies::SpeciesId(context.*member) : std::string(); };
    // A custom species no loaded pack has is another pack's (said, and left out of the match); a retail one the game lacks is a mistake.
    access.fits = [](const std::string &value) {
        return enemies::SpeciesEntry(value) >= 0         ? hooks::Fit::Fits
               : enemies::CouldBeCustomSpecies(value) ? hooks::Fit::Unknown
                                                       : hooks::Fit::Wrong;
    };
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
                                  .fits = hooks::OneOf(elements)},
        SpeciesField(&MonsterDamage::species),
        hooks::NumberField("hp", &MonsterDamage::hp),
        hooks::NumberField("max_hp", &MonsterDamage::max_hp),
        MoveField(&MonsterDamage::move),
        hooks::WholeNumberField("step", "move_step", &MonsterDamage::step, 0, 99),
        {.field = {.name = "damage", .type = "number"},
                                  .number = [](const MonsterDamage &hit) { return static_cast<double>(hit.damage); },
                                  .set = [](MonsterDamage &hit, double value) {
                                      // Past a float's range the cast would be undefined: the largest float, which is still past any HP.
                                      constexpr double kMost = std::numeric_limits<float>::max();
                                      hit.damage = static_cast<float>(std::clamp(value, -kMost, kMost)); }},
    };
}

hooks::Point<MonsterDamage> g_monster_damage(MonsterDamageDeclared(), MonsterDamageFields());

hooks::Declaration EnemyPoiseDeclared() {
    return {
        .id = "vanilla:combat.enemy_poise",
        .kind = hooks::Kind::Value,
        .input = {{.name = "character", .type = "character"},
                  {.name = "weapon", .type = "item"},
                  {.name = "species", .type = "species"},
                  {.name = "slot", .type = "number"},
                  {.name = "move", .type = "move"},
                  {.name = "step", .type = "move_step"},
                  {.name = "poise", .type = "number"},
                  {.name = "max_poise", .type = "number"},
                  {.name = "damage", .type = "number"}},
        .output = {{.name = "damage", .type = "number"}},
        .summary = "The poise damage a hit deals a monster whose species has poise, as it lands and doesn't kill, before it's taken from the "
                   "meter.",
    };
}

// The most poise damage one hit deals.
constexpr double kMostPoiseDamage = 1000.0;

std::vector<hooks::FieldAccess<EnemyPoise>> EnemyPoiseFields() {
    hooks::FieldAccess<EnemyPoise> damage{
        .field = {.name = "damage", .type = "number"}
    };
    damage.number = [](const EnemyPoise &hit) { return static_cast<double>(hit.damage); };
    damage.set = [](EnemyPoise &hit, double value) { hit.damage = static_cast<float>(std::clamp(value, 0.0, kMostPoiseDamage)); };
    hooks::FieldAccess<EnemyPoise> poise{
        .field = {.name = "poise", .type = "number"}
    };
    poise.number = [](const EnemyPoise &hit) { return static_cast<double>(hit.poise); };
    hooks::FieldAccess<EnemyPoise> max_poise{
        .field = {.name = "max_poise", .type = "number"}
    };
    max_poise.number = [](const EnemyPoise &hit) { return static_cast<double>(hit.max_poise); };
    return {CharacterField(&EnemyPoise::character),
            WeaponField(&EnemyPoise::weapon),
            SpeciesField(&EnemyPoise::species),
            hooks::NumberField("slot", &EnemyPoise::slot),
            MoveField(&EnemyPoise::move),
            hooks::WholeNumberField("step", "move_step", &EnemyPoise::step, 0, 99),
            std::move(poise),
            std::move(max_poise),
            std::move(damage)};
}

hooks::Point<EnemyPoise> g_enemy_poise(EnemyPoiseDeclared(), EnemyPoiseFields());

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
                  {.name = "hp", .type = "number"},
                  {.name = "can_cancel", .type = "flag"}},
        .output = {{.name = "hp", .type = "number"}},
        .cancellable = true,
        .summary = "A monster's HP has come to 0, by a hit, its poison or a script's damage, before the game counts the kill. Cancelled, it lives on with hp "
                   "(at least 1), where can_cancel says the cancel stands (not a boss, a monster whose death runs a program, nor a key "
                   "carrier); after handlers hear the kill once it's counted.",
    };
}

// What a script's before handler sees of a kill, and the HP a cancelled kill leaves (MonsterKillGoesAhead keeps it to 1 to max_hp).
std::vector<hooks::FieldAccess<MonsterKilled>> MonsterKilledFields() {
    const auto words = [](std::string name, std::string type, std::function<std::string(const MonsterKilled &)> seen) {
        hooks::FieldAccess<MonsterKilled> access{
            .field = {.name = std::move(name), .type = std::move(type)}
        };
        access.seen = std::move(seen);
        return access;
    };
    hooks::FieldAccess<MonsterKilled> hp = hooks::NumberField("hp", &MonsterKilled::hp);
    hp.set = [](MonsterKilled &kill, double value) { kill.hp = static_cast<int>(std::lround(std::clamp(value, 0.0, static_cast<double>(std::max(kill.max_hp, 1))))); };
    return {hooks::NumberField("slot", &MonsterKilled::slot),
            words("source", "kill_source", [](const MonsterKilled &kill) { return std::string(kill.poison ? "poison" : kill.script ? "script" : "hit"); }),
            words("character", "character",
                  [](const MonsterKilled &kill) {
                      return kill.character >= 0 && kill.character < static_cast<int>(kCharacters.size()) ? std::string(kCharacters[static_cast<std::size_t>(kill.character)])
                             : kill.character == -1                                                       ? std::string("item")
                                                                                                          : std::string("none");
                  }),
            words("weapon", "item",
                  [](const MonsterKilled &kill) {
                      const item::Def *def = kill.weapon >= 0 ? item::Find(item::Definition(kill.weapon)) : nullptr;
                      return def != nullptr ? def->id : std::string("none");
                  }),
            words("element", "element",
                  [](const MonsterKilled &kill) {
                      return kill.element >= 0 && kill.element < static_cast<int>(item::kWeaponElements.size())
                                 ? std::string(item::kWeaponElements[static_cast<std::size_t>(kill.element)])
                                 : std::string("none");
                  }),
            words("species", "species", [](const MonsterKilled &kill) { return kill.species >= 0 ? enemies::SpeciesId(kill.species) : std::string("none"); }),
            hooks::NumberField("max_hp", &MonsterKilled::max_hp),
            hooks::NumberField("overkill", &MonsterKilled::overkill),
            std::move(hp),
            [] {
                hooks::FieldAccess<MonsterKilled> can_cancel{
                    .field = {.name = "can_cancel", .type = "flag"}
                };
                can_cancel.flag = [](const MonsterKilled &kill) { return kill.can_cancel; };
                return can_cancel;
            }()};
}

hooks::Event<MonsterKilled> g_monster_killed(MonsterKilledDeclared(), MonsterKilledFields());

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
    drop.fits = hooks::OneOf(std::vector<std::string_view>(kDropKinds.begin(), kDropKinds.end()));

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

    hooks::FieldAccess<EnemyDrops> money = hooks::NumberField("money", &EnemyDrops::money);
    money.set = [](EnemyDrops &drops, double value) { drops.money = static_cast<int>(std::lround(std::clamp(value, 0.0, static_cast<double>(kMostMoney)))); };

    return {
        hooks::NumberField("slot", &EnemyDrops::slot),
        SpeciesField(&EnemyDrops::species),
        CharacterField(&EnemyDrops::character),
        WeaponField(&EnemyDrops::weapon),
        std::move(drop),
        hooks::NumberField("rare_roll", &EnemyDrops::rare_roll),
        hooks::NumberField("attachment_roll", &EnemyDrops::attachment_roll),
        hooks::NumberField("attachment_pick_roll", &EnemyDrops::attachment_pick_roll),
        hooks::NumberField("money_roll", &EnemyDrops::money_roll),
        std::move(dropped),
        std::move(money),
    };
}

hooks::Point<EnemyDrops> g_enemy_drops(EnemyDropsDeclared(), EnemyDropsFields());

constexpr std::array<std::string_view, 3> kPlayerHitSources = {"blow", "shot", "other"};
// Kinds 2, 3 and 4 by what the game does with them: 2 knocks down unless running, 3 flinches unless lethal, 4 as 2 with a brief recoil.
constexpr std::array<std::string_view, 3> kPlayerHitKinds = {"knockdown", "flinch", "brief"};
constexpr int                             kFirstHitKind = 2;
constexpr std::array<std::string_view, 2> kGuards = {"open", "guarded"};
constexpr std::array<std::string_view, 3> kGuardTimings = {"none", "held", "perfect"}; // by GuardTiming
constexpr double                          kMostHitAmount = 1000.0; // a hit's stamina cost and poise damage back, at most
// The ticks of immunity a hit taken without a reaction gives (vanilla:combat.player_damage): the only guard against the blow landing
// again, as a monster's blow makes its record afresh each tick of its attack, so at least 10.
constexpr int kLeastImmunity = 10;
constexpr int kMostImmunity = 600;
constexpr std::array<std::string_view, 2> kDamageFormulas = {"defense", "half"};
constexpr int                             kMostPlayerDamage = 32767; // AddNowLife's amount is an s16
constexpr int                             kBlowOwner = 200;          // a monster's blow: owner 200 + 5 * its slot (CMonstorUnit::CheckDmg)
constexpr int                             kBlowOwnerStep = 5;
constexpr int                             kSlots = 16;

hooks::Declaration PlayerDamageDeclared() {
    return {
        .id = "vanilla:combat.player_damage",
        .kind = hooks::Kind::Value,
        .input = {{.name = "character", .type = "party_character"},
                  {.name = "hp", .type = "number"},
                  {.name = "max_hp", .type = "number"},
                  {.name = "slot", .type = "number"},
                  {.name = "species", .type = "species"},
                  {.name = "source", .type = "player_hit_source"},
                  {.name = "hit_kind", .type = "hit_kind"},
                  {.name = "guard", .type = "guard"},
                  {.name = "formula", .type = "damage_formula"},
                  {.name = "attack", .type = "number"},
                  {.name = "defense", .type = "number"},
                  {.name = "incoming", .type = "number"},
                  {.name = "roll", .type = "number"},
                  {.name = "move", .type = "move"},
                  {.name = "action", .type = "monster_action"},
                  {.name = "point", .type = "point"},
                  {.name = "poise", .type = "number"},
                  {.name = "armor", .type = "number"},
                  {.name = "stance", .type = "stance"},
                  {.name = "stamina", .type = "number"},
                  {.name = "guard_ticks", .type = "number"},
                  {.name = "guard_timing", .type = "guard_timing"},
                  {.name = "damage", .type = "number"},
                  {.name = "reaction", .type = "player_reaction"},
                  {.name = "refill", .type = "stamina_refill"},
                  {.name = "immunity", .type = "number"},
                  {.name = "stamina_cost", .type = "number"},
                  {.name = "attacker_poise", .type = "number"}},
        .output = {{.name = "damage", .type = "number"},
                   {.name = "reaction", .type = "player_reaction"},
                   {.name = "refill", .type = "stamina_refill"},
                   {.name = "immunity", .type = "number"},
                   {.name = "stamina_cost", .type = "number"},
                   {.name = "attacker_poise", .type = "number"}},
        .summary = "What a hit on the active character does, after the game's formula and the landing's roll, before it's taken from "
                   "HP: its damage (a guarded hit comes with 0; kept whole, 0 to 32,767), the character's reaction (retail, or none for an "
                   "armoured hit), whether the gauge refills, an armoured hit's immunity, what it takes from the gauge (a guarded hit "
                   "taking more than is left breaks the guard), and the poise damage it deals back to the monster.",
    };
}

// A word field of a fixed list, read from the context by index.
template <class Context, std::size_t N>
hooks::FieldAccess<Context> WordField(std::string name, std::string type, const std::array<std::string_view, N> &words,
                                      std::function<std::size_t(const Context &)> index) {
    hooks::FieldAccess<Context> access{
        .field = {.name = std::move(name), .type = std::move(type)}
    };
    access.text = [&words, index = std::move(index)](const Context &context) {
        const std::size_t at = index(context);
        return at < words.size() ? std::string(words[at]) : std::string();
    };
    access.fits = hooks::OneOf(std::vector<std::string_view>(words.begin(), words.end()));
    return access;
}

std::vector<hooks::FieldAccess<PlayerDamage>> PlayerDamageFields() {
    // Only the party is hit: no thrown item's "item" here.
    hooks::FieldAccess<PlayerDamage> character = WordField<PlayerDamage>(
        "character", "party_character", kCharacters, [](const PlayerDamage &hit) { return static_cast<std::size_t>(hit.character); });
    hooks::FieldAccess<PlayerDamage> source = WordField<PlayerDamage>("source", "player_hit_source", kPlayerHitSources,
                                                                      [](const PlayerDamage &hit) { return static_cast<std::size_t>(hit.source); });
    hooks::FieldAccess<PlayerDamage> hit_kind = WordField<PlayerDamage>(
        "hit_kind", "hit_kind", kPlayerHitKinds, [](const PlayerDamage &hit) { return static_cast<std::size_t>(hit.kind - kFirstHitKind); });
    hooks::FieldAccess<PlayerDamage> guard =
        WordField<PlayerDamage>("guard", "guard", kGuards, [](const PlayerDamage &hit) { return static_cast<std::size_t>(hit.guarded ? 1 : 0); });
    hooks::FieldAccess<PlayerDamage> formula = WordField<PlayerDamage>("formula", "damage_formula", kDamageFormulas,
                                                                       [](const PlayerDamage &hit) { return static_cast<std::size_t>(hit.halves ? 1 : 0); });
    // A frame's name, any: a model's points are its own.
    hooks::FieldAccess<PlayerDamage> point{
        .field = {.name = "point", .type = "point"}
    };
    point.text = [](const PlayerDamage &hit) { return hit.point.empty() ? std::string("none") : hit.point; };
    point.fits = [](const std::string &) { return hooks::Fit::Fits; };
    // The reaction (retail's, or none) and the gauge's refill (full, or kept), each a word a rule sets.
    const auto word = [](std::string name, std::string type, std::string_view yes, std::string_view no, bool PlayerDamage::*member) {
        hooks::FieldAccess<PlayerDamage> access{
            .field = {.name = std::move(name), .type = std::move(type)}
        };
        access.text = [member, yes, no](const PlayerDamage &hit) { return std::string(hit.*member ? yes : no); };
        access.fits = hooks::OneOf({yes, no});
        access.set_id = [member, yes](PlayerDamage &hit, const std::string &value) { hit.*member = value == yes; };
        return access;
    };
    hooks::FieldAccess<PlayerDamage> reaction = word("reaction", "player_reaction", "retail", "none", &PlayerDamage::react);
    hooks::FieldAccess<PlayerDamage> refill = word("refill", "stamina_refill", "full", "keep", &PlayerDamage::refill);
    // Whether an armor window is live (armor above 0), as a word rules match: rules don't compare numbers.
    hooks::FieldAccess<PlayerDamage> stance{
        .field = {.name = "stance", .type = "stance"}
    };
    stance.text = [](const PlayerDamage &hit) { return std::string(hit.armor > 0.0f ? "armored" : "open"); };
    stance.fits = hooks::OneOf({"armored", "open"});
    hooks::FieldAccess<PlayerDamage> immunity = hooks::NumberField("immunity", &PlayerDamage::immunity);
    immunity.set = [](PlayerDamage &hit, double value) { hit.immunity = static_cast<int>(std::lround(std::clamp(value, static_cast<double>(kLeastImmunity), static_cast<double>(kMostImmunity)))); };
    hooks::FieldAccess<PlayerDamage> timing = WordField<PlayerDamage>("guard_timing", "guard_timing", kGuardTimings,
                                                                      [](const PlayerDamage &hit) { return static_cast<std::size_t>(hit.timing); });
    // A number output held to 0 to 1000, as set.
    const auto amount = [](std::string name, float PlayerDamage::*member) {
        hooks::FieldAccess<PlayerDamage> access = hooks::NumberField(std::move(name), member);
        access.set = [member](PlayerDamage &hit, double value) { hit.*member = static_cast<float>(std::clamp(value, 0.0, kMostHitAmount)); };
        return access;
    };
    hooks::FieldAccess<PlayerDamage> damage = hooks::NumberField("damage", &PlayerDamage::damage);
    damage.set = [](PlayerDamage &hit, double value) {
        hit.damage = static_cast<int>(std::lround(std::clamp(value, 0.0, static_cast<double>(kMostPlayerDamage))));
    };
    return {std::move(character),
            hooks::NumberField("hp", &PlayerDamage::hp),
            hooks::NumberField("max_hp", &PlayerDamage::max_hp),
            hooks::NumberField("slot", &PlayerDamage::slot),
            SpeciesField(&PlayerDamage::species),
            std::move(source),
            std::move(hit_kind),
            std::move(guard),
            std::move(formula),
            hooks::NumberField("attack", &PlayerDamage::attack),
            hooks::NumberField("defense", &PlayerDamage::defense),
            hooks::NumberField("incoming", &PlayerDamage::incoming),
            hooks::NumberField("roll", &PlayerDamage::roll),
            MoveField(&PlayerDamage::move),
            hooks::WholeNumberField("action", "monster_action", &PlayerDamage::action, -1, 255),
            std::move(point),
            hooks::NumberField("poise", &PlayerDamage::poise),
            hooks::NumberField("armor", &PlayerDamage::armor),
            std::move(stance),
            hooks::NumberField("stamina", &PlayerDamage::stamina),
            hooks::NumberField("guard_ticks", &PlayerDamage::guard_ticks),
            std::move(timing),
            std::move(damage),
            std::move(reaction),
            std::move(refill),
            std::move(immunity),
            amount("stamina_cost", &PlayerDamage::stamina_cost),
            amount("attacker_poise", &PlayerDamage::attacker_poise)};
}

hooks::Point<PlayerDamage> g_player_damage(PlayerDamageDeclared(), PlayerDamageFields());

constexpr std::array<std::string_view, 2> kStaminaKinds = {"needs", "cost"};
constexpr double                          kMostStamina = 100.0;

hooks::Declaration StaminaCostDeclared() {
    return {
        .id = "vanilla:player.stamina_cost",
        .kind = hooks::Kind::Value,
        .input = {{.name = "character", .type = "party_character"},
                  {.name = "weapon", .type = "item"},
                  {.name = "action", .type = "player_action"},
                  {.name = "move", .type = "move"},
                  {.name = "step", .type = "move_step"},
                  {.name = "gauge", .type = "number"},
                  {.name = "kind", .type = "stamina_kind"},
                  {.name = "amount", .type = "number"}},
        .output = {{.name = "amount", .type = "number"}},
        .summary = "What the active character's action needs of the action gauge to start or go on (kind needs), or takes from it (kind cost), "
                   "where the game checks or spends it.",
    };
}

std::vector<hooks::FieldAccess<StaminaCost>> StaminaCostFields() {
    hooks::FieldAccess<StaminaCost> character = WordField<StaminaCost>("character", "party_character", kCharacters,
                                                                       [](const StaminaCost &ask) { return static_cast<std::size_t>(ask.character); });
    hooks::FieldAccess<StaminaCost> kind =
        WordField<StaminaCost>("kind", "stamina_kind", kStaminaKinds, [](const StaminaCost &ask) { return static_cast<std::size_t>(ask.cost ? 1 : 0); });
    hooks::FieldAccess<StaminaCost> gauge{
        .field = {.name = "gauge", .type = "number"}
    };
    gauge.number = [](const StaminaCost &ask) { return static_cast<double>(ask.gauge); };
    hooks::FieldAccess<StaminaCost> amount{
        .field = {.name = "amount", .type = "number"}
    };
    amount.number = [](const StaminaCost &ask) { return static_cast<double>(ask.amount); };
    amount.set = [](StaminaCost &ask, double value) { ask.amount = static_cast<float>(std::clamp(value, 0.0, kMostStamina)); };
    return {std::move(character),
            WeaponField(&StaminaCost::weapon),
            hooks::WholeNumberField("action", "player_action", &StaminaCost::action, 0, 255),
            MoveField(&StaminaCost::move),
            hooks::WholeNumberField("step", "move_step", &StaminaCost::step, 0, 99),
            std::move(gauge),
            std::move(kind),
            std::move(amount)};
}

hooks::Point<StaminaCost> g_stamina_cost(StaminaCostDeclared(), StaminaCostFields());

hooks::Declaration StaminaRegenDeclared() {
    return {
        .id = "vanilla:player.stamina_regen",
        .kind = hooks::Kind::Value,
        .input = {{.name = "character", .type = "party_character"},
                  {.name = "weapon", .type = "item"},
                  {.name = "speed", .type = "number"},
                  {.name = "gauge", .type = "number"},
                  {.name = "guard", .type = "guard"},
                  {.name = "gain", .type = "number"}},
        .output = {{.name = "gain", .type = "number"}},
        .summary = "What the action gauge refills by this tick in a dungeon, while it's under 100.",
    };
}

std::vector<hooks::FieldAccess<StaminaRegen>> StaminaRegenFields() {
    hooks::FieldAccess<StaminaRegen> character = WordField<StaminaRegen>("character", "party_character", kCharacters,
                                                                         [](const StaminaRegen &regen) { return static_cast<std::size_t>(regen.character); });
    hooks::FieldAccess<StaminaRegen> gauge{
        .field = {.name = "gauge", .type = "number"}
    };
    gauge.number = [](const StaminaRegen &regen) { return static_cast<double>(regen.gauge); };
    hooks::FieldAccess<StaminaRegen> guard =
        WordField<StaminaRegen>("guard", "guard", kGuards, [](const StaminaRegen &regen) { return static_cast<std::size_t>(regen.guarding ? 1 : 0); });
    hooks::FieldAccess<StaminaRegen> gain{
        .field = {.name = "gain", .type = "number"}
    };
    gain.number = [](const StaminaRegen &regen) { return static_cast<double>(regen.gain); };
    gain.set = [](StaminaRegen &regen, double value) { regen.gain = static_cast<float>(std::clamp(value, 0.0, kMostStamina)); };
    return {std::move(character), WeaponField(&StaminaRegen::weapon), hooks::NumberField("speed", &StaminaRegen::speed), std::move(gauge), std::move(guard),
            std::move(gain)};
}

hooks::Point<StaminaRegen> g_stamina_regen(StaminaRegenDeclared(), StaminaRegenFields());

} // namespace

hooks::Point<MonsterDamage> &MonsterDamageHook() {
    return g_monster_damage;
}

hooks::Point<EnemyPoise> &EnemyPoiseHook() {
    return g_enemy_poise;
}

hooks::Point<StaminaCost> &StaminaCostHook() {
    return g_stamina_cost;
}

float RunStaminaCost(StaminaCost ask) {
    const float before = ask.amount;
    g_stamina_cost.Run(ask);
    return std::isfinite(ask.amount) ? std::clamp(ask.amount, 0.0f, static_cast<float>(kMostStamina)) : before;
}

hooks::Point<StaminaRegen> &StaminaRegenHook() {
    return g_stamina_regen;
}

float RunStaminaRegen(StaminaRegen regen) {
    const float before = regen.gain;
    g_stamina_regen.Run(regen);
    return std::isfinite(regen.gain) ? std::clamp(regen.gain, 0.0f, static_cast<float>(kMostStamina)) : before;
}

float RunEnemyPoise(EnemyPoise hit) {
    const float before = hit.damage;
    g_enemy_poise.Run(hit);
    return std::isfinite(hit.damage) ? std::clamp(hit.damage, 0.0f, static_cast<float>(kMostPoiseDamage)) : before;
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
    // A death the story or the floor waits on goes ahead: cancelled, a boss or a key carrier would never die.
    if (!kill.can_cancel) {
        // Said once, as long as the mod report holds it.
        const std::string text = std::format("{}: a cancel of a boss's death, a death that runs a program or a key carrier's is refused; the kill goes ahead",
                                             g_monster_killed.Declared().id);
        const auto       &entries = platform::mod_report::Entries();
        if (std::ranges::none_of(entries, [&text](const platform::mod_report::Entry &entry) { return entry.message == text; })) {
            std::println(stderr, "hooks: {}", text);
            platform::mod_report::Add(platform::mod_report::Kind::Problem, g_monster_killed.Declared().id, text);
        }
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
    // Only the outputs come back. A key the floor needs isn't the handlers' to take; an item no pack has (or a save's
    // placeholder for one) leaves retail's.
    if (drops.drop != DropKind::Key && (told.item < 0 || (item::Find(told.item) != nullptr && !item::IsOrphan(told.item)))) {
        drops.item = told.item < 0 ? -1 : told.item;
    }
    drops.money = std::clamp(told.money, 0, kMostMoney);
}

DropsPlaced WhatDropsPlace(const EnemyDrops &game, const EnemyDrops &left) {
    return {.stack = left.item != -1 && left.item == game.item && (game.drop == DropKind::Key || game.drop == DropKind::Rare),
            .money = left.money > 0 || (game.drop == DropKind::Money && left.money == game.money)};
}

hooks::Point<PlayerDamage> &PlayerDamageHook() {
    return g_player_damage;
}

int RunPlayerDamage(PlayerDamage hit) {
    return RunPlayerHit(std::move(hit)).damage;
}

PlayerHitAnswer RunPlayerHit(PlayerDamage hit) {
    g_player_damage.Run(hit);
    // Checked again for a handler that set the numbers itself rather than through a rule.
    const auto amount = [](float value) { return std::isfinite(value) ? std::clamp(value, 0.0f, static_cast<float>(kMostHitAmount)) : 0.0f; };
    return {.damage = std::clamp(hit.damage, 0, kMostPlayerDamage),
            .react = hit.react,
            .refill = hit.refill,
            .immunity = std::clamp(hit.immunity, kLeastImmunity, kMostImmunity),
            .stamina_cost = amount(hit.stamina_cost),
            .attacker_poise = amount(hit.attacker_poise)};
}

PlayerHitFrom PlayerHitFromRecord(int owner, int monster_no) {
    // A blow's owner is one CheckDmg made; the game's own (owner - 200) / 5 would take 196 to 199 for slot 0 as well.
    if (owner >= kBlowOwner && owner < kBlowOwner + kBlowOwnerStep * kSlots) {
        return {.source = PlayerHitSource::Blow, .slot = (owner - kBlowOwner) / kBlowOwnerStep};
    }
    if (owner == -1 && monster_no >= 0 && monster_no < kSlots) {
        return {.source = PlayerHitSource::Shot, .slot = monster_no};
    }
    return {};
}

bool PlayerHitGuarded(int kind, int action_no, bool guard_phase) {
    constexpr int kFullGuard = 9; // the held guard's action_no, which the game's kind 3 branch tests (kept after the guard ends)
    if (kind == 3) {
        return action_no == kFullGuard;
    }
    return (kind == 2 || kind == 4) && guard_phase;
}

int SettledHp(int hp, int next_hp, int life_step) {
    return life_step != 0 ? next_hp : hp;
}

} // namespace dc::combat
