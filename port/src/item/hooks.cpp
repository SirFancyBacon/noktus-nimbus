#include "item/hooks.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <optional>
#include <print>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "btitem.hpp"
#include "dngstatusdata.hpp"
#include "dun/gameloop.hpp"
#include "item/framework.hpp"
#include "item/host.hpp"
#include "itemdata.hpp"
#include "mainitemmodel.hpp"
#include "menu_save.hpp"
#include "savedata.hpp"
#include "stealitem.hpp"
#include "tags/tags.hpp"
#include "world/ids.hpp"

namespace dc::item {

namespace {

constexpr int kWeaponRow = 10;  // a character's row of weapons (CheckWeaponRot)
constexpr int kStealUnder = 10; // a steal's roll that steals (CMonstorUnit::CheckDmg)

hooks::Declaration ItemPickupDeclared() {
    return {
        .id = "vanilla:item.pickup",
        .kind = hooks::Kind::Event,
        .input = {{.name = "source", .type = "pickup_source"},
                  {.name = "item", .type = "item"},
                  {.name = "count", .type = "number"},
                  {.name = "dungeon", .type = "dungeon"},
                  {.name = "floor", .type = "number"},
                  {.name = "side", .type = "floor_side"},
                  {.name = "size", .type = "box_size"},
                  {.name = "character", .type = "party_character"},
                  {.name = "roll", .type = "number"},
                  {.name = "volume", .type = "number"}},
        .output = {{.name = "item", .type = "item"}},
        .cancellable = true,
        .summary = "An item about to come into the bag from the world (a dungeon floor, a steal, a treasure box, a town item box), after "
                   "the game's room check. Cancelled, it stays where it is; after handlers hear it once it's in the bag, with its "
                   "attachment value.",
    };
}

constexpr std::array<std::string_view, 6> kCharacters = {"toan", "xiao", "goro", "ruby", "ungaga", "osmond"};
constexpr std::array<std::string_view, 4> kPickupSources = {"floor", "stolen", "chest", "town_box"};

// A word of a list by an enum's value or an index; none where it's out of the list.
template <std::size_t N, class Index>
std::string WordOf(const std::array<std::string_view, N> &words, Index index) {
    const auto at = static_cast<std::size_t>(index);
    return std::string(at < N ? words[at] : "none");
}

// A character as the pickup and use hooks give them to scripts, as the events' payloads do: 0 Toan to 5 Osmond, -1 an item, else none.
std::string CharacterWord(int character) {
    return character >= 0 ? WordOf(kCharacters, character) : character == -1 ? std::string("item")
                                                                             : std::string("none");
}

// An item's ID as scripts see it (a copy with state of its own as its item's), or none.
std::string ItemIdOf(int number) {
    const Def *def = number >= 0 ? Find(Definition(number)) : nullptr;
    return def != nullptr ? def->id : "none";
}

template <class Context>
hooks::FieldAccess<Context> Words(std::string name, std::string type, std::function<std::string(const Context &)> text) {
    return {
        .field = {.name = std::move(name), .type = std::move(type)},
        .text = std::move(text)
    };
}

// What a script's before handler sees of a pickup, and the item it may change (to an item a pack has; ItemPickupGoesAhead checks it
// fits the pickup after every before handler).
std::vector<hooks::FieldAccess<ItemPickup>> ItemPickupFields() {
    hooks::FieldAccess<ItemPickup> item{
        .field = {.name = "item", .type = "item"}
    };
    item.text = [](const ItemPickup &pickup) { return ItemIdOf(pickup.item); };
    item.fits = [](const std::string &value) { return !ValidId(value) ? hooks::Fit::Wrong : Find(value) != nullptr ? hooks::Fit::Fits
                                                                                                                   : hooks::Fit::Unknown; };
    item.set_id = [](ItemPickup &pickup, const std::string &value) {
        if (const Def *def = Find(value); def != nullptr) {
            pickup.item = def->number;
        }
    };
    return {
        Words<ItemPickup>("source", "pickup_source", [](const ItemPickup &pickup) { return WordOf(kPickupSources, pickup.source); }),
        std::move(item),
        hooks::NumberField("count", &ItemPickup::count),
        Words<ItemPickup>("dungeon", "dungeon",
                          [](const ItemPickup &pickup) {
                              const std::string_view id = world::DungeonId(pickup.dungeon);
                              return id.empty() ? std::string("none") : std::string(id);
                          }),
        hooks::NumberField("floor", &ItemPickup::floor),
        Words<ItemPickup>("side", "floor_side", [](const ItemPickup &pickup) { return std::string(pickup.back ? "back" : "front"); }),
        Words<ItemPickup>("size", "box_size", [](const ItemPickup &pickup) { return std::string(pickup.large ? "large" : "small"); }),
        Words<ItemPickup>("character", "party_character", [](const ItemPickup &pickup) { return CharacterWord(pickup.character); }),
        hooks::NumberField("roll", &ItemPickup::roll),
        hooks::NumberField("volume", &ItemPickup::volume),
    };
}

hooks::Event<ItemPickup> g_item_pickup(ItemPickupDeclared(), ItemPickupFields());

// Why a handler's item can't take the game's place in this pickup; empty when it can.
std::string_view WhyNot(const ItemPickup &pickup, int item, const std::function<bool(int item)> &fits) {
    // A plain item a pack has: not a copy's handle, nor a save's placeholder.
    if (item < 0 || Find(item) == nullptr || IsOrphan(item)) {
        return "no pack has it";
    }
    // A key or a story item comes only where the game gives it: given early, it could break the floor or the story.
    if (IsProtectedPickup(item)) {
        return "a key or a story item";
    }
    // A box gives what its kind holds: a weapon a large box, anything else a small one.
    if (pickup.source == PickupSource::Chest && (KindOf(item) == Kind::Weapon) != pickup.large) {
        return "not of the box's kind";
    }
    // Only a small box sets the Map and the Magical Crystal; anywhere else they'd go into the bag as items.
    if ((item == game::ITEM_MAP || item == game::ITEM_MAGICAL_CRYSTAL) && (pickup.source != PickupSource::Chest || pickup.large)) {
        return "the Map and the Magical Crystal come only from a small box";
    }
    // The room check is for one: several weapons from a town box would overflow their owner's row, and the game would lose them.
    if (pickup.source == PickupSource::TownBox && pickup.count > 1 && KindOf(item) == Kind::Weapon) {
        return "a town box of several gives no weapon";
    }
    if (!fits(item)) {
        return "no room for it";
    }
    return {};
}

// The game's numbers for a pickup in the dungeon in play.
ItemPickup InDungeon(PickupSource source, int item) {
    const game::CDngStatusData *status = game::SaveData->GetDngStatus();
    return {.source = source,
            .item = item,
            .dungeon = game::selectMapNo,
            .floor = status->cur_floor + 1,
            .back = game::NowDngMap == &game::UraDungeonMap,
            .character = status->cur_chara};
}

ItemPickup InTown(int item, int count) {
    // A town box's count below 0 gives one (EdGetItem); the player walks a town as Toan.
    return {.source = PickupSource::TownBox, .item = game::TransWepNo(item), .count = count < 0 ? 1 : count, .character = 0};
}

// Each steal in flight, by CStealItem's slot: its pickup as the before handlers left it, for its after half.
std::array<std::optional<ItemPickup>, game::STEAL_ITEM_MAX> g_steals;

std::optional<ItemPickup> *StealKept(int slot) {
    return slot >= 0 && slot < static_cast<int>(g_steals.size()) ? &g_steals[static_cast<std::size_t>(slot)] : nullptr;
}

constexpr std::array<std::string_view, 2> kUseSources = {"menu", "quick_slot"};
constexpr std::array<std::string_view, 6> kUseEffects = {"heal", "water", "max_hp", "max_water", "defense", "bag"};
constexpr int                             kMostHeal = 9999;     // heal and water: the setters' s16, with room for what they add to
constexpr int                             kMostMaxHp = 999;     // max HP, before the game's cap for the character
constexpr int                             kMostMaxWater = 120;  // max water: the menus' panels draw 12 flasks, ten to one
constexpr int                             kMostDefense = 99;    // the game's cap on defense
constexpr int                             kMostBag = 100;       // the game's cap on the bag's places
constexpr int                             kBagRow = 5;          // the bag's places a row (the menus' num / 5)
constexpr double                          kMostSet = 1000000.0; // what a rule's number is held to before the checks

hooks::Declaration ItemUseDeclared() {
    return {
        .id = "vanilla:item.use",
        .kind = hooks::Kind::Event,
        .input = {{.name = "item", .type = "item"},
                  {.name = "source", .type = "use_source"},
                  {.name = "action", .type = "use_action"},
                  {.name = "character", .type = "party_character"},
                  {.name = "target", .type = "use_target"},
                  {.name = "weapon", .type = "item_or_none"},
                  {.name = "place", .type = "use_place"},
                  {.name = "stamina_cost", .type = "number"}},
        .cancellable = true,
        .summary = "An item about to be used from a menu (on a character, or a powder on a weapon) or a dungeon quick slot (eaten, drunk, "
                   "a repair, a throw), once the game has found it would do something and, from a quick slot, the gauge holds its stamina_cost. "
                   "Cancelled, the game refuses it as it refuses a use that would do nothing, and nothing is spent; after handlers hear it once "
                   "its item is spent.",
    };
}

constexpr std::array<std::string_view, 6> kUseActions = {"use", "eat", "drink", "repair", "throw", "level_up"};

// What a script's before handler sees of a use: it may only cancel it.
std::vector<hooks::FieldAccess<ItemUse>> ItemUseFields() {
    return {
        Words<ItemUse>("item", "item", [](const ItemUse &use) { return ItemIdOf(use.item); }),
        Words<ItemUse>("source", "use_source", [](const ItemUse &use) { return WordOf(kUseSources, use.source); }),
        Words<ItemUse>("action", "use_action", [](const ItemUse &use) { return WordOf(kUseActions, use.action); }),
        Words<ItemUse>("character", "party_character", [](const ItemUse &use) { return CharacterWord(use.character); }),
        // A powder's use is on a weapon, as the event's payload says, whether or not a weapon is held.
        Words<ItemUse>("target", "use_target",
                       [](const ItemUse &use) {
                           return std::string(use.action == UseAction::Repair || use.action == UseAction::LevelUp ? "weapon" : "character");
                       }),
        Words<ItemUse>("weapon", "item_or_none", [](const ItemUse &use) { return ItemIdOf(use.weapon); }),
        Words<ItemUse>("place", "use_place", [](const ItemUse &use) { return std::string(use.dungeon ? "dungeon" : "town"); }),
        hooks::NumberField("stamina_cost", &ItemUse::stamina_cost),
    };
}

hooks::Event<ItemUse> g_item_use(ItemUseDeclared(), ItemUseFields());

// A menu's use its before half let go ahead, until its item is spent a moment later.
std::optional<ItemUse> g_menu_use;

// The quick slot's use its press let go ahead, until its item is spent (a drink at its motion's end, a throw as it leaves the
// hand); a throw or a drink a hit interrupts is never spent, and the next press forgets it.
std::optional<ItemUse> g_quick_use;

hooks::Declaration ItemUseAmountDeclared() {
    return {
        .id = "vanilla:item.use_amount",
        .kind = hooks::Kind::Value,
        .input = {{.name = "item", .type = "item"},
                  {.name = "source", .type = "use_source"},
                  {.name = "effect", .type = "use_effect"},
                  {.name = "character", .type = "party_character"},
                  {.name = "now", .type = "number"},
                  {.name = "most", .type = "number"},
                  {.name = "roll", .type = "number"},
                  {.name = "amount", .type = "number"}},
        .output = {{.name = "amount", .type = "number"}},
        .summary = "How much one of an item's effects gives as it's used from the item menu or a quick slot (heal, water, max_hp, "
                   "max_water, defense, bag), after the game's amount and the favourite food's draw and before it's applied. The game "
                   "keeps the amount's sign and range, then applies its own caps.",
    };
}

// An item field: its definition's ID (a copy's handle as its item).
template <class Context>
hooks::FieldAccess<Context> ItemField(std::string name, int Context::*member) {
    hooks::FieldAccess<Context> access{
        .field = {.name = std::move(name), .type = "item"},
        .tags = tags::Of::Item
    };
    access.text = [member](const Context &context) {
        const Def *def = Find(Definition(context.*member));
        return def != nullptr ? def->id : std::string();
    };
    access.fits = [](const std::string &value) {
        if (!ValidId(value)) {
            return hooks::Fit::Wrong;
        }
        return Find(value) != nullptr ? hooks::Fit::Fits : hooks::Fit::Unknown;
    };
    return access;
}

std::vector<hooks::FieldAccess<ItemUseAmount>> ItemUseAmountFields() {
    hooks::FieldAccess<ItemUseAmount> source{
        .field = {.name = "source", .type = "use_source"}
    };
    source.text = [](const ItemUseAmount &use) { return std::string(kUseSources[static_cast<std::size_t>(use.source)]); };
    source.fits = hooks::OneOf(std::vector<std::string_view>(kUseSources.begin(), kUseSources.end()));
    hooks::FieldAccess<ItemUseAmount> effect{
        .field = {.name = "effect", .type = "use_effect"}
    };
    effect.text = [](const ItemUseAmount &use) { return std::string(kUseEffects[static_cast<std::size_t>(use.effect)]); };
    effect.fits = hooks::OneOf(std::vector<std::string_view>(kUseEffects.begin(), kUseEffects.end()));
    // Only the party uses items: no thrown item's "item" here.
    hooks::FieldAccess<ItemUseAmount> character{
        .field = {.name = "character", .type = "party_character"}
    };
    character.text = [](const ItemUseAmount &use) {
        return use.character >= 0 && use.character < static_cast<int>(kCharacters.size()) ? std::string(kCharacters[static_cast<std::size_t>(use.character)]) : std::string();
    };
    character.fits = hooks::OneOf(std::vector<std::string_view>(kCharacters.begin(), kCharacters.end()));
    hooks::FieldAccess<ItemUseAmount> amount = hooks::NumberField("amount", &ItemUseAmount::amount);
    amount.set = [](ItemUseAmount &use, double value) { use.amount = static_cast<int>(std::lround(std::clamp(value, -kMostSet, kMostSet))); };
    return {ItemField("item", &ItemUseAmount::item),
            std::move(source),
            std::move(effect),
            std::move(character),
            hooks::NumberField("now", &ItemUseAmount::now),
            hooks::NumberField("most", &ItemUseAmount::most),
            hooks::NumberField("roll", &ItemUseAmount::roll),
            std::move(amount)};
}

hooks::Point<ItemUseAmount> g_item_use_amount(ItemUseAmountDeclared(), ItemUseAmountFields());

hooks::Declaration BuildUpAllowedDeclared() {
    return {
        .id = "vanilla:weapon.can_build_up",
        .kind = hooks::Kind::Value,
        .input = {{.name = "weapon", .type = "item"},
                  {.name = "into", .type = "item"},
                  {.name = "character", .type = "party_character"},
                  {.name = "level", .type = "number"},
                  {.name = "allowed", .type = "number"}},
        .output = {{.name = "allowed", .type = "number"}},
        .summary = "Whether a held weapon may be built up into one of its links' weapons, after the game's needs gave their answer: the "
                   "weapon, the one it builds into, its owner and its level. allowed 1 lets it build up whatever the needs say; 0 "
                   "refuses it. Asked as the weapon menu shows the weapon's build-ups; the answers are kept while it goes on showing "
                   "them for the same weapon (asked again once the weapon changes, as an attachment is fitted or taken off, the Mardan "
                   "count, the game's answers or the handlers change, or a tick passes without the menu asking).",
    };
}

std::vector<hooks::FieldAccess<BuildUpAllowed>> BuildUpAllowedFields() {
    hooks::FieldAccess<BuildUpAllowed> character{
        .field = {.name = "character", .type = "party_character"}
    };
    character.text = [](const BuildUpAllowed &ask) {
        return ask.character >= 0 && ask.character < static_cast<int>(kCharacters.size()) ? std::string(kCharacters[static_cast<std::size_t>(ask.character)]) : std::string();
    };
    character.fits = hooks::OneOf(std::vector<std::string_view>(kCharacters.begin(), kCharacters.end()));
    hooks::FieldAccess<BuildUpAllowed> allowed = hooks::NumberField("allowed", &BuildUpAllowed::allowed);
    allowed.set = [](BuildUpAllowed &ask, double value) { ask.allowed = value >= 0.5 ? 1 : 0; };
    return {ItemField("weapon", &BuildUpAllowed::weapon),
            ItemField("into", &BuildUpAllowed::into),
            std::move(character),
            hooks::NumberField("level", &BuildUpAllowed::level),
            std::move(allowed)};
}

hooks::Point<BuildUpAllowed> g_build_up_allowed(BuildUpAllowedDeclared(), BuildUpAllowedFields());

// The cap on a changed gain of an effect.
int MostGain(const ItemUseAmount &use) {
    switch (use.effect) {
        case UseEffect::Heal:
        case UseEffect::Water:
            return kMostHeal;
        case UseEffect::MaxHp:
            return kMostMaxHp;
        case UseEffect::MaxWater:
            // The game has no cap on max water: what the menus draw (retail's Gourd stops at 100).
            return std::max(kMostMaxWater - use.now, 0);
        case UseEffect::Defense:
            return kMostDefense;
        case UseEffect::Bag:
            // The bag's count is a small number: what the game's cap of 100 leaves, so it can't wrap.
            return std::max(kMostBag - use.now, 0);
    }
    return 0;
}

} // namespace

hooks::Event<ItemPickup> &ItemPickupHook() {
    return g_item_pickup;
}

bool IsProtectedPickup(int item) {
    const Def *def = Find(Definition(item));
    return def != nullptr && (def->Has<DungeonKey>() || def->Has<KeyItem>() || def->Has<QuestItem>());
}

bool ItemPickupGoesAhead(ItemPickup &pickup, const std::function<bool(int item)> &fits) {
    pickup.cancelled = false;
    pickup.volume = -1;
    ItemPickup told = pickup;
    g_item_pickup.RunBefore(told);
    // Only the outputs come back (the item, and the cancel); a key or a story item stays the game's, as the floor or the story needs it.
    if (IsProtectedPickup(pickup.item)) {
        return true;
    }
    if (told.cancelled) {
        pickup.cancelled = true;
        g_item_pickup.RunCancelled(pickup);
        return false;
    }
    if (told.item != pickup.item) {
        if (const std::string_view why = WhyNot(pickup, told.item, fits); why.empty()) {
            pickup.item = told.item;
        } else {
            std::println("item.pickup: {} can't be picked up in place of {} ({}); the game's stays", told.item, pickup.item, why);
        }
    }
    return true;
}

void ItemWasPickedUp(const ItemPickup &pickup) {
    g_item_pickup.RunAfter(pickup);
}

bool PickupFits(int item) {
    game::CDngStatusData *status = game::SaveData->GetDngStatus();
    if (KindOf(item) == Kind::Weapon) {
        const int row = status->CheckWeaponRot(item);
        return row >= 0 && row < kWeaponRow;
    }
    return status->CheckItemGet(item) == 0;
}

bool DungeonPickupGoesAhead(PickupSource source, int &item, bool large) {
    if (!g_item_pickup.Active()) {
        return true;
    }
    ItemPickup pickup = InDungeon(source, item);
    pickup.large = large;
    if (!ItemPickupGoesAhead(pickup, PickupFits)) {
        return false;
    }
    item = pickup.item;
    return true;
}

void DungeonItemPickedUp(PickupSource source, int item, int volume, bool large) {
    if (!g_item_pickup.Active()) {
        return;
    }
    ItemPickup pickup = InDungeon(source, item);
    pickup.large = large;
    pickup.volume = volume > 0 ? volume : -1;
    g_item_pickup.RunAfter(pickup);
}

bool StealGoesAhead(int &item, int roll, int slot) {
    // The game's order: the roll, then the room, as CheckDmg checked them.
    if (roll >= kStealUnder || static_cast<game::CDngStatusData *>(game::UserStatus)->CheckItemGet(item) != 0) {
        return false;
    }
    std::optional<ItemPickup> *kept = StealKept(slot);
    if (kept != nullptr) {
        kept->reset();
    }
    if (!g_item_pickup.Active()) {
        return true;
    }
    ItemPickup pickup = InDungeon(PickupSource::Stolen, item);
    pickup.roll = roll;
    if (!ItemPickupGoesAhead(pickup, PickupFits)) {
        return false;
    }
    item = pickup.item;
    if (kept != nullptr) {
        *kept = pickup;
    }
    return true;
}

void StolenItemPickedUp(int slot, int item, int volume) {
    std::optional<ItemPickup>      *kept = StealKept(slot);
    const std::optional<ItemPickup> at_hit = kept != nullptr ? std::exchange(*kept, std::nullopt) : std::nullopt;
    if (!g_item_pickup.Active()) {
        return;
    }
    // As the before handlers left it at the hit; rebuilt for a steal made while no handler ran.
    ItemPickup pickup = at_hit && at_hit->item == item ? *at_hit : InDungeon(PickupSource::Stolen, item);
    pickup.volume = volume > 0 ? volume : -1;
    g_item_pickup.RunAfter(pickup);
}

void ForgetSteals() {
    g_steals.fill(std::nullopt);
}

bool TownBoxGoesAhead(int &script_item, int count) {
    if (!g_item_pickup.Active()) {
        return true;
    }
    ItemPickup pickup = InTown(script_item, count);
    const int  game_item = pickup.item;
    // A box of no item, or of none of it, gives nothing (EdGetItem).
    if (game_item < 0 || pickup.count == 0) {
        return true;
    }
    if (!ItemPickupGoesAhead(pickup, PickupFits)) {
        return false;
    }
    // A real item number (81 or more) passes the scripts' numbering unchanged; the game's stays as the script gave it.
    if (pickup.item != game_item) {
        script_item = pickup.item;
    }
    return true;
}

void TownBoxPickedUp(int script_item, int count, int volume) {
    if (!g_item_pickup.Active()) {
        return;
    }
    ItemPickup pickup = InTown(script_item, count);
    if (pickup.item < 0 || pickup.count == 0) {
        return;
    }
    pickup.volume = volume > 0 ? volume : -1;
    g_item_pickup.RunAfter(pickup);
}

hooks::Event<ItemUse> &ItemUseHook() {
    return g_item_use;
}

bool ItemUseGoesAhead(ItemUse &use) {
    use.cancelled = false;
    ItemUse told = use;
    g_item_use.RunBefore(told);
    // Only the cancel comes back.
    if (told.cancelled) {
        use.cancelled = true;
        g_item_use.RunCancelled(use);
        return false;
    }
    return true;
}

void ItemWasUsed(const ItemUse &use) {
    g_item_use.RunAfter(use);
}

bool MenuUseGoesAhead(int item, UseAction action, int character, int weapon, bool dungeon) {
    g_menu_use.reset();
    if (!g_item_use.Active()) {
        return true;
    }
    ItemUse use{.item = item, .source = UseSource::Menu, .action = action, .character = character, .weapon = weapon, .dungeon = dungeon};
    if (!ItemUseGoesAhead(use)) {
        return false;
    }
    g_menu_use = use;
    return true;
}

void MenuItemUsed() {
    std::optional<ItemUse> kept = std::exchange(g_menu_use, std::nullopt);
    if (!kept || !g_item_use.Active()) {
        return;
    }
    g_item_use.RunAfter(*kept);
}

bool QuickUseGoesAhead(UseAction action) {
    g_quick_use.reset();
    if (!g_item_use.Active()) {
        return true;
    }
    ItemUse use{.item = game::activeItem.item[game::activeItem.now],
                .source = UseSource::QuickSlot,
                .action = action,
                .character = game::UserStatus->cur_chara,
                .dungeon = true,
                .stamina_cost = QuickUseStaminaCost(game::activeItem.item[game::activeItem.now])};
    // A repair is of the weapon equipped, as it is before RepairEquippedWeapon mends it.
    if (action == UseAction::Repair) {
        const game::WEAPON_HAVE *weapon = game::EquippedWeapon(use.character);
        use.weapon = weapon != nullptr ? weapon->item_no : -1;
    }
    if (!ItemUseGoesAhead(use)) {
        return false;
    }
    g_quick_use = use;
    return true;
}

void QuickItemUsed(UseAction action, int item) {
    // Only the press's own use, once.
    if (!g_quick_use || g_quick_use->action != action) {
        return;
    }
    ItemUse kept = *std::exchange(g_quick_use, std::nullopt);
    if (!g_item_use.Active()) {
        return;
    }
    kept.item = item;
    g_item_use.RunAfter(kept);
}

hooks::Point<ItemUseAmount> &ItemUseAmountHook() {
    return g_item_use_amount;
}

int RunItemUseAmount(const ItemUseAmount &use) {
    ItemUseAmount told = use;
    g_item_use_amount.Run(told);
    // Only the amount comes back; one no handler changed stays the game's.
    if (told.amount == use.amount) {
        return use.amount;
    }
    // Revival Powder sets the HP it revives with: at least 1, or the character would stand with none, and no more than max HP.
    if (use.effect == UseEffect::Heal && Definition(use.item) == game::ITEM_REVIVAL_POWDER) {
        return std::clamp(told.amount, 1, std::max(use.most, 1));
    }
    // A loss (the Mellow Banana's water, or an item patch's) may be made smaller, never larger, nor turned into a gain.
    if (use.amount < 0) {
        return std::clamp(told.amount, use.amount, 0);
    }
    // A gain never turns into a loss (a heal into damage, a Pocket into a smaller bag); its cap is never below the game's own amount
    // (an item patch's may pass it).
    int gain = std::clamp(told.amount, 0, std::max(MostGain(use), use.amount));
    // The bag is laid out in rows of 5: a gain of part of a row would hide places that hold items. The game's own amount stays
    // whatever it is.
    if (use.effect == UseEffect::Bag) {
        const int rows = gain - gain % kBagRow;
        gain = gain >= use.amount ? std::max(rows, use.amount) : rows;
    }
    return gain;
}

hooks::Point<BuildUpAllowed> &BuildUpAllowedHook() {
    return g_build_up_allowed;
}

bool BuildUpAllowedAnswer(int weapon, int into, int character, int level, bool allowed) {
    if (!g_build_up_allowed.Active()) {
        return allowed;
    }
    BuildUpAllowed ask{.weapon = weapon, .into = into, .character = character, .level = level, .allowed = allowed ? 1 : 0};
    g_build_up_allowed.Run(ask);
    return ask.allowed != 0;
}

int UseAmount(int item, UseSource source, UseEffect effect, int character, int now, int most, int amount, int roll) {
    if (!g_item_use_amount.Active()) {
        return amount;
    }
    return RunItemUseAmount({.item = item, .source = source, .effect = effect, .character = character, .now = now, .most = most, .roll = roll, .amount = amount});
}

} // namespace dc::item
