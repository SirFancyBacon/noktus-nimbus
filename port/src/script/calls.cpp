// The frameworks' calls scripts make (script/api.hpp; docs/SCRIPTING.md, "Calls"), wave 1: the save's money, items, party, flags and numbers,
// read and changed through the quest framework's game (quest::IGame), as a quest's steps change them, so a script and a quest do the same
// thing the same way and the calls run against a test's game as against the save. Names and shapes are Jeffie's API's (pr16) where they fit.

#include "lua.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <limits>
#include <optional>
#include <string>
#include <string_view>

#include "item/framework.hpp"
#include "item/host.hpp"
#include "quest/framework.hpp"
#include "script/api.hpp"
#include "world/ids.hpp"

namespace dc::script {

namespace {

constexpr std::array<std::string_view, 6> kCharacters = {"toan", "xiao", "goro", "ruby", "ungaga", "osmond"};
// The wallet's most (CUserStatus's money, an unsigned 16 bits), and the most one call adds or spends, as Jeffie's API has it.
constexpr int kMostMoney = 65535;
constexpr int kMostMoneyCall = 32767;
// The most of an item one call gives or takes.
constexpr int kMostItems = 999;

// The game the calls work on: a Play call is only made with one in play (the host's dispatch checks).
quest::IGame &Game() {
    return *quest::Game();
}

// A whole number field of the request: its value, the default where it's absent and one is given, or nothing (said in message) where it's
// missing, not a whole number, or out of least..most.
std::optional<int> WholeField(lua_State *thread, const char *call, const char *field, int least, int most, std::optional<int> fallback,
                              std::string &message) {
    if (!lua_istable(thread, 1)) {
        if (fallback) {
            return fallback;
        }
        message = std::format("{} takes a table with {}", call, field);
        return std::nullopt;
    }
    lua_getfield(thread, 1, field);
    std::optional<int> value;
    if (lua_isnil(thread, -1) && fallback) {
        value = fallback;
    } else if (lua_type(thread, -1) == LUA_TNUMBER) {
        const double number = lua_tonumber(thread, -1);
        if (number == std::floor(number) && number >= least && number <= most) {
            value = static_cast<int>(number);
        }
    }
    lua_pop(thread, 1);
    if (!value) {
        message = std::format("{}: {} is a whole number from {} to {}", call, field, least, most);
    }
    return value;
}

// A boolean field of the request, or nothing (said in message) where it's missing or another type.
std::optional<bool> BoolField(lua_State *thread, const char *call, const char *field, std::string &message) {
    std::optional<bool> value;
    if (lua_istable(thread, 1)) {
        lua_getfield(thread, 1, field);
        if (lua_isboolean(thread, -1)) {
            value = lua_toboolean(thread, -1) != 0;
        }
        lua_pop(thread, 1);
    }
    if (!value) {
        message = std::format("{}: {} is true or false", call, field);
    }
    return value;
}

// The item a request's id names (an item's ID, as documents name it: vanilla:bread, a pack's own), or none (said in message). The bag's items
// only for now: weapons and attachments are kept elsewhere, and given and taken their own ways.
const item::Def *ItemField(lua_State *thread, const char *call, std::string &message) {
    const item::Def *found = nullptr;
    if (lua_istable(thread, 1)) {
        lua_getfield(thread, 1, "id");
        if (lua_type(thread, -1) == LUA_TSTRING) {
            found = item::Find(std::string_view(lua_tostring(thread, -1)));
        }
        lua_pop(thread, 1);
    }
    if (found == nullptr) {
        message = std::format("{}: id is an item's ID, as vanilla:bread", call);
    } else if (item::KindOf(found->number) != item::Kind::Item) {
        message = std::format("{}: {} is a weapon or an attachment; this call takes the bag's items", call, found->id);
        found = nullptr;
    }
    return found;
}

// The character a request names (toan to osmond, or "active", the default), or -1 (said in message) for one not in the party.
int CharacterField(lua_State *thread, const char *call, std::string &message) {
    int character = Game().ActiveCharacter();
    if (lua_istable(thread, 1)) {
        lua_getfield(thread, 1, "character");
        if (!lua_isnil(thread, -1)) {
            const char *name = lua_type(thread, -1) == LUA_TSTRING ? lua_tostring(thread, -1) : "";
            const auto  at = std::ranges::find(kCharacters, std::string_view(name));
            character = std::string_view(name) == "active" ? character : at != kCharacters.end() ? static_cast<int>(at - kCharacters.begin())
                                                                                                 : -1;
        }
        lua_pop(thread, 1);
    }
    if (character < 0 || character >= std::min(Game().PartySize(), static_cast<int>(kCharacters.size()))) {
        message = std::format("{}: character is one in the party, toan to osmond, or \"active\"", call);
        return -1;
    }
    return character;
}

void SetString(lua_State *thread, const char *field, std::string_view value) {
    lua_pushlstring(thread, value.data(), value.size());
    lua_setfield(thread, -2, field);
}

void SetNumber(lua_State *thread, const char *field, double value) {
    lua_pushnumber(thread, value);
    lua_setfield(thread, -2, field);
}

void SetBool(lua_State *thread, const char *field, bool value) {
    lua_pushboolean(thread, value ? 1 : 0);
    lua_setfield(thread, -2, field);
}

// A character's record, into the table on top of the stack, which player.get and the others return: character, character_id, hp, max_hp,
// water, max_water.
void FillLife(lua_State *thread, int character) {
    const quest::Life life = Game().CharacterLife(character);
    SetString(thread, "character", kCharacters[static_cast<std::size_t>(character)]);
    SetNumber(thread, "character_id", character);
    SetNumber(thread, "hp", life.hp);
    SetNumber(thread, "max_hp", life.max_hp);
    SetNumber(thread, "water", life.water);
    SetNumber(thread, "max_water", life.max_water);
}

int SessionGet(lua_State *thread) {
    const quest::IGame *game = quest::Game();
    lua_createtable(thread, 0, 1);
    SetString(thread, "kind", game != nullptr && game->InPlay() ? "story" : "title");
    return 1;
}

int EconomyGet(lua_State *thread) {
    lua_createtable(thread, 0, 3);
    SetString(thread, "currency", "gilda");
    SetNumber(thread, "amount", Game().Money());
    SetNumber(thread, "max_amount", kMostMoney);
    return 1;
}

int EconomyAdd(lua_State *thread) {
    std::string              message;
    const std::optional<int> amount = WholeField(thread, "game.economy.add", "amount", 1, kMostMoneyCall, std::nullopt, message);
    if (!amount) {
        return Fail(thread, message, "invalid_argument");
    }
    const int previous = Game().Money();
    lua_createtable(thread, 0, 4); // before the save changes: a script out of memory fails here, with nothing changed
    Game().EarnMoney(*amount);
    SetString(thread, "currency", "gilda");
    SetNumber(thread, "previous", previous);
    SetNumber(thread, "amount", Game().Money());
    SetNumber(thread, "added", Game().Money() - previous);
    return 1;
}

int EconomySpend(lua_State *thread) {
    std::string              message;
    const std::optional<int> amount = WholeField(thread, "game.economy.spend", "amount", 1, kMostMoneyCall, std::nullopt, message);
    if (!amount) {
        return Fail(thread, message, "invalid_argument");
    }
    const int previous = Game().Money();
    lua_createtable(thread, 0, 4);
    if (!Game().SpendMoney(*amount)) {
        return Fail(thread, std::format("game.economy.spend: the party has {} Gilda, less than {}", previous, *amount), "failed");
    }
    SetString(thread, "currency", "gilda");
    SetNumber(thread, "previous", previous);
    SetNumber(thread, "amount", Game().Money());
    SetNumber(thread, "spent", *amount);
    return 1;
}

int ItemsCount(lua_State *thread) {
    std::string            message;
    const item::Def *const item = ItemField(thread, "game.items.count", message);
    if (item == nullptr) {
        return Fail(thread, message, "invalid_argument");
    }
    lua_createtable(thread, 0, 2);
    SetString(thread, "id", item->id);
    SetNumber(thread, "count", Game().ItemCount(item->number));
    return 1;
}

int ItemsGive(lua_State *thread) {
    std::string              message;
    const item::Def *const   item = ItemField(thread, "game.items.give", message);
    const std::optional<int> count = item != nullptr ? WholeField(thread, "game.items.give", "count", 1, kMostItems, 1, message) : std::nullopt;
    if (item == nullptr || !count) {
        return Fail(thread, message, "invalid_argument");
    }
    lua_createtable(thread, 0, 3);
    // One at a time, as a pickup gives them, until the bag has no room.
    int added = 0;
    while (added < *count && Game().GiveItem(item->number)) {
        added++;
    }
    SetString(thread, "id", item->id);
    SetNumber(thread, "requested", *count);
    SetNumber(thread, "added", added);
    return 1;
}

int ItemsRemove(lua_State *thread) {
    std::string              message;
    const item::Def *const   item = ItemField(thread, "game.items.remove", message);
    const std::optional<int> count = item != nullptr ? WholeField(thread, "game.items.remove", "count", 1, kMostItems, 1, message) : std::nullopt;
    if (item == nullptr || !count) {
        return Fail(thread, message, "invalid_argument");
    }
    lua_createtable(thread, 0, 4);
    int removed = 0;
    while (removed < *count && Game().TakeItem(item->number)) {
        removed++;
    }
    SetString(thread, "id", item->id);
    SetNumber(thread, "requested", *count);
    SetNumber(thread, "removed", removed);
    SetNumber(thread, "remaining", Game().ItemCount(item->number));
    return 1;
}

int PartyList(lua_State *thread) {
    const int size = std::clamp(Game().PartySize(), 0, static_cast<int>(kCharacters.size()));
    lua_createtable(thread, size, 0);
    for (int character = 0; character < size; character++) {
        lua_createtable(thread, 0, 3);
        SetString(thread, "id", kCharacters[static_cast<std::size_t>(character)]);
        SetNumber(thread, "character_id", character);
        SetBool(thread, "active", character == Game().ActiveCharacter());
        lua_rawseti(thread, -2, character + 1);
    }
    return 1;
}

int PartyActive(lua_State *thread) {
    const int character = std::clamp(Game().ActiveCharacter(), 0, static_cast<int>(kCharacters.size()) - 1);
    lua_createtable(thread, 0, 3);
    SetString(thread, "id", kCharacters[static_cast<std::size_t>(character)]);
    SetNumber(thread, "character_id", character);
    SetBool(thread, "active", true);
    return 1;
}

int PlayerGet(lua_State *thread) {
    std::string message;
    const int   character = CharacterField(thread, "game.player.get", message);
    if (character < 0) {
        return Fail(thread, message, "invalid_argument");
    }
    lua_createtable(thread, 0, 6);
    FillLife(thread, character);
    return 1;
}

int PlayerHeal(lua_State *thread) {
    std::string              message;
    const std::optional<int> amount = WholeField(thread, "game.player.heal", "amount", 1, kMostMoneyCall, std::nullopt, message);
    const int                character = amount ? CharacterField(thread, "game.player.heal", message) : -1;
    if (!amount || character < 0) {
        return Fail(thread, message, "invalid_argument");
    }
    const quest::Life life = Game().CharacterLife(character);
    if (life.hp <= 0) {
        return Fail(thread, std::format("game.player.heal: {} is knocked out; reviving is the game's own", kCharacters[static_cast<std::size_t>(character)]),
                    "failed");
    }
    lua_createtable(thread, 0, 7); // before the save changes, as the other calls
    Game().SetCharacterHp(character, std::min(life.hp + *amount, life.max_hp));
    FillLife(thread, character);
    SetNumber(thread, "healed", Game().CharacterLife(character).hp - life.hp);
    return 1;
}

int PlayerSet(lua_State *thread) {
    std::string message;
    if (!lua_istable(thread, 1)) {
        return Fail(thread, "game.player.set takes a table with hp or water", "invalid_argument");
    }
    lua_getfield(thread, 1, "hp");
    const bool sets_hp = !lua_isnil(thread, -1);
    lua_getfield(thread, 1, "water");
    const bool sets_water = !lua_isnil(thread, -1);
    lua_pop(thread, 2);
    if (sets_hp == sets_water) {
        return Fail(thread, "game.player.set sets exactly one of hp or water", "invalid_argument");
    }
    const int character = CharacterField(thread, "game.player.set", message);
    if (character < 0) {
        return Fail(thread, message, "invalid_argument");
    }
    const quest::Life life = Game().CharacterLife(character);
    if (life.hp <= 0) {
        return Fail(thread, std::format("game.player.set: {} is knocked out; reviving is the game's own", kCharacters[static_cast<std::size_t>(character)]),
                    "failed");
    }
    lua_createtable(thread, 0, 9); // before the save changes: a refused value below pops it with the failure's three values on top
    if (sets_hp) {
        const std::optional<int> hp = WholeField(thread, "game.player.set", "hp", 1, life.max_hp, std::nullopt, message);
        if (!hp) {
            return Fail(thread, message, "invalid_argument");
        }
        Game().SetCharacterHp(character, *hp);
    } else {
        const std::optional<int> water = WholeField(thread, "game.player.set", "water", 0, static_cast<int>(life.max_water), std::nullopt, message);
        if (!water) {
            return Fail(thread, message, "invalid_argument");
        }
        Game().SetCharacterWater(character, *water);
    }
    FillLife(thread, character);
    SetNumber(thread, "previous_hp", life.hp);
    SetNumber(thread, "previous_water", life.water);
    const quest::Life now = Game().CharacterLife(character);
    SetBool(thread, "changed", now.hp != life.hp || now.water != life.water);
    return 1;
}

int WorldGet(lua_State *thread) {
    const int dungeon = Game().Dungeon();
    lua_createtable(thread, 0, 3);
    SetString(thread, "context", dungeon >= 0 ? "dungeon" : "town");
    if (dungeon >= 0) {
        SetString(thread, "dungeon", world::DungeonId(dungeon));
        SetNumber(thread, "floor", Game().Floor());
    }
    return 1;
}

int StoryFlagGet(lua_State *thread) {
    std::string              message;
    const std::optional<int> id = WholeField(thread, "game.world.story_flag_get", "id", 0, quest::kGameFlags - 1, std::nullopt, message);
    if (!id) {
        return Fail(thread, message, "invalid_argument");
    }
    lua_createtable(thread, 0, 2);
    SetNumber(thread, "id", *id);
    SetBool(thread, "value", Game().GameFlag(*id));
    return 1;
}

int StoryFlagSet(lua_State *thread) {
    std::string               message;
    const std::optional<int>  id = WholeField(thread, "game.world.story_flag_set", "id", 0, quest::kGameFlags - 1, std::nullopt, message);
    const std::optional<bool> value = id ? BoolField(thread, "game.world.story_flag_set", "value", message) : std::nullopt;
    if (!id || !value) {
        return Fail(thread, message, "invalid_argument");
    }
    const bool previous = Game().GameFlag(*id);
    lua_createtable(thread, 0, 4);
    Game().SetGameFlag(*id, *value);
    SetNumber(thread, "id", *id);
    SetBool(thread, "previous", previous);
    SetBool(thread, "value", *value);
    SetBool(thread, "changed", previous != *value);
    return 1;
}

int MapFlagGet(lua_State *thread) {
    std::string              message;
    const std::optional<int> map = WholeField(thread, "game.world.map_flag_get", "map_id", 0, quest::kMaps - 1, std::nullopt, message);
    const std::optional<int> flag = map ? WholeField(thread, "game.world.map_flag_get", "flag_id", 1, quest::kMapFlags - 1, std::nullopt, message) : std::nullopt;
    if (!map || !flag) {
        return Fail(thread, message, "invalid_argument");
    }
    lua_createtable(thread, 0, 3);
    SetNumber(thread, "map_id", *map);
    SetNumber(thread, "flag_id", *flag);
    SetBool(thread, "value", Game().MapFlag(*map, *flag));
    return 1;
}

int MapFlagSet(lua_State *thread) {
    std::string               message;
    const std::optional<int>  map = WholeField(thread, "game.world.map_flag_set", "map_id", 0, quest::kMaps - 1, std::nullopt, message);
    const std::optional<int>  flag = map ? WholeField(thread, "game.world.map_flag_set", "flag_id", 1, quest::kMapFlags - 1, std::nullopt, message) : std::nullopt;
    const std::optional<bool> value = flag ? BoolField(thread, "game.world.map_flag_set", "value", message) : std::nullopt;
    if (!map || !flag || !value) {
        return Fail(thread, message, "invalid_argument");
    }
    const bool previous = Game().MapFlag(*map, *flag);
    lua_createtable(thread, 0, 5);
    Game().SetMapFlag(*map, *flag, *value);
    SetNumber(thread, "map_id", *map);
    SetNumber(thread, "flag_id", *flag);
    SetBool(thread, "previous", previous);
    SetBool(thread, "value", *value);
    SetBool(thread, "changed", previous != *value);
    return 1;
}

int NumberGet(lua_State *thread) {
    std::string              message;
    const std::optional<int> slot = WholeField(thread, "game.world.number_get", "slot", 0, quest::kGameNumbers - 1, std::nullopt, message);
    if (!slot) {
        return Fail(thread, message, "invalid_argument");
    }
    lua_createtable(thread, 0, 2);
    SetNumber(thread, "slot", *slot);
    SetNumber(thread, "value", Game().GameNumber(*slot));
    return 1;
}

int NumberSet(lua_State *thread) {
    std::string              message;
    const std::optional<int> slot = WholeField(thread, "game.world.number_set", "slot", 0, quest::kGameNumbers - 1, std::nullopt, message);
    const std::optional<int> value =
        slot ? WholeField(thread, "game.world.number_set", "value", std::numeric_limits<int>::min(), std::numeric_limits<int>::max(), std::nullopt, message)
             : std::nullopt;
    if (!slot || !value) {
        return Fail(thread, message, "invalid_argument");
    }
    const int previous = Game().GameNumber(*slot);
    lua_createtable(thread, 0, 4);
    Game().SetGameNumber(*slot, *value);
    SetNumber(thread, "slot", *slot);
    SetNumber(thread, "previous", previous);
    SetNumber(thread, "value", *value);
    SetBool(thread, "changed", previous != *value);
    return 1;
}

constexpr std::string_view kLife = "{character: string, character_id: number, hp: number, max_hp: number, water: number, max_water: number}";

const std::array kCalls = {
    Call{.domain = "session", .name = "get", .summary = "Whether a save is being played (story) or not (title).", .takes = "()", .returns = "{kind: \"title\" | \"story\"}", .phase = Phase::Any, .function = SessionGet},
    Call{.domain = "economy", .name = "get", .summary = "The money the party holds, and the most the wallet holds.", .takes = "()", .returns = "{currency: \"gilda\", amount: number, max_amount: number}", .function = EconomyGet},
    Call{.domain = "economy", .name = "add", .summary = "Gives the party 1 to 32,767 Gilda, up to the wallet's most.", .takes = "(request: {amount: number})", .returns = "{currency: \"gilda\", previous: number, amount: number, added: number}", .phase = Phase::Free, .permission = Permission::Write, .function = EconomyAdd, .args = Args::Table, .fields = "amount"},
    Call{.domain = "economy", .name = "spend", .summary = "Takes 1 to 32,767 Gilda from the party, only if it has them.", .takes = "(request: {amount: number})", .returns = "{currency: \"gilda\", previous: number, amount: number, spent: number}", .phase = Phase::Free, .permission = Permission::Write, .function = EconomySpend, .args = Args::Table, .fields = "amount"},
    Call{.domain = "items", .name = "count", .summary = "How many of a bag item the player carries.", .takes = "(request: {id: string})", .returns = "{id: string, count: number}", .function = ItemsCount, .args = Args::Table, .fields = "id"},
    Call{.domain = "items", .name = "give", .summary = "Gives 1 to 999 of a bag item, one at a time as a pickup does, while there's room.", .takes = "(request: {id: string, count: number?})", .returns = "{id: string, requested: number, added: number}", .phase = Phase::Free, .permission = Permission::Write, .function = ItemsGive, .args = Args::Table, .fields = "id count"},
    Call{.domain = "items", .name = "remove", .summary = "Takes up to 1 to 999 of a bag item the player carries.", .takes = "(request: {id: string, count: number?})", .returns = "{id: string, requested: number, removed: number, remaining: number}", .phase = Phase::Free, .permission = Permission::Write, .function = ItemsRemove, .args = Args::Table, .fields = "id count"},
    Call{.domain = "party", .name = "list", .summary = "Who has joined the party, in the game's order, and who is being played.", .takes = "()", .returns = "{{id: string, character_id: number, active: boolean}}", .function = PartyList},
    Call{.domain = "party", .name = "active", .summary = "The character being played.", .takes = "()", .returns = "{id: string, character_id: number, active: true}", .function = PartyActive},
    Call{.domain = "player", .name = "get", .summary = "A character's life and water: the one being played, or one named.", .takes = "(request: {character: string?}?)", .returns = kLife, .function = PlayerGet, .args = Args::OptionalTable, .fields = "character"},
    Call{.domain = "player", .name = "heal", .summary = "Heals a character who isn't knocked out by 1 to 32,767, up to their most.", .takes = "(request: {amount: number, character: string?})", .returns = "{character: string, character_id: number, hp: number, max_hp: number, water: number, max_water: number, healed: number}", .phase = Phase::Free, .permission = Permission::Write, .function = PlayerHeal, .args = Args::Table, .fields = "amount character"},
    Call{.domain = "player", .name = "set", .summary = "Sets one of a character's life (1 to its most) or water (0 to its most), at once.", .takes = "(request: {hp: number?, water: number?, character: string?})", .returns = "{character: string, character_id: number, hp: number, max_hp: number, water: number, max_water: number, previous_hp: number, "
                                                                                                                                                                                                                                "previous_water: number, changed: boolean}",
         .phase = Phase::Free,
         .permission = Permission::Write,
         .function = PlayerSet,
         .args = Args::Table,
         .fields = "hp water character"},
    Call{.domain = "world", .name = "get", .summary = "Where the player is: a town, or a dungeon (by its ID) and floor.", .takes = "()", .returns = "{context: \"town\" | \"dungeon\", dungeon: string?, floor: number?}", .function = WorldGet},
    Call{.domain = "world", .name = "story_flag_get", .summary = "One of the save's story flags, 0 to 8,191, as the towns' scripts read it.", .takes = "(query: {id: number})", .returns = "{id: number, value: boolean}", .function = StoryFlagGet, .args = Args::Table, .fields = "id"},
    Call{.domain = "world", .name = "story_flag_set", .summary = "Sets or clears a story flag: only one whose meaning is known.", .takes = "(request: {id: number, value: boolean})", .returns = "{id: number, previous: boolean, value: boolean, changed: boolean}", .phase = Phase::Free, .permission = Permission::Write, .function = StoryFlagSet, .args = Args::Table, .fields = "id value"},
    Call{.domain = "world", .name = "map_flag_get", .summary = "One of a map's flags (maps 0 to 79, flags 1 to 511), as the towns' scripts read it.", .takes = "(query: {map_id: number, flag_id: number})", .returns = "{map_id: number, flag_id: number, value: boolean}", .function = MapFlagGet, .args = Args::Table, .fields = "map_id flag_id"},
    Call{.domain = "world", .name = "map_flag_set", .summary = "Sets or clears a map's flag.", .takes = "(request: {map_id: number, flag_id: number, value: boolean})", .returns = "{map_id: number, flag_id: number, previous: boolean, value: boolean, changed: boolean}", .phase = Phase::Free, .permission = Permission::Write, .function = MapFlagSet, .args = Args::Table, .fields = "map_id flag_id value"},
    Call{.domain = "world", .name = "number_get", .summary = "One of the save's 32 game numbers, as the towns' scripts read it.", .takes = "(query: {slot: number})", .returns = "{slot: number, value: number}", .function = NumberGet, .args = Args::Table, .fields = "slot"},
    Call{.domain = "world", .name = "number_set", .summary = "Sets one of the save's game numbers.", .takes = "(request: {slot: number, value: number})", .returns = "{slot: number, previous: number, value: number, changed: boolean}", .phase = Phase::Free, .permission = Permission::Write, .function = NumberSet, .args = Args::Table, .fields = "slot value"},
};

} // namespace

std::span<const Call> GameCalls() {
    return kCalls;
}

} // namespace dc::script
