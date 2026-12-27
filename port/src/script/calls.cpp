// The frameworks' calls scripts make (script/api.hpp; docs/SCRIPTING.md, "Calls"): the save's money, items, weapons, party, flags and numbers,
// read and changed through the quest framework's game (quest::IGame), as a quest's steps change them, so a script and a quest do the same
// thing the same way and the calls run against a test's game as against the save. Names and shapes are Jeffie's API's (pr16) where they fit.

#include "lua.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <format>
#include <limits>
#include <numeric>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "item/framework.hpp"
#include "item/host.hpp"
#include "itemdata.hpp"
#include "quest/framework.hpp"
#include "script/api.hpp"
#include "world/ids.hpp"

namespace dc::script {

namespace {

constexpr std::array<std::string_view, 6> kCharacters = {"toan", "xiao", "goro", "ruby", "ungaga", "osmond"};
// The ailments by name, in quest::Ailment's order, as Jeffie's API names Dark Cloud's.
constexpr std::array<std::string_view, quest::kAilments> kAilmentNames = {"freeze", "stamina", "poison", "curse", "goo"};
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

// A character's ailments by name, a new list on top of the stack.
void PushAilments(lua_State *thread, int character) {
    const int ailments = Game().Ailments(character);
    lua_createtable(thread, std::popcount(static_cast<unsigned>(ailments)), 0);
    int at = 1;
    for (std::size_t ailment = 0; ailment < kAilmentNames.size(); ailment++) {
        if ((ailments & (1 << ailment)) != 0) {
            lua_pushlstring(thread, kAilmentNames[ailment].data(), kAilmentNames[ailment].size());
            lua_rawseti(thread, -2, at++);
        }
    }
}

// The character a request's id names (toan to osmond), or -1.
int CharacterId(lua_State *thread) {
    lua_getfield(thread, 1, "id");
    const char *name = lua_type(thread, -1) == LUA_TSTRING ? lua_tostring(thread, -1) : "";
    const auto  at = std::ranges::find(kCharacters, std::string_view(name));
    lua_pop(thread, 1);
    return at != kCharacters.end() ? static_cast<int>(at - kCharacters.begin()) : -1;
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

int PartySetActive(lua_State *thread) {
    const int character = CharacterId(thread);
    if (character < 0) {
        return Fail(thread, "game.party.set_active: id is a character's, toan to osmond", "invalid_argument");
    }
    const std::string_view name = kCharacters[static_cast<std::size_t>(character)];
    const int              previous = std::clamp(Game().ActiveCharacter(), 0, static_cast<int>(kCharacters.size()) - 1);
    const quest::Switch    refusal = Game().SwitchRefusal(character);
    if (refusal == quest::Switch::NotInDungeon) {
        return Fail(thread, "game.party.set_active: characters are changed in a dungeon only", "failed");
    }
    if (character != previous) {
        const char *refused = nullptr;
        switch (refusal) {
            case quest::Switch::Allowed:
                break;
            case quest::Switch::NotInDungeon:
                refused = "characters are changed in a dungeon only";
                break;
            case quest::Switch::Busy:
                refused = "the character being played is in the middle of an action";
                break;
            case quest::Switch::RestrictedZone:
                refused = "the party can't be changed in this part of the floor";
                break;
            case quest::Switch::OsmondGround:
                refused = "osmond can't be changed where he stands";
                break;
            case quest::Switch::NotInParty:
                return Fail(thread, std::format("game.party.set_active: {} hasn't joined the party", name), "failed");
            case quest::Switch::KnockedOut:
                return Fail(thread, std::format("game.party.set_active: {} is knocked out", name), "failed");
        }
        if (refused != nullptr) {
            return Fail(thread, std::format("game.party.set_active: {}", refused), "failed");
        }
    }
    lua_createtable(thread, 0, 3); // before the change is asked, as the other calls
    Game().AskSwitch(character, CallingPack(thread));
    SetString(thread, "previous", kCharacters[static_cast<std::size_t>(previous)]);
    SetString(thread, "active", name);
    SetBool(thread, "changed", character != previous);
    return 1;
}

int PlayerGet(lua_State *thread) {
    std::string message;
    const int   character = CharacterField(thread, "game.player.get", message);
    if (character < 0) {
        return Fail(thread, message, "invalid_argument");
    }
    lua_createtable(thread, 0, 7);
    FillLife(thread, character);
    PushAilments(thread, character);
    lua_setfield(thread, -2, "ailments");
    return 1;
}

int PlayerStatusRemove(lua_State *thread) {
    std::string message;
    lua_getfield(thread, 1, "status");
    const char *named = lua_type(thread, -1) == LUA_TSTRING ? lua_tostring(thread, -1) : "";
    const auto  at = std::ranges::find(kAilmentNames, std::string_view(named));
    lua_pop(thread, 1);
    if (at == kAilmentNames.end()) {
        return Fail(thread, "game.player.status_remove: status is one of freeze, stamina, poison, curse or goo", "invalid_argument");
    }
    const int character = CharacterField(thread, "game.player.status_remove", message);
    if (character < 0) {
        return Fail(thread, message, "invalid_argument");
    }
    if (Game().CharacterLife(character).hp <= 0) {
        return Fail(thread, std::format("game.player.status_remove: {} is knocked out; reviving is the game's own", kCharacters[static_cast<std::size_t>(character)]),
                    "failed");
    }
    lua_createtable(thread, 0, 6); // before the save changes, as the other calls
    const bool removed = Game().CureAilment(character, static_cast<quest::Ailment>(at - kAilmentNames.begin()));
    SetString(thread, "status", *at);
    SetString(thread, "character", kCharacters[static_cast<std::size_t>(character)]);
    SetNumber(thread, "character_id", character);
    SetBool(thread, "removed", removed);
    SetBool(thread, "active", false);
    PushAilments(thread, character);
    lua_setfield(thread, -2, "ailments");
    return 1;
}

int PlayerThirstSet(lua_State *thread) {
    std::string message;
    lua_getfield(thread, 1, "water");
    const bool sets = !lua_isnil(thread, -1);
    lua_getfield(thread, 1, "restore");
    const bool restores = !lua_isnil(thread, -1);
    lua_pop(thread, 2);
    if (sets == restores) {
        return Fail(thread, "game.player.thirst_set takes exactly one of water or restore", "invalid_argument");
    }
    const char           *field = sets ? "water" : "restore";
    std::optional<double> amount;
    lua_getfield(thread, 1, field);
    if (lua_type(thread, -1) == LUA_TNUMBER && std::abs(lua_tonumber(thread, -1)) <= kMostMoneyCall) {
        amount = lua_tonumber(thread, -1);
    }
    lua_pop(thread, 1);
    if (!amount) {
        return Fail(thread, std::format("game.player.thirst_set: {} is a number from -32,767 to 32,767", field), "invalid_argument");
    }
    const int character = CharacterField(thread, "game.player.thirst_set", message);
    if (character < 0) {
        return Fail(thread, message, "invalid_argument");
    }
    const quest::Life life = Game().CharacterLife(character);
    if (life.hp <= 0) {
        return Fail(thread, std::format("game.player.thirst_set: {} is knocked out; reviving is the game's own", kCharacters[static_cast<std::size_t>(character)]),
                    "failed");
    }
    lua_createtable(thread, 0, 8); // before the save changes, as the other calls
    Game().SetCharacterWater(character, std::clamp(sets ? *amount : life.water + *amount, 0.0, life.max_water));
    const quest::Life now = Game().CharacterLife(character);
    SetString(thread, "character", kCharacters[static_cast<std::size_t>(character)]);
    SetNumber(thread, "character_id", character);
    SetNumber(thread, "previous_water", life.water);
    SetNumber(thread, "water", now.water);
    SetNumber(thread, "max_water", now.max_water);
    SetBool(thread, "drained_out", now.water <= 0.0);
    SetBool(thread, "dried_out", life.water > 0.0 && now.water <= 0.0);
    SetBool(thread, "changed", now.water != life.water);
    return 1;
}

int CharactersGet(lua_State *thread) {
    const int character = CharacterId(thread);
    if (character < 0) {
        return Fail(thread, "game.characters.get: id is a playable character's, toan to osmond", "invalid_argument");
    }
    const quest::IGame *game = quest::Game();
    const bool          playing = game != nullptr && game->InPlay();
    lua_createtable(thread, 0, playing ? 11 : 3);
    SetString(thread, "id", kCharacters[static_cast<std::size_t>(character)]);
    SetString(thread, "kind", "playable");
    SetNumber(thread, "character_id", character);
    if (playing) {
        const quest::Life life = game->CharacterLife(character);
        SetBool(thread, "in_party", character < game->PartySize());
        SetBool(thread, "active", character == game->ActiveCharacter());
        SetNumber(thread, "hp", life.hp);
        SetNumber(thread, "max_hp", life.max_hp);
        SetNumber(thread, "water", life.water);
        SetNumber(thread, "max_water", life.max_water);
        PushAilments(thread, character);
        lua_setfield(thread, -2, "ailments");
    }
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

// Weapons (W2a): a weapon by its ID, and one copy of it a character holds, by character and slot or the first found.

// Retail's broken weapons, one a character, which a break leaves in their hand and Repair Powder mends: stand-ins, given and changed only by
// the game.
constexpr std::array<int, 6> kBrokenWeapons = {game::ITEM_WEAPON_DAGGER_BROKEN, game::ITEM_WEAPON_WOODENSLINGSHOT_BROKEN, game::ITEM_WEAPON_MALLET_BROKEN,
                                               game::ITEM_WEAPON_GOLD_RING_BROKEN, game::ITEM_WEAPON_FIGHTING_STICK_BROKEN, game::ITEM_WEAPON_MACHINE_GUN_BROKEN};
constexpr int                kMostWeaponStat = 99; // endurance, speed, the most durability, an element, a family (retail's caps)
constexpr int                kMostAbsAdd = 32767;

bool Broken(int item) {
    return std::ranges::find(kBrokenWeapons, item) != kBrokenWeapons.end();
}

// The weapon a request's id names, or none (said in message).
const item::Def *WeaponField(lua_State *thread, const char *call, std::string &message) {
    const item::Def *found = nullptr;
    if (lua_istable(thread, 1)) {
        lua_getfield(thread, 1, "id");
        if (lua_type(thread, -1) == LUA_TSTRING) {
            found = item::Find(std::string_view(lua_tostring(thread, -1)));
        }
        lua_pop(thread, 1);
    }
    if (found == nullptr || item::KindOf(found->number) != item::Kind::Weapon) {
        message = std::format("{}: id is a weapon's ID, as vanilla:weapon_dagger", call);
        return nullptr;
    }
    return found;
}

// A character a request names, toan to osmond, one in the party; std::nullopt (said in message) for another, -1 where none is named.
std::optional<int> OptionalCharacter(lua_State *thread, const char *call, std::string &message) {
    int character = -1;
    lua_getfield(thread, 1, "character");
    if (!lua_isnil(thread, -1)) {
        const char *name = lua_type(thread, -1) == LUA_TSTRING ? lua_tostring(thread, -1) : "";
        const auto  at = std::ranges::find(kCharacters, std::string_view(name));
        character = at != kCharacters.end() ? static_cast<int>(at - kCharacters.begin()) : -2;
    }
    lua_pop(thread, 1);
    if (character == -2 || character >= std::min(Game().PartySize(), static_cast<int>(kCharacters.size()))) {
        message = std::format("{}: character is one in the party, toan to osmond", call);
        return std::nullopt;
    }
    return character;
}

struct HeldWeapon {
    int               character = -1;
    int               slot = -1;
    quest::WeaponCopy copy;
};

// The copy of weapon a request means: in its character's slot, both named; else the first of the character's (or, none named, anyone's),
// the one in hand first. None (said in message, with code) where it names no held copy of weapon.
std::optional<HeldWeapon> CopyField(lua_State *thread, const char *call, const item::Def &weapon, std::string &message, const char *&code) {
    code = "invalid_argument";
    const std::optional<int> character = OptionalCharacter(thread, call, message);
    const std::optional<int> slot = character ? WholeField(thread, call, "slot", 0, quest::kWeaponSlots - 1, -1, message) : std::nullopt;
    if (!character || !slot) {
        return std::nullopt;
    }
    if (*slot >= 0 && *character < 0) {
        message = std::format("{}: slot needs character", call);
        return std::nullopt;
    }
    code = "failed";
    const int                 first = *character >= 0 ? *character : 0;
    const int                 last = *character >= 0 ? *character : std::min(Game().PartySize(), static_cast<int>(kCharacters.size())) - 1;
    std::optional<HeldWeapon> found;
    for (int who = first; who <= last; who++) {
        for (int at = *slot >= 0 ? *slot : 0; at <= (*slot >= 0 ? *slot : quest::kWeaponSlots - 1); at++) {
            const std::optional<quest::WeaponCopy> copy = Game().Weapon(who, at);
            if (copy && copy->item == weapon.number && (!found || (copy->equipped && !found->copy.equipped))) {
                found = HeldWeapon{.character = who, .slot = at, .copy = *copy};
            }
        }
        if (found) {
            break;
        }
    }
    if (!found) {
        message = *slot >= 0        ? std::format("{}: {}'s slot {} doesn't hold {}", call, kCharacters[static_cast<std::size_t>(*character)], *slot, weapon.id)
                  : *character >= 0 ? std::format("{}: {} holds no {}", call, kCharacters[static_cast<std::size_t>(*character)], weapon.id)
                                    : std::format("{}: no one holds {}", call, weapon.id);
    } else if (Broken(found->copy.item)) {
        message = std::format("{}: {} is a broken weapon, which only the game changes", call, weapon.id);
        found.reset();
    }
    return found;
}

// A table of names to whole numbers 0..most, as {fire = 10}; fills values at the names given. False (said in message) for another name, value
// or type.
bool NamedValues(lua_State *thread, const char *call, const char *field, std::span<const std::string_view> names, int most, std::span<int> values,
                 std::string &message) {
    if (!lua_istable(thread, -1)) {
        message = std::format("{}: {} is a table of names to numbers", call, field);
        return false;
    }
    lua_pushnil(thread);
    while (lua_next(thread, -2) != 0) {
        const char *name = lua_type(thread, -2) == LUA_TSTRING ? lua_tostring(thread, -2) : "";
        const auto  at = std::ranges::find(names, std::string_view(name));
        const bool  whole = lua_type(thread, -1) == LUA_TNUMBER && lua_tonumber(thread, -1) == std::floor(lua_tonumber(thread, -1));
        if (at == names.end() || !whole || lua_tonumber(thread, -1) < 0 || lua_tonumber(thread, -1) > most) {
            message = std::format("{}: {} takes {} (whole numbers 0 to {})", call, field,
                                  std::accumulate(names.begin() + 1, names.end(), std::string(names.front()),
                                                  [](std::string all, std::string_view name) { return all + ", " + std::string(name); }),
                                  most);
            lua_pop(thread, 2);
            return false;
        }
        values[static_cast<std::size_t>(at - names.begin())] = static_cast<int>(lua_tonumber(thread, -1));
        lua_pop(thread, 1);
    }
    return true;
}

// A copy's table with its elements' and families' tables in it, sized for every field FillCopy sets, so filling it allocates nothing (and a
// script out of memory fails here, before the save changes).
void PushCopyTable(lua_State *thread) {
    lua_createtable(thread, 0, 16);
    lua_createtable(thread, 0, static_cast<int>(item::kWeaponElements.size()));
    lua_setfield(thread, -2, "elements");
    lua_createtable(thread, 0, static_cast<int>(item::kMonsterFamilies.size()));
    lua_setfield(thread, -2, "families");
}

void FillCopy(lua_State *thread, const HeldWeapon &held) {
    const quest::WeaponCopy &copy = held.copy;
    SetString(thread, "character", kCharacters[static_cast<std::size_t>(held.character)]);
    SetNumber(thread, "slot", held.slot);
    SetBool(thread, "equipped", copy.equipped);
    SetNumber(thread, "level", copy.level);
    SetNumber(thread, "attack", copy.attack);
    SetNumber(thread, "endurance", copy.endurance);
    SetNumber(thread, "speed", copy.speed);
    SetNumber(thread, "magic", copy.magic);
    SetNumber(thread, "durability", copy.durability);
    SetNumber(thread, "max_durability", copy.max_durability);
    SetNumber(thread, "abs", copy.abs);
    SetNumber(thread, "abs_max", copy.abs_max);
    SetNumber(thread, "synthesis", copy.synthesis);
    lua_getfield(thread, -1, "elements");
    for (std::size_t i = 0; i < item::kWeaponElements.size(); i++) {
        SetNumber(thread, item::kWeaponElements[i].data(), copy.elements[i]);
    }
    lua_pop(thread, 1);
    lua_getfield(thread, -1, "families");
    for (std::size_t i = 0; i < item::kMonsterFamilies.size(); i++) {
        SetNumber(thread, item::kMonsterFamilies[i].data(), copy.families[i]);
    }
    lua_pop(thread, 1);
}

int WeaponsGet(lua_State *thread) {
    std::string              message;
    const item::Def *const   weapon = WeaponField(thread, "game.weapons.get", message);
    const game::WEAPON_DATA *data = weapon != nullptr ? game::GetWeaponData(weapon->number) : nullptr;
    if (data == nullptr) {
        return Fail(thread, weapon == nullptr ? message : std::format("game.weapons.get: {} has no weapon data", weapon->id), "invalid_argument");
    }
    std::vector<HeldWeapon> held;
    const quest::IGame     *game = quest::Game();
    if (game != nullptr && game->InPlay()) {
        for (int who = 0; who < std::min(game->PartySize(), static_cast<int>(kCharacters.size())); who++) {
            for (int at = 0; at < quest::kWeaponSlots; at++) {
                const std::optional<quest::WeaponCopy> copy = game->Weapon(who, at);
                if (copy && copy->item == weapon->number) {
                    held.push_back({.character = who, .slot = at, .copy = *copy});
                }
            }
        }
    }
    const int owner = item::WeaponOwner(weapon->number);
    lua_createtable(thread, 0, 16);
    SetString(thread, "id", weapon->id);
    SetString(thread, "owner", owner >= 0 && owner < static_cast<int>(kCharacters.size()) ? kCharacters[static_cast<std::size_t>(owner)] : "");
    SetNumber(thread, "attack", data->attack);
    SetNumber(thread, "endurance", data->endurance);
    SetNumber(thread, "speed", data->speed);
    SetNumber(thread, "magic", data->magic);
    SetNumber(thread, "durability", data->durability);
    SetNumber(thread, "attack_max", data->attack_max);
    SetNumber(thread, "magic_max", data->magic_max);
    SetNumber(thread, "sockets", data->hole_num);
    SetBool(thread, "broken", Broken(weapon->number));
    lua_createtable(thread, 0, static_cast<int>(item::kWeaponElements.size()));
    for (std::size_t i = 0; i < item::kWeaponElements.size(); i++) {
        SetNumber(thread, item::kWeaponElements[i].data(), data->elem[i]);
    }
    lua_setfield(thread, -2, "elements");
    lua_createtable(thread, 0, static_cast<int>(item::kMonsterFamilies.size()));
    for (std::size_t i = 0; i < item::kMonsterFamilies.size(); i++) {
        SetNumber(thread, item::kMonsterFamilies[i].data(), data->vs_monster[i]);
    }
    lua_setfield(thread, -2, "families");
    SetNumber(thread, "owned_count", static_cast<double>(held.size()));
    lua_createtable(thread, static_cast<int>(held.size()), 0);
    for (std::size_t i = 0; i < held.size(); i++) {
        PushCopyTable(thread);
        FillCopy(thread, held[i]);
        lua_rawseti(thread, -2, static_cast<int>(i + 1));
    }
    lua_setfield(thread, -2, "instances");
    return 1;
}

int WeaponsGive(lua_State *thread) {
    std::string            message;
    const item::Def *const weapon = WeaponField(thread, "game.weapons.give", message);
    if (weapon == nullptr) {
        return Fail(thread, message, "invalid_argument");
    }
    // Any of the six, joined or not: one not yet joined fails below, as the owner does.
    int character = -1;
    lua_getfield(thread, 1, "character");
    if (!lua_isnil(thread, -1)) {
        const char *name = lua_type(thread, -1) == LUA_TSTRING ? lua_tostring(thread, -1) : "";
        const auto  at = std::ranges::find(kCharacters, std::string_view(name));
        character = at != kCharacters.end() ? static_cast<int>(at - kCharacters.begin()) : -2;
    }
    lua_pop(thread, 1);
    if (character == -2) {
        return Fail(thread, "game.weapons.give: character is toan, xiao, goro, ruby, ungaga or osmond", "invalid_argument");
    }
    const int owner = item::WeaponOwner(weapon->number);
    if (Broken(weapon->number)) {
        return Fail(thread, std::format("game.weapons.give: {} is a broken weapon, which only a break leaves", weapon->id), "invalid_argument");
    }
    if (owner < 0 || owner >= static_cast<int>(kCharacters.size())) {
        return Fail(thread, std::format("game.weapons.give: {} has no owner", weapon->id), "invalid_argument");
    }
    if (character >= 0 && character != owner) {
        return Fail(thread, std::format("game.weapons.give: {} is {}'s; only they can hold it", weapon->id, kCharacters[static_cast<std::size_t>(owner)]),
                    "invalid_argument");
    }
    if (owner >= Game().PartySize()) {
        return Fail(thread, std::format("game.weapons.give: {} hasn't joined the party", kCharacters[static_cast<std::size_t>(owner)]), "failed");
    }
    lua_createtable(thread, 0, 4);
    const int slot = Game().GiveWeapon(weapon->number);
    if (slot < 0) {
        return Fail(thread, std::format("game.weapons.give: {} holds ten weapons", kCharacters[static_cast<std::size_t>(owner)]), "failed");
    }
    SetString(thread, "id", weapon->id);
    SetString(thread, "character", kCharacters[static_cast<std::size_t>(owner)]);
    SetNumber(thread, "slot", slot);
    SetBool(thread, "added", true);
    return 1;
}

int WeaponsDurabilitySet(lua_State *thread) {
    std::string               message;
    const char               *code = "invalid_argument";
    const item::Def *const    weapon = WeaponField(thread, "game.weapons.durability_set", message);
    std::optional<HeldWeapon> held = weapon != nullptr ? CopyField(thread, "game.weapons.durability_set", *weapon, message, code) : std::nullopt;
    if (!held) {
        return Fail(thread, message, code);
    }
    std::optional<double> durability;
    lua_getfield(thread, 1, "durability");
    if (lua_type(thread, -1) == LUA_TNUMBER && lua_tonumber(thread, -1) >= 1.0 && lua_tonumber(thread, -1) <= held->copy.max_durability) {
        durability = lua_tonumber(thread, -1);
    }
    lua_pop(thread, 1);
    if (!durability) {
        return Fail(thread, std::format("game.weapons.durability_set: durability is a number from 1 to this copy's most, {}", held->copy.max_durability),
                    "invalid_argument");
    }
    const double previous = held->copy.durability;
    lua_createtable(thread, 0, 6);
    held->copy.durability = *durability;
    if (!Game().SetWeapon(held->character, held->slot, held->copy)) {
        return Fail(thread, std::format("game.weapons.durability_set: {} has no weapon data", weapon->id), "failed");
    }
    SetString(thread, "id", weapon->id);
    SetString(thread, "character", kCharacters[static_cast<std::size_t>(held->character)]);
    SetNumber(thread, "slot", held->slot);
    SetNumber(thread, "previous", previous);
    SetNumber(thread, "durability", Game().Weapon(held->character, held->slot)->durability);
    SetNumber(thread, "max_durability", held->copy.max_durability);
    return 1;
}

int WeaponsAbsAdd(lua_State *thread) {
    std::string               message;
    const char               *code = "invalid_argument";
    const item::Def *const    weapon = WeaponField(thread, "game.weapons.abs_add", message);
    std::optional<HeldWeapon> held = weapon != nullptr ? CopyField(thread, "game.weapons.abs_add", *weapon, message, code) : std::nullopt;
    if (!held) {
        return Fail(thread, message, code);
    }
    const std::optional<int> amount = WholeField(thread, "game.weapons.abs_add", "amount", -kMostAbsAdd, kMostAbsAdd, std::nullopt, message);
    if (!amount || *amount == 0) {
        return Fail(thread, amount ? "game.weapons.abs_add: amount isn't 0" : message, "invalid_argument");
    }
    const int previous = held->copy.abs;
    lua_createtable(thread, 0, 9);
    held->copy.abs = std::clamp(previous + *amount, 0, held->copy.abs_max);
    if (!Game().SetWeapon(held->character, held->slot, held->copy)) {
        return Fail(thread, std::format("game.weapons.abs_add: {} has no weapon data", weapon->id), "failed");
    }
    SetString(thread, "id", weapon->id);
    SetString(thread, "character", kCharacters[static_cast<std::size_t>(held->character)]);
    SetNumber(thread, "slot", held->slot);
    SetNumber(thread, "level", held->copy.level);
    SetNumber(thread, "previous_abs", previous);
    SetNumber(thread, "abs", held->copy.abs);
    SetNumber(thread, "abs_max", held->copy.abs_max);
    SetNumber(thread, "added", held->copy.abs - previous);
    SetBool(thread, "ready", held->copy.abs >= held->copy.abs_max);
    return 1;
}

int WeaponsStatsSet(lua_State *thread) {
    std::string               message;
    const char               *code = "invalid_argument";
    const item::Def *const    weapon = WeaponField(thread, "game.weapons.stats_set", message);
    std::optional<HeldWeapon> held = weapon != nullptr ? CopyField(thread, "game.weapons.stats_set", *weapon, message, code) : std::nullopt;
    const game::WEAPON_DATA  *data = held ? game::GetWeaponData(held->copy.item) : nullptr;
    if (!held || data == nullptr) {
        return Fail(thread, held ? std::format("game.weapons.stats_set: {} has no weapon data", weapon->id) : message, code);
    }
    const HeldWeapon   before = *held;
    quest::WeaponCopy &copy = held->copy;

    struct Stat {
        const char *field;
        int        *value;
        int         least;
        int         most;
    };

    const std::array stats = {
        Stat{"attack",     &copy.attack,         1, data->attack_max},
        Stat{"endurance",  &copy.endurance,      0, kMostWeaponStat },
        Stat{"speed",      &copy.speed,          0, kMostWeaponStat },
        Stat{"magic",      &copy.magic,          0, data->magic_max },
        Stat{"durability", &copy.max_durability, 1, kMostWeaponStat },
    };
    bool any = false;
    for (const Stat &stat : stats) {
        lua_getfield(thread, 1, stat.field);
        const bool given = !lua_isnil(thread, -1);
        lua_pop(thread, 1);
        if (given) {
            const std::optional<int> value = WholeField(thread, "game.weapons.stats_set", stat.field, stat.least, stat.most, std::nullopt, message);
            if (!value) {
                return Fail(thread, message, "invalid_argument");
            }
            *stat.value = *value;
            any = true;
        }
    }

    struct Named {
        const char                       *field;
        std::span<const std::string_view> names;
        std::span<int>                    values;
    };

    for (const Named &named : {
             Named{"elements", item::kWeaponElements,  copy.elements},
             Named{"families", item::kMonsterFamilies, copy.families}
    }) {
        lua_getfield(thread, 1, named.field);
        if (!lua_isnil(thread, -1)) {
            if (!NamedValues(thread, "game.weapons.stats_set", named.field, named.names, kMostWeaponStat, named.values, message)) {
                lua_pop(thread, 1);
                return Fail(thread, message, "invalid_argument");
            }
            any = true;
        }
        lua_pop(thread, 1);
    }
    if (!any) {
        return Fail(thread, "game.weapons.stats_set: give one of attack, endurance, speed, magic, durability, elements, families", "invalid_argument");
    }
    // Retail's trap gates keep the durability left as the most changes, cut to a lower most.
    copy.durability = std::min(copy.durability, static_cast<double>(copy.max_durability));
    lua_createtable(thread, 0, 4);
    SetString(thread, "id", weapon->id);
    PushCopyTable(thread);
    FillCopy(thread, before);
    lua_setfield(thread, -2, "previous");
    PushCopyTable(thread);
    if (!Game().SetWeapon(held->character, held->slot, copy)) {
        return Fail(thread, std::format("game.weapons.stats_set: {} has no weapon data", weapon->id), "failed");
    }
    held->copy = *Game().Weapon(held->character, held->slot);
    FillCopy(thread, *held);
    lua_setfield(thread, -2, "weapon");
    return 1;
}

#define DC_AILMENT "(\"freeze\" | \"stamina\" | \"poison\" | \"curse\" | \"goo\")"
constexpr std::string_view kLife =
    "{character: string, character_id: number, hp: number, max_hp: number, water: number, max_water: number, ailments: {" DC_AILMENT "}}";
constexpr std::string_view kStatusRemove = "{status: " DC_AILMENT ", character: string, character_id: number, removed: boolean, active: false, ailments: {" DC_AILMENT "}}";
constexpr std::string_view kStatusRemoveTakes = "(request: {status: " DC_AILMENT ", character: string?})";
constexpr std::string_view kThirst = "{character: string, character_id: number, previous_water: number, water: number, max_water: number, "
                                     "drained_out: boolean, dried_out: boolean, changed: boolean}";
constexpr std::string_view kCharacter = "{id: string, kind: \"playable\", character_id: number, in_party: boolean?, active: boolean?, hp: number?, "
                                        "max_hp: number?, water: number?, max_water: number?, ailments: {" DC_AILMENT "}?}";
#undef DC_AILMENT

#define DC_WEAPON_ELEMENTS "{fire: number, ice: number, thunder: number, wind: number, holy: number}"
#define DC_WEAPON_FAMILIES                                                                                                                     \
    "{dragon: number, undead: number, marine: number, rock: number, plant: number, beast: number, sky: number, metal: number, mimic: number, " \
    "mage: number}"
#define DC_WEAPON_COPY                                                                                                                      \
    "{character: string, slot: number, equipped: boolean, level: number, attack: number, endurance: number, speed: number, magic: number, " \
    "durability: number, max_durability: number, abs: number, abs_max: number, synthesis: number, elements: " DC_WEAPON_ELEMENTS            \
    ", families: " DC_WEAPON_FAMILIES "}"
constexpr std::string_view kWeapon =
    "{id: string, owner: string, attack: number, endurance: number, speed: number, magic: number, durability: number, attack_max: number, "
    "magic_max: number, sockets: number, broken: boolean, elements: " DC_WEAPON_ELEMENTS ", families: " DC_WEAPON_FAMILIES
    ", owned_count: number, instances: {" DC_WEAPON_COPY "}}";
constexpr std::string_view kWeaponStats = "(request: {id: string, character: string?, slot: number?, attack: number?, endurance: number?, "
                                          "speed: number?, magic: number?, durability: number?, elements: {[string]: number}?, families: {[string]: number}?})";
constexpr std::string_view kWeaponStatsResult = "{id: string, previous: " DC_WEAPON_COPY ", weapon: " DC_WEAPON_COPY "}";
#undef DC_WEAPON_COPY
#undef DC_WEAPON_FAMILIES
#undef DC_WEAPON_ELEMENTS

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
    Call{.domain = "party", .name = "set_active", .summary = "Changes the character being played, in a dungeon, where the game's own change would let the player.", .takes = "(request: {id: string})", .returns = "{previous: string, active: string, changed: boolean}", .phase = Phase::Free, .permission = Permission::Write, .function = PartySetActive, .args = Args::Table, .fields = "id"},
    Call{.domain = "player", .name = "status_remove", .summary = "Cures one of a character's ailments, as a cure item does.", .takes = kStatusRemoveTakes, .returns = kStatusRemove, .phase = Phase::Free, .permission = Permission::Write, .function = PlayerStatusRemove, .args = Args::Table, .fields = "status character"},
    Call{.domain = "player", .name = "thirst_set", .summary = "Sets a character's water (water) or adds to it (restore; less with a negative amount), 0 to its most.", .takes = "(request: {water: number?, restore: number?, character: string?})", .returns = kThirst, .phase = Phase::Free, .permission = Permission::Write, .function = PlayerThirstSet, .args = Args::Table, .fields = "water restore character"},
    Call{.domain = "characters", .name = "get", .summary = "A playable character by ID; with a save being played, whether they've joined, their life, water and ailments.", .takes = "(request: {id: string})", .returns = kCharacter, .phase = Phase::Any, .function = CharactersGet, .args = Args::Table, .fields = "id"},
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
    Call{.domain = "weapons", .name = "get", .summary = "A weapon's starting stats, and every copy of it the party holds.", .takes = "(request: {id: string})", .returns = kWeapon, .phase = Phase::Any, .function = WeaponsGet, .args = Args::Table, .fields = "id"},
    Call{.domain = "weapons", .name = "give", .summary = "Gives a weapon to its owner, into their first empty slot, as a treasure box does, while they hold fewer than ten.", .takes = "(request: {id: string, character: string?})", .returns = "{id: string, character: string, slot: number, added: true}", .phase = Phase::Free, .permission = Permission::Write, .function = WeaponsGive, .args = Args::Table, .fields = "id character"},
    Call{.domain = "weapons", .name = "durability_set", .summary = "Sets a held weapon's durability, 1 to its most, fractions and all.", .takes = "(request: {id: string, durability: number, character: string?, slot: number?})", .returns = "{id: string, character: string, slot: number, previous: number, durability: number, max_durability: number}", .phase = Phase::Free, .permission = Permission::Write, .function = WeaponsDurabilitySet, .args = Args::Table, .fields = "id durability character slot"},
    Call{.domain = "weapons", .name = "abs_add", .summary = "Adds ABS to a held weapon (or takes it, with a negative amount), 0 to what its next level takes; it doesn't level up by itself.", .takes = "(request: {id: string, amount: number, character: string?, slot: number?})", .returns = "{id: string, character: string, slot: number, level: number, previous_abs: number, abs: number, abs_max: number, added: number, ready: boolean}", .phase = Phase::Free, .permission = Permission::Write, .function = WeaponsAbsAdd, .args = Args::Table, .fields = "id amount character slot"},
    Call{.domain = "weapons", .name = "stats_set", .summary = "Sets a held weapon's stats, most durability, elements and families, within retail's caps.", .takes = kWeaponStats, .returns = kWeaponStatsResult, .phase = Phase::Free, .permission = Permission::Write, .function = WeaponsStatsSet, .args = Args::Table, .fields = "id character slot attack endurance speed magic durability elements families"},
};

} // namespace

std::span<const Call> GameCalls() {
    return kCalls;
}

} // namespace dc::script
