// The frameworks' calls scripts make (script/api.hpp; docs/SCRIPTING.md, "Calls"): the save's money, items, weapons, party, flags and numbers,
// read and changed through the quest framework's game (quest::IGame), as a quest's steps change them, so a script and a quest do the same
// thing the same way and the calls run against a test's game as against the save. Names and shapes are Jeffie's API's (pr16) where they fit.

#include "lua.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cctype>
#include <cmath>
#include <format>
#include <initializer_list>
#include <limits>
#include <map>
#include <numeric>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "combat/control.hpp"
#include "combat/poise.hpp"
#include "dialog/framework.hpp"
#include "dialog/script_choice.hpp"
#include "dun/gameloop.hpp"
#include "dungeon/hooks.hpp"
#include "dungeon/layout.hpp"
#include "economy/wallet.hpp"
#include "enemies/floors.hpp"
#include "enemies/species.hpp"
#include "gamepad.hpp"
#include "hooks/hooks.hpp"
#include "input/pack_actions.hpp"
#include "item/framework.hpp"
#include "item/host.hpp"
#include "localize/localize.hpp"
#include "itemdata.hpp"
#include "platform/input.hpp"
#include "quest/framework.hpp"
#include "script/api.hpp"
#include "script/attach.hpp"
#include "script/bridges.hpp"
#include "script/host.hpp"
#include "shop/stock.hpp"
#include "text/caption_text.hpp"
#include "ui/boss_caption.hpp"
#include "ui/notices.hpp"
#include "ui/script_hud.hpp"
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

// What this game offers scripts (Jeffie's api.supports and api.list): every call, event and hook, which a later 1.x never takes away
// (docs/MODDING.md, "What stays working").
constexpr std::string_view PhaseWord(Phase phase) {
    return phase == Phase::Any ? "any" : phase == Phase::Play ? "play" : phase == Phase::Save ? "save" : "free";
}

const Call *CallNamed(std::string_view name) {
    if (name.starts_with("game.")) {
        name.remove_prefix(5);
    }
    for (const Call &call : Calls()) {
        if (name.size() == call.domain.size() + 1 + call.name.size() && name.starts_with(call.domain) && name[call.domain.size()] == '.' &&
            name.ends_with(call.name)) {
            return &call;
        }
    }
    return nullptr;
}

// A name as each kind answers to it: a call with or without game., an event as the calling pack subscribes to it, a hook by its ID, an
// attached script's handler or decision by its method's name. routed: a MoonFactory pack's meaning of an event's name led elsewhere.
std::string_view KindOf(lua_State *thread, std::string_view name, bool &routed) {
    routed = false;
    if (!SubscribedEvent(thread, name, routed).empty()) {
        return "event";
    }
    if (routed) {
        return {};
    }
    if (CallNamed(name) != nullptr) {
        return "call";
    }
    if (hooks::Find(name) != nullptr) {
        return "hook";
    }
    if (std::ranges::any_of(AttachHandlers(), [name](const AttachHandler &handler) { return handler.name == name; })) {
        return "handler";
    }
    if (std::ranges::any_of(AttachDecisions(), [name](const AttachDecision &decision) { return decision.name == name; })) {
        return "decision";
    }
    return {};
}

int ApiSupports(lua_State *thread) {
    std::size_t length = 0;
    const char *chars = lua_type(thread, 1) == LUA_TSTRING ? lua_tolstring(thread, 1, &length) : nullptr;
    if (chars == nullptr) {
        return Fail(thread, "game.api.supports: give a call's, an event's, a hook's or an attached script's handler's name, as \"items.give\", \"game.runtime.started\", \"vanilla:combat.monster_damage\" or \"on_used\"", "invalid_argument");
    }
    const std::string_view path(chars, length);
    bool                   routed = false;
    const std::string_view kind = KindOf(thread, path, routed);
    lua_createtable(thread, 0, 5);
    SetString(thread, "path", path);
    SetBool(thread, "supported", !kind.empty());
    SetString(thread, "status", kind.empty() ? "unsupported" : "supported");
    SetString(thread, "reason", !kind.empty() ? "" : routed ? "not sent by this game yet (this pack's MoonFactory meaning)" : "not in this game (docs/MOONFACTORY.md: what stands for each of Jeffie's operations)");
    if (!kind.empty()) {
        SetString(thread, "kind", kind);
    }
    return 1;
}

// One entry of api.list, as Jeffie's records begin (every one offered, so supported), and the game's version it came in.
void ListEntry(lua_State *thread, int fields, std::string_view path, std::string_view kind, std::string_view summary, std::string_view since) {
    lua_createtable(thread, 0, fields + 7);
    SetString(thread, "path", path);
    SetString(thread, "kind", kind);
    SetString(thread, "summary", summary);
    SetString(thread, "since", since);
    SetBool(thread, "supported", true);
    SetString(thread, "status", "supported");
    SetString(thread, "reason", "");
}

int ApiList(lua_State *thread) {
    const std::span<const Call>           calls = Calls();
    const std::span<const EventInfo>      events = Events();
    const std::vector<hooks::Hook *>     &all = hooks::All();
    const std::span<const AttachHandler>  handlers = AttachHandlers();
    const std::span<const AttachDecision> decisions = AttachDecisions();
    lua_createtable(thread, static_cast<int>(calls.size() + events.size() + all.size() + handlers.size() + decisions.size()), 0);
    int at = 1;
    for (const Call &call : calls) {
        ListEntry(thread, 4, std::string(call.domain) + "." + std::string(call.name), "call", call.summary, call.since);
        SetString(thread, "domain", call.domain);
        SetString(thread, "operation", call.name);
        SetString(thread, "phase", PhaseWord(call.phase));
        SetString(thread, "permission", call.permission == Permission::Read ? "game.read" : "game.write");
        lua_rawseti(thread, -2, at++);
    }
    for (const EventInfo &event : events) {
        // As the calling pack's subscription takes the name: a pack written for MoonFactory hears another event by it, or none.
        bool                   routed = false;
        const std::string_view heard = SubscribedEvent(thread, event.name, routed);
        if (heard.empty()) {
            continue;
        }
        const auto meant = std::ranges::find(events, heard, &EventInfo::name);
        ListEntry(thread, 1, event.name, "event", meant != events.end() ? meant->summary : event.summary, meant != events.end() ? meant->since : event.since);
        if (!event.alias.empty()) {
            SetString(thread, "alias", event.alias);
        }
        lua_rawseti(thread, -2, at++);
    }
    for (const hooks::Hook *hook : all) {
        ListEntry(thread, 1, hook->Declared().id, "hook", hook->Declared().summary, hook->Declared().since);
        SetBool(thread, "scripts", hook->TakesScripts());
        lua_rawseti(thread, -2, at++);
    }
    for (const AttachHandler &handler : handlers) {
        ListEntry(thread, 2, handler.name, "handler", std::format("an attached {} script's handler of {}", OfWord(handler.of), Events()[static_cast<std::size_t>(handler.event)].name), handler.since);
        SetString(thread, "of", OfWord(handler.of));
        SetString(thread, "event", Events()[static_cast<std::size_t>(handler.event)].name);
        lua_rawseti(thread, -2, at++);
    }
    for (const AttachDecision &decision : decisions) {
        ListEntry(thread, 2, decision.name, "decision", std::format("an attached {} script's part in {}", OfWord(decision.of), decision.hook), decision.since);
        SetString(thread, "of", OfWord(decision.of));
        SetString(thread, "hook", decision.hook);
        lua_rawseti(thread, -2, at++);
    }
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
    {
        const economy::ScriptCallScope scope; // game.money.changed tells it as the script's
        Game().EarnMoney(*amount);
    }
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
    bool spent = false;
    {
        const economy::ScriptCallScope scope; // game.money.changed tells it as the script's
        spent = Game().SpendMoney(*amount);
    }
    if (!spent) {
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
    {
        const script::ItemCallScope scope;
        while (added < *count && Game().GiveItem(item->number)) {
            added++;
        }
    }
    if (added > 0 && script::Listens(script::Event::ItemGiven)) {
        script::PostItemGiven(item->number, added, "script");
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
    {
        const script::ItemCallScope scope;
        while (removed < *count && Game().TakeItem(item->number)) {
            removed++;
        }
    }
    if (removed > 0 && script::Listens(script::Event::ItemRemoved)) {
        script::PostItemRemoved(item->number, removed, "script");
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

std::optional<double> FiniteField(lua_State *thread, const char *field);

// The action gauge, the active character's stamina (docs/COMBAT_FRAMEWORK.md, "Stamina"): a dungeon's alone.
int PlayerStaminaGet(lua_State *thread) {
    const std::optional<double> stamina = quest::Game() != nullptr ? Game().Stamina() : std::nullopt;
    if (!stamina) {
        return Fail(thread, "game.player.stamina_get: the action gauge is a dungeon's", "failed");
    }
    lua_createtable(thread, 0, 2);
    SetNumber(thread, "stamina", *stamina);
    SetNumber(thread, "max_stamina", 100.0);
    return 1;
}

int PlayerStaminaSet(lua_State *thread) {
    const std::optional<double> stamina = FiniteField(thread, "stamina");
    const std::optional<double> add = FiniteField(thread, "add");
    if (stamina.has_value() == add.has_value()) {
        return Fail(thread, "game.player.stamina_set takes stamina (0 to 100) or add (more, or less with a negative number), one of them", "invalid_argument");
    }
    const std::optional<double> previous = quest::Game() != nullptr ? Game().Stamina() : std::nullopt;
    if (!previous) {
        return Fail(thread, "game.player.stamina_set: the action gauge is a dungeon's", "failed");
    }
    const double now = std::clamp(stamina ? *stamina : *previous + *add, 0.0, 100.0);
    Game().SetStamina(now);
    lua_createtable(thread, 0, 3);
    SetNumber(thread, "previous", *previous);
    SetNumber(thread, "stamina", now);
    SetNumber(thread, "max_stamina", 100.0);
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

// A script's transition: to a town or a dungeon the world map offers, asked from a town's ground as the player walks freely, made at the
// town's next frame of walking as the Move menu makes one (quest::IGame::AskTransition).
int WorldTransition(lua_State *thread) {
    constexpr const char *kCall = "game.world.transition";
    lua_getfield(thread, 1, "id");
    std::string id = lua_type(thread, -1) == LUA_TSTRING ? lua_tostring(thread, -1) : "";
    lua_pop(thread, 1);
    if (id.empty()) {
        return Fail(thread, std::format("{}: id is a town's or a dungeon's ID, as \"vanilla:matataki\"", kCall), "invalid_argument");
    }
    // A bare name is the game's own, as documents take it.
    if (!id.contains(':')) {
        id = "vanilla:" + id;
    }
    std::optional<std::pair<quest::TransitionTo, int>> place;
    for (int town = 0; town < world::kTowns && !place; town++) {
        if (world::TownId(town) == id) {
            place = {quest::TransitionTo::Town, town};
        }
    }
    for (int dungeon = 0; dungeon < world::kDungeons && !place; dungeon++) {
        if (world::DungeonId(dungeon) == id) {
            place = {quest::TransitionTo::Dungeon, dungeon};
        }
    }
    if (!place) {
        return Fail(thread, std::format("{}: {} is no town or dungeon", kCall, id), "invalid_argument");
    }
    const quest::Transition answer = Game().AskTransition(place->first, place->second);
    if (answer == quest::Transition::NotInTown) {
        return Fail(thread, std::format("{}: only from a town's ground, as its Move menu (not a dungeon or a building)", kCall), "failed");
    }
    if (answer == quest::Transition::NotOffered) {
        return Fail(thread, std::format("{}: the world map doesn't offer {} now", kCall, id), "failed");
    }
    lua_createtable(thread, 0, 4);
    SetString(thread, "id", id);
    SetString(thread, "context", place->first == quest::TransitionTo::Town ? "town" : "dungeon");
    SetBool(thread, "queued", answer == quest::Transition::Asked);
    SetBool(thread, "changed", answer == quest::Transition::Asked);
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
    lua_createtable(thread, 0, 19);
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
    const item::WeaponScales scales = item::ScalesOf(weapon->number);
    SetNumber(thread, "poise_scale", scales.poise);
    SetNumber(thread, "stamina_scale", scales.stamina);
    SetNumber(thread, "guard_cost_scale", scales.guard_cost);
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

// A string field of the request, or nothing where it's missing or another type.
std::optional<std::string> StringField(lua_State *thread, const char *field) {
    std::optional<std::string> value;
    if (lua_istable(thread, 1)) {
        lua_getfield(thread, 1, field);
        if (lua_type(thread, -1) == LUA_TSTRING) {
            std::size_t size = 0;
            const char *text = lua_tolstring(thread, -1, &size);
            value.emplace(text, size);
        }
        lua_pop(thread, 1);
    }
    return value;
}

bool HasField(lua_State *thread, const char *field) {
    if (!lua_istable(thread, 1)) {
        return false;
    }
    lua_getfield(thread, 1, field);
    const bool has = !lua_isnil(thread, -1);
    lua_pop(thread, 1);
    return has;
}

int ShopsGet(lua_State *thread) {
    std::string                message;
    const bool                 by_id = HasField(thread, "id");
    const bool                 by_number = HasField(thread, "shop_no");
    const shop::Stock         *stock = nullptr;
    std::optional<std::string> id;
    if (by_id == by_number) {
        return Fail(thread, "game.shops.get takes exactly one of id or shop_no", "invalid_argument");
    }
    if (by_id) {
        id = StringField(thread, "id");
        stock = id ? shop::Find(std::string_view(*id)) : nullptr;
        if (stock == nullptr) {
            return Fail(thread, "game.shops.get: id is a shop's ID, as vanilla:gaffer", "invalid_argument");
        }
    } else {
        const std::optional<int> number = WholeField(thread, "game.shops.get", "shop_no", 0, shop::kRetailShops - 1, std::nullopt, message);
        stock = number ? shop::Find(*number) : nullptr;
        if (stock == nullptr) {
            return Fail(thread, message.empty() ? "game.shops.get: no such shop" : message, "invalid_argument");
        }
    }
    const std::vector<shop::Good> goods = shop::OnSale(*stock);
    // As the board prices them: the first entry giving an item a price sets every cell of that item's (shop::BeginVisit).
    std::map<int, int> priced;
    for (const shop::Good &good : goods) {
        if (good.price >= 0) {
            priced.emplace(good.item, good.price);
        }
    }
    lua_createtable(thread, 0, 6);
    SetString(thread, "id", stock->id);
    SetNumber(thread, "shop_no", stock->shop_no);
    SetString(thread, "keeper", stock->keeper);
    SetString(thread, "currency", "gilda");
    SetNumber(thread, "item_count", static_cast<double>(goods.size()));
    lua_createtable(thread, static_cast<int>(goods.size()), 0);
    for (std::size_t at = 0; at < goods.size(); at++) {
        const shop::Good                 &good = goods[at];
        const std::optional<shop::Prices> own = shop::ItemPrices(good.item);
        const item::Def                  *def = item::Find(good.item);
        lua_createtable(thread, 0, 4);
        SetNumber(thread, "slot", static_cast<double>(at));
        SetString(thread, "id", def != nullptr ? std::string_view(def->id) : std::string_view());
        const auto given = priced.find(good.item);
        SetNumber(thread, "buy_price", given != priced.end() ? given->second : own ? own->buy
                                                                                   : 0);
        SetNumber(thread, "sell_price", own ? own->sell : 0);
        lua_rawseti(thread, -2, static_cast<int>(at + 1));
    }
    lua_setfield(thread, -2, "items");
    return 1;
}

constexpr int kGalleryOfTime = 5;

int DungeonsGet(lua_State *thread) {
    const std::optional<std::string> id = StringField(thread, "id");
    int                              dungeon = -1;
    for (int at = 0; id && at < world::kDungeons; at++) {
        if (world::DungeonId(at) == *id) {
            dungeon = at;
        }
    }
    if (dungeon < 0) {
        return Fail(thread, "game.dungeons.get: id is a dungeon's ID, as vanilla:divine_beast_cave", "invalid_argument");
    }
    const quest::IGame *game = quest::Game();
    const bool          playing = game != nullptr && game->InPlay();
    lua_createtable(thread, 0, 5);
    SetString(thread, "id", *id);
    SetNumber(thread, "native_id", dungeon);
    // The floors its floor select shows: the Gallery of Time's last list is the final battle's, which has no year (BtGetFloorLevel).
    int floors = 0;
    for (int floor = 0; floor < enemies::FloorCount(dungeon); floor++) {
        floors += dungeon != kGalleryOfTime || game::BtGetFloorLevel(floor) != 0 ? 1 : 0;
    }
    SetNumber(thread, "floor_count", floors);
    if (playing) {
        const int deepest = game->DeepestFloor(dungeon);
        if (deepest >= 0) {
            // The final battle's list counts as the last floor, as the floor select counts it.
            SetNumber(thread, "deepest_floor_reached", std::min(deepest + 1, floors));
        }
        SetBool(thread, "started", game->DungeonCount(dungeon) > 0 || deepest >= 0);
    }
    return 1;
}

// A seed kept, as a script sees it: the number, or "random" for none.
void SetSeed(lua_State *thread, const char *field, std::optional<int> seed) {
    if (seed) {
        SetNumber(thread, field, *seed);
    } else {
        SetString(thread, field, "random");
    }
}

int DungeonsSetSeed(lua_State *thread) {
    std::optional<int> seed;
    if (HasField(thread, "seed")) {
        std::string message;
        seed = WholeField(thread, "game.dungeons.set_seed", "seed", 0, std::numeric_limits<int>::max(), std::nullopt, message);
        if (!seed) {
            return Fail(thread, message, "invalid_argument");
        }
    }
    const std::optional<int> previous = dungeon::KeptSeed();
    lua_createtable(thread, 0, 2); // before the seed changes: a script out of memory fails here, with nothing changed (the table's two
                                   // small fields after it are all but sure to fit)
    dungeon::SetKeptSeed(seed);
    SetSeed(thread, "seed", seed);
    SetSeed(thread, "previous", previous);
    return 1;
}

// More rooms, monsters and treasure boxes on the random floors built from now on (Jeffie's dungeons.set_modifiers), within the game's
// tables: every pack's added together, a pack's replaced by its next call, {} taking it away, not saved (dungeon/layout.hpp).
int DungeonsSetModifiers(lua_State *thread) {
    constexpr const char *kCall = "game.dungeons.set_modifiers";
    std::string           message;
    const std::optional<int> rooms = WholeField(thread, kCall, "rooms", 0, 300, 0, message);
    const std::optional<int> monsters = rooms ? WholeField(thread, kCall, "monsters", 0, 300, 0, message) : std::nullopt;
    const std::optional<int> chests = monsters ? WholeField(thread, kCall, "chests", -100, 300, 0, message) : std::nullopt;
    if (!chests) {
        return Fail(thread, message, "invalid_argument");
    }
    if (HasField(thread, "chest_value")) {
        const std::optional<int> value = WholeField(thread, kCall, "chest_value", 0, 300, 0, message);
        if (!value || *value != 0) {
            return Fail(thread, std::format("{}: chest_value can only be 0: the game's treasure boxes hold items, never Gilda", kCall), "invalid_argument");
        }
    }
    lua_createtable(thread, 0, 4); // before anything changes: a script out of memory fails here, with nothing changed
    dungeon::SetModifiers(std::string(CallingPack(thread)), {.rooms = *rooms, .monsters = *monsters, .boxes = *chests});
    const dungeon::Modifiers total = dungeon::TotalModifiers();
    SetNumber(thread, "rooms", total.rooms);
    SetNumber(thread, "monsters", total.monsters);
    SetNumber(thread, "chests", total.boxes);
    SetNumber(thread, "chest_value", 0);
    return 1;
}

// How many rooms the random floors built from now on have, the square they're placed in and their sizes (Jeffie's dungeons.set_layout),
// within the game's 20 by 20 grid and 16 rooms: the latest pack's layout wins, {} takes the calling pack's away, not saved.
int DungeonsSetLayout(lua_State *thread) {
    constexpr const char *kCall = "game.dungeons.set_layout";
    std::string           message;
    const bool            any = HasField(thread, "rooms") || HasField(thread, "area") || HasField(thread, "room_min") || HasField(thread, "room_max");
    std::optional<dungeon::Layout> layout;
    if (any) {
        if (!HasField(thread, "rooms")) {
            return Fail(thread, std::format("{}: rooms is needed, unless the table is empty for the game's own layout", kCall), "invalid_argument");
        }
        const std::optional<int> rooms = WholeField(thread, kCall, "rooms", dungeon::kLeastRooms, dungeon::kMostRooms, std::nullopt, message);
        const std::optional<int> area = rooms ? WholeField(thread, kCall, "area", dungeon::kLeastArea, dungeon::kMostArea, dungeon::kGameArea, message) : std::nullopt;
        const std::optional<int> least = area ? WholeField(thread, kCall, "room_min", dungeon::kLeastSide, dungeon::kMostSide, dungeon::kGameLeastSide, message) : std::nullopt;
        const std::optional<int> most = least ? WholeField(thread, kCall, "room_max", dungeon::kLeastSide, dungeon::kMostSide, std::max(dungeon::kGameMostSide, *least), message)
                                              : std::nullopt;
        if (!most) {
            return Fail(thread, message, "invalid_argument");
        }
        layout = dungeon::Layout{.rooms = *rooms, .area = *area, .least_side = *least, .most_side = std::max(*most, *least)};
        // Two rooms must fit the square: the builder keeps a square clear before a room and two after it.
        if (layout->area < 2 * layout->least_side + 2) {
            return Fail(thread, std::format("{}: area {} must hold two rooms of its smallest, at least {} squares", kCall, layout->area, 2 * layout->least_side + 2),
                        "invalid_argument");
        }
    }
    lua_createtable(thread, 0, 6); // before anything changes: a script out of memory fails here, with nothing changed
    dungeon::SetLayout(std::string(CallingPack(thread)), layout);
    const std::optional<dungeon::Layout> now = dungeon::CurrentLayout();
    if (now) {
        SetNumber(thread, "rooms", now->rooms);
    } else {
        SetString(thread, "rooms", "native");
    }
    const dungeon::Layout shown = now.value_or(dungeon::Layout{});
    SetNumber(thread, "area", shown.area);
    SetNumber(thread, "room_min", shown.least_side);
    SetNumber(thread, "room_max", shown.most_side);
    SetNumber(thread, "grid", dungeon::kGrid);
    SetNumber(thread, "room_limit", dungeon::kMostRooms);
    return 1;
}

int SaveSlotId(lua_State *thread) {
    const quest::IGame *game = quest::Game();
    const bool          playing = game != nullptr && game->InPlay();
    const int           slot = playing ? game->SaveSlot() : 0;
    const int           character = playing ? game->SaveCharacter() : 0;
    lua_createtable(thread, 0, 2);
    if (slot > 0) {
        SetNumber(thread, "slot_id", slot);
    }
    if (character > 0) {
        SetNumber(thread, "character", character);
    }
    return 1;
}

// A quest's ID names its pack before the colon: a pack's own are "<its ID>:...", the game's own have none.
bool PacksQuest(std::string_view quest, std::string_view pack) {
    return !pack.empty() && quest.size() > pack.size() + 1 && quest.starts_with(pack) && quest[pack.size()] == ':';
}

std::string_view QuestStatus(const quest::Definition &quest, const quest::Progress &progress) {
    return progress.stage == quest.Stages().front() ? "registered" : progress.stage == quest.Stages().back() ? "completed"
                                                                                                             : "active";
}

// A quest's record, a new table on top of the stack: id, stage, stages, status and its numbers.
void PushQuest(lua_State *thread, const quest::Definition &quest, const quest::Progress &progress) {
    lua_createtable(thread, 0, 5);
    SetString(thread, "id", quest.Id());
    SetString(thread, "stage", progress.stage);
    SetString(thread, "status", QuestStatus(quest, progress));
    lua_createtable(thread, static_cast<int>(quest.Stages().size()), 0);
    for (std::size_t at = 0; at < quest.Stages().size(); at++) {
        lua_pushlstring(thread, quest.Stages()[at].data(), quest.Stages()[at].size());
        lua_rawseti(thread, -2, static_cast<int>(at + 1));
    }
    lua_setfield(thread, -2, "stages");
    lua_createtable(thread, 0, static_cast<int>(progress.vars.size()));
    for (const auto &[name, value] : progress.vars) {
        SetNumber(thread, name.c_str(), value);
    }
    lua_setfield(thread, -2, "vars");
}

int QuestsGet(lua_State *thread) {
    if (HasField(thread, "id")) {
        const std::optional<std::string> id = StringField(thread, "id");
        const quest::Definition         *quest = id ? quest::Find(*id) : nullptr;
        const quest::Progress           *progress = id ? quest::FindProgress(*id) : nullptr;
        if (quest == nullptr || progress == nullptr) {
            return Fail(thread, "game.quests.get: id is a quest's ID, as mypack:lost_ring", "invalid_argument");
        }
        PushQuest(thread, *quest, *progress);
        return 1;
    }
    const std::string_view   pack = CallingPack(thread);
    std::vector<std::string> own;
    for (std::string &id : quest::Ids()) {
        if (PacksQuest(id, pack)) {
            own.push_back(std::move(id));
        }
    }
    lua_createtable(thread, 0, 1);
    lua_createtable(thread, static_cast<int>(own.size()), 0);
    int at = 1;
    for (const std::string &id : own) {
        const quest::Definition *quest = quest::Find(id);
        const quest::Progress   *progress = quest::FindProgress(id);
        if (quest != nullptr && progress != nullptr) {
            PushQuest(thread, *quest, *progress);
            lua_rawseti(thread, -2, at++);
        }
    }
    lua_setfield(thread, -2, "quests");
    return 1;
}

// The pack's own quest a request names, or none (said, with its code, in message and code).
const quest::Definition *OwnQuest(lua_State *thread, const char *call, std::string &message, const char *&code) {
    const std::optional<std::string> id = StringField(thread, "id");
    code = "invalid_argument";
    if (!id) {
        message = std::format("{}: id is a quest's ID, as mypack:lost_ring", call);
        return nullptr;
    }
    if (!PacksQuest(*id, CallingPack(thread))) {
        message = std::format("{}: {} isn't this pack's quest; a pack changes only its own, {}:...", call, *id, CallingPack(thread));
        return nullptr;
    }
    const quest::Definition *quest = quest::Find(*id);
    if (quest == nullptr || quest::FindProgress(*id) == nullptr) {
        message = std::format("{}: {} isn't registered (no such quest document loaded)", call, *id);
        code = "failed";
    }
    return quest;
}

int QuestsStart(lua_State *thread) {
    std::string              message;
    const char              *code = nullptr;
    const quest::Definition *quest = OwnQuest(thread, "game.quests.start", message, code);
    if (quest == nullptr) {
        return Fail(thread, message, code);
    }
    const std::vector<std::string>  &stages = quest->Stages();
    const std::optional<std::string> asked = StringField(thread, "stage");
    if (HasField(thread, "stage") && (!asked || !quest->HasStage(*asked) || *asked == stages.front())) {
        return Fail(thread, std::format("game.quests.start: stage is one of {}'s stages after its first", quest->Id()), "invalid_argument");
    }
    if (stages.size() < 2) {
        return Fail(thread, std::format("game.quests.start: {} has one stage; there's nothing to start", quest->Id()), "failed");
    }
    const quest::Progress &progress = *quest::FindProgress(quest->Id());
    if (progress.stage == stages.back()) {
        return Fail(thread, std::format("game.quests.start: {} is completed", quest->Id()), "failed");
    }
    const bool started = progress.stage != stages.front();
    lua_createtable(thread, 0, 4); // before the save changes, as the other calls
    if (!started) {
        quest::ChangeStage(quest->Id(), asked ? *asked : stages[1]);
        quest::Evaluate();
    }
    SetString(thread, "id", quest->Id());
    SetString(thread, "stage", progress.stage);
    SetString(thread, "status", QuestStatus(*quest, progress));
    SetBool(thread, "idempotent", started);
    return 1;
}

int QuestsAdvance(lua_State *thread) {
    std::string              message;
    const char              *code = nullptr;
    const quest::Definition *quest = OwnQuest(thread, "game.quests.advance", message, code);
    if (quest == nullptr) {
        return Fail(thread, message, code);
    }
    const std::optional<std::string> objective = StringField(thread, "objective");
    const auto                       named = [](char c) { return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '_' || c == '.' || c == '-'; };
    if (!objective || objective->empty() || objective->size() > 64 || !std::ranges::all_of(*objective, named)) {
        return Fail(thread, "game.quests.advance: objective is one of the quest's numbers, 1 to 64 of a-z, A-Z, 0-9, _, . and -", "invalid_argument");
    }
    const std::optional<int> amount = WholeField(thread, "game.quests.advance", "amount", 1, 1000000000, 1, message);
    if (!amount) {
        return Fail(thread, message, "invalid_argument");
    }
    const quest::Progress &progress = *quest::FindProgress(quest->Id());
    if (progress.stage == quest->Stages().back()) {
        return Fail(thread, std::format("game.quests.advance: {} is completed", quest->Id()), "failed");
    }
    const auto found = progress.vars.find(*objective);
    const int  previous = found != progress.vars.end() ? found->second : 0;
    const int  now = previous > std::numeric_limits<int>::max() - *amount ? std::numeric_limits<int>::max() : previous + *amount;
    lua_createtable(thread, 0, 6); // before the save changes, as the other calls
    quest::ChangeVar(quest->Id(), *objective, [now](int) { return now; });
    quest::Evaluate();
    SetString(thread, "id", quest->Id());
    SetString(thread, "objective", *objective);
    SetNumber(thread, "progress", now);
    SetNumber(thread, "advanced", now - previous);
    SetString(thread, "stage", progress.stage);
    SetString(thread, "status", QuestStatus(*quest, progress));
    return 1;
}

int AudioSePlay(lua_State *thread) {
    std::string              message;
    const std::optional<int> effect = WholeField(thread, "game.audio.se_play", "se", 0, quest::kSoundEffects - 1, std::nullopt, message);
    const std::optional<int> volume = effect ? WholeField(thread, "game.audio.se_play", "volume", 0, 127, -1, message) : std::nullopt;
    if (!effect || !volume) {
        return Fail(thread, message, "invalid_argument");
    }
    lua_createtable(thread, 0, 1);
    if (!Game().PlaySound(*effect, *volume)) {
        return Fail(thread, std::format("game.audio.se_play: {} is no sound here (an empty row of the table, or past the end of this area's, chapter's or voices' own)", *effect),
                    "failed");
    }
    SetNumber(thread, "se", *effect);
    return 1;
}

// Whether text is UTF-8 without control characters (C0, DEL, C1) or braces, which the game's text reads as codes: refused rather
// than shown as something else.
bool PlainText(std::string_view text) {
    for (std::size_t at = 0; at < text.size();) {
        const auto  lead = static_cast<unsigned char>(text[at]);
        std::size_t size = lead < 0x80 ? 1 : (lead & 0xE0) == 0xC0 ? 2
                                         : (lead & 0xF0) == 0xE0   ? 3
                                         : (lead & 0xF8) == 0xF0   ? 4
                                                                   : 0;
        if (size == 0 || at + size > text.size()) {
            return false;
        }
        char32_t code = size == 1 ? lead : lead & (0x7F >> size);
        for (std::size_t more = 1; more < size; more++) {
            const auto next = static_cast<unsigned char>(text[at + more]);
            if ((next & 0xC0) != 0x80) {
                return false;
            }
            code = (code << 6) | (next & 0x3F);
        }
        const char32_t least[] = {0, 0, 0x80, 0x800, 0x10000};
        if (code < least[size] || code > 0x10FFFF || (code >= 0xD800 && code <= 0xDFFF) || code < 0x20 || (code >= 0x7F && code <= 0x9F) ||
            code == '{' || code == '}') {
            return false;
        }
        at += size;
    }
    return true;
}

bool PlainList(lua_State *thread); // below

// How a text's length is counted: bytes, or characters (code points), as the HUD's texts are.
enum class Counted : std::uint8_t {
    Bytes,
    Characters
};

std::size_t TextLength(std::string_view text, Counted how) {
    return how == Counted::Bytes ? text.size()
                                 : static_cast<std::size_t>(std::ranges::count_if(text, [](char c) { return (static_cast<unsigned char>(c) & 0xC0) != 0x80; }));
}

// UTF-8 text cut to at most `most` bytes or characters, at the last whole character within it.
std::string CutText(std::string text, std::size_t most, Counted how) {
    std::size_t kept = 0;
    std::size_t characters = 0;
    for (std::size_t at = 0; at < text.size();) {
        std::size_t next = at + 1;
        while (next < text.size() && (static_cast<unsigned char>(text[next]) & 0xC0) == 0x80) {
            next++;
        }
        if ((how == Counted::Bytes ? next : characters + 1) > most) {
            break;
        }
        kept = next;
        characters++;
        at = next;
    }
    text.resize(kept);
    return text;
}

// A lang key as scripts name one: 1 to 128 of ASCII letters, digits, '.', '_' and '-' (bakery.fresh_bread).
bool LangKey(std::string_view key) {
    return !key.empty() && key.size() <= 128 &&
           std::ranges::all_of(key, [](char c) { return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '.' || c == '_' || c == '-'; });
}

// Text a script shows the player, the value at `at` (docs/SCRIPTING.md, "Text the player reads"): a string as it is, or a table {key, text,
// args} (and the fields in also): the player's language's text for key from the lang files (the packs' and the game's, LocalizeText), else
// text, else the key itself, each %1 to %9 in it replaced by the arg of that place (a string, or a number, a whole one without a point). A
// string, or a table's text, must be plain text (PlainText) from least to most long; a translation, or an arg, that makes it longer is cut at
// the last whole character within most, and a translation that isn't plain text isn't used (text, else the key, is). Nothing for anything else.
std::optional<std::string> ShownText(lua_State *thread, int at, std::size_t least, std::size_t most, Counted how = Counted::Bytes,
                                     std::initializer_list<std::string_view> also = {}) {
    const auto fits = [&](const std::string &text) { return TextLength(text, how) >= least && TextLength(text, how) <= most && PlainText(text); };
    if (lua_type(thread, at) == LUA_TSTRING) {
        std::size_t size = 0;
        const char *bytes = lua_tolstring(thread, at, &size);
        std::string text(bytes, size);
        return fits(text) ? std::optional<std::string>(std::move(text)) : std::nullopt;
    }
    if (!lua_istable(thread, at)) {
        return std::nullopt;
    }
    const int table = lua_absindex(thread, at);
    bool      good = true;
    lua_pushnil(thread);
    while (lua_next(thread, table) != 0) {
        lua_pop(thread, 1);
        const std::string_view name = lua_type(thread, -1) == LUA_TSTRING ? std::string_view(lua_tostring(thread, -1)) : std::string_view();
        if (name != "key" && name != "text" && name != "args" && std::ranges::find(also, name) == also.end()) {
            good = false;
        }
    }
    std::optional<std::string> key;
    std::optional<std::string> fallback;
    lua_getfield(thread, table, "key");
    if (lua_type(thread, -1) == LUA_TSTRING) {
        std::size_t size = 0;
        const char *bytes = lua_tolstring(thread, -1, &size);
        key.emplace(bytes, size);
        good = good && LangKey(*key);
    } else {
        good = good && lua_isnil(thread, -1);
    }
    lua_pop(thread, 1);
    lua_getfield(thread, table, "text");
    if (lua_type(thread, -1) == LUA_TSTRING) {
        std::size_t size = 0;
        const char *bytes = lua_tolstring(thread, -1, &size);
        fallback.emplace(bytes, size);
        good = good && fits(*fallback);
    } else {
        good = good && lua_isnil(thread, -1);
    }
    lua_pop(thread, 1);
    std::vector<std::string> args;
    lua_getfield(thread, table, "args");
    if (lua_istable(thread, -1)) {
        const int count = static_cast<int>(lua_objlen(thread, -1));
        good = good && count <= 9 && PlainList(thread);
        for (int i = 1; i <= count && good; i++) {
            lua_rawgeti(thread, -1, i);
            if (lua_type(thread, -1) == LUA_TSTRING) {
                std::size_t size = 0;
                const char *bytes = lua_tolstring(thread, -1, &size);
                args.emplace_back(bytes, size);
                good = PlainText(args.back()) && size <= 4096; // longer is refused; the text it fills is cut to the field's limit
            } else if (lua_type(thread, -1) == LUA_TNUMBER && std::isfinite(lua_tonumber(thread, -1))) {
                const double number = lua_tonumber(thread, -1);
                args.push_back(number == std::floor(number) && std::abs(number) < 1e15 ? std::format("{}", static_cast<long long>(number)) : std::format("{}", number));
            } else {
                good = false;
            }
            lua_pop(thread, 1);
        }
    } else {
        good = good && lua_isnil(thread, -1);
    }
    lua_pop(thread, 1);
    if (!good || (!key && !fallback)) {
        return std::nullopt;
    }
    std::string text = fallback ? *fallback : *key;
    if (key) {
        std::string translated = localize::LocalizeText(*key, text);
        if (!translated.empty() && PlainText(translated)) {
            text = std::move(translated);
        }
    }
    std::string filled;
    for (std::size_t i = 0; i < text.size(); i++) {
        if (text[i] == '%' && i + 1 < text.size() && text[i + 1] >= '1' && text[i + 1] <= '9' && static_cast<std::size_t>(text[i + 1] - '1') < args.size()) {
            filled += args[static_cast<std::size_t>(text[i + 1] - '1')];
            i++;
        } else {
            filled += text[i];
        }
    }
    filled = CutText(std::move(filled), most, how);
    return TextLength(filled, how) >= least ? std::optional<std::string>(std::move(filled)) : std::nullopt;
}

// A text field of the request (ShownText), or nothing where it's missing or can't be shown.
std::optional<std::string> ShownField(lua_State *thread, const char *field, std::size_t least, std::size_t most, Counted how = Counted::Bytes) {
    if (!lua_istable(thread, 1)) {
        return std::nullopt;
    }
    lua_getfield(thread, 1, field);
    std::optional<std::string> text = ShownText(thread, -1, least, most, how);
    lua_pop(thread, 1);
    return text;
}

int UiNotify(lua_State *thread) {
    std::string                      message;
    const std::optional<std::string> text = ShownField(thread, "message", 1, ui::notices::kMostBytes);
    if (!text) {
        return Fail(thread, std::format("game.ui.notify: message is 1 to {} bytes of text, without control characters or braces (or {{key, text, args}}: docs/SCRIPTING.md, \"Text the player reads\")", ui::notices::kMostBytes),
                    "invalid_argument");
    }
    const std::optional<int> frames = WholeField(thread, "game.ui.notify", "duration_frames", 1, ui::notices::kMostFrames, ui::notices::kDefaultFrames, message);
    if (!frames) {
        return Fail(thread, message, "invalid_argument");
    }
    lua_createtable(thread, 0, 3);
    if (ui::notices::Notices().Push(*text, *frames) == ui::notices::Queue::Queued::Full) {
        return Fail(thread, std::format("game.ui.notify: {} notices are waiting already; try again once one has been shown", ui::notices::kMostHeld), "failed");
    }
    // The time it's shown for: the one showing already keeps its own.
    const auto &held = ui::notices::Notices().Held();
    const auto  notice = std::ranges::find(held, *text, &ui::notices::Notice::text);
    SetBool(thread, "queued", true);
    SetNumber(thread, "duration_frames", notice != held.end() ? notice->frames : std::max(*frames, ui::notices::kLeastShown));
    return 1;
}

// A text of a HUD entry or an input's label, a string or {key, text, args} (ShownText): 1 to most characters (code points), or nothing.
std::optional<std::string> HudText(lua_State *thread, const char *field, std::size_t most) {
    return ShownField(thread, field, 1, most, Counted::Characters);
}

// One of a pack's own names: a local one (1 to 32 of a-z, 0-9 and _) or one qualified with the pack's ID; the qualified name, pack:name, or
// empty for anything else (another pack's name among them).
std::string OwnName(std::string_view given, std::string_view pack) {
    std::string_view local = given;
    if (const std::size_t colon = given.find(':'); colon != std::string_view::npos) {
        if (given.substr(0, colon) != pack) {
            return {};
        }
        local = given.substr(colon + 1);
    }
    const auto plain = [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_'; };
    if (pack.empty() || local.empty() || local.size() > ui::script_hud::kMostName || !std::ranges::all_of(local, plain)) {
        return {};
    }
    return std::format("{}:{}", pack, local);
}

// A HUD entry's id as its pack's qualified name, or empty (said in message).
std::string HudId(lua_State *thread, const char *call, std::string &message) {
    const std::optional<std::string> id = StringField(thread, "id");
    std::string                      name = id ? OwnName(*id, CallingPack(thread)) : std::string();
    if (name.empty()) {
        message = std::format("{}: id is one of this pack's names: 1 to {} of a-z, 0-9 and _, or {}:<name>", call, ui::script_hud::kMostName,
                              CallingPack(thread));
    }
    return name;
}

// Where an entry shows: "town", "dungeon" or "both", the default; nothing (said in message) for anything else.
std::optional<ui::script_hud::Where> HudWhere(lua_State *thread, const char *call, std::string &message) {
    if (!HasField(thread, "where")) {
        return ui::script_hud::Where::Both;
    }
    const std::optional<std::string> where = StringField(thread, "where");
    if (where == "town") {
        return ui::script_hud::Where::Town;
    }
    if (where == "dungeon") {
        return ui::script_hud::Where::Dungeon;
    }
    if (where == "both") {
        return ui::script_hud::Where::Both;
    }
    message = std::format("{}: where is \"town\", \"dungeon\" or \"both\"", call);
    return std::nullopt;
}

// A finite number field of the request, or nothing.
std::optional<double> FiniteField(lua_State *thread, const char *field) {
    std::optional<double> value;
    if (lua_istable(thread, 1)) {
        lua_getfield(thread, 1, field);
        if (lua_type(thread, -1) == LUA_TNUMBER && std::isfinite(lua_tonumber(thread, -1))) {
            value = lua_tonumber(thread, -1);
        }
        lua_pop(thread, 1);
    }
    return value;
}

// A bar's colour, {r, g, b}, three whole numbers from 0 to 255; nothing (said in message) for anything else.
std::optional<ui::script_hud::Rgb> HudColor(lua_State *thread, const char *call, std::string &message) {
    std::optional<ui::script_hud::Rgb> color;
    lua_getfield(thread, 1, "color");
    if (lua_istable(thread, -1) && lua_objlen(thread, -1) == 3) {
        std::array<std::uint8_t, 3> parts{};
        bool                        good = true;
        for (int i = 0; i < 3; i++) {
            lua_rawgeti(thread, -1, i + 1);
            const double part = lua_type(thread, -1) == LUA_TNUMBER ? lua_tonumber(thread, -1) : -1.0;
            lua_pop(thread, 1);
            good = good && part >= 0.0 && part <= 255.0 && part == std::floor(part);
            parts[static_cast<std::size_t>(i)] = good ? static_cast<std::uint8_t>(part) : 0;
        }
        if (good) {
            color = ui::script_hud::Rgb{parts[0], parts[1], parts[2]};
        }
    }
    lua_pop(thread, 1);
    if (!color) {
        message = std::format("{}: color is {{r, g, b}}, three whole numbers from 0 to 255", call);
    }
    return color;
}

int RenderBarRegister(lua_State *thread) {
    constexpr const char *kCall = "game.render.bar_register";
    std::string           message;
    const std::string     id = HudId(thread, kCall, message);
    if (id.empty()) {
        return Fail(thread, message, "invalid_argument");
    }
    ui::script_hud::Bar              bar;
    const std::optional<std::string> label = HudText(thread, "label", ui::script_hud::kMostLabel);
    if (!label) {
        return Fail(thread, std::format("{}: label is 1 to {} characters of text, without control characters or braces (or {{key, text, args}}: docs/SCRIPTING.md, \"Text the player reads\")", kCall, ui::script_hud::kMostLabel),
                    "invalid_argument");
    }
    bar.label = *label;
    const std::optional<double> max = FiniteField(thread, "max");
    if (!max || *max <= 0.0) {
        return Fail(thread, std::format("{}: max is a number above 0", kCall), "invalid_argument");
    }
    const std::optional<double> current = FiniteField(thread, "current");
    if (!current || *current < 0.0 || *current > *max) {
        return Fail(thread, std::format("{}: current is a number from 0 to max", kCall), "invalid_argument");
    }
    bar.max = *max;
    bar.current = *current;
    if (HasField(thread, "boss")) {
        const std::optional<bool> boss = BoolField(thread, kCall, "boss", message);
        if (!boss) {
            return Fail(thread, message, "invalid_argument");
        }
        bar.boss = *boss;
    }
    if (HasField(thread, "color")) {
        bar.color = HudColor(thread, kCall, message);
        if (!bar.color) {
            return Fail(thread, message, "invalid_argument");
        }
    }
    const std::optional<ui::script_hud::Where> where = HudWhere(thread, kCall, message);
    if (!where) {
        return Fail(thread, message, "invalid_argument");
    }
    bar.where = *where;
    const int percent = ui::script_hud::Percent(bar);
    lua_createtable(thread, 0, 6);
    switch (ui::script_hud::SetBar(id, std::move(bar))) {
        case ui::script_hud::Placed::Full:
            return Fail(thread, std::format("{}: {} bars and lines are on the HUD already, every pack's together; remove one first", kCall, ui::script_hud::kMostEntries),
                        "failed");
        case ui::script_hud::Placed::OtherKind:
            return Fail(thread, std::format("{}: {} is a line's id (render.layer_register); a bar takes another", kCall, id), "invalid_argument");
        case ui::script_hud::Placed::BossShown:
            return Fail(thread, std::format("{}: {} is the boss bar; one shows at a time", kCall, ui::script_hud::BossBar()), "failed");
        case ui::script_hud::Placed::Added:
        case ui::script_hud::Placed::Updated:
            break;
    }
    SetString(thread, "id", id);
    SetString(thread, "label", *label);
    SetNumber(thread, "current", *current);
    SetNumber(thread, "max", *max);
    SetNumber(thread, "percent", percent);
    SetString(thread, "status", "registered");
    return 1;
}

int RenderBarRemove(lua_State *thread) {
    constexpr const char *kCall = "game.render.bar_remove";
    std::string           message;
    const std::string     id = HudId(thread, kCall, message);
    if (id.empty()) {
        return Fail(thread, message, "invalid_argument");
    }
    if (!ui::script_hud::RemoveBar(id)) {
        return Fail(thread, std::format("{}: this pack has no bar called {}", kCall, id), "invalid_argument");
    }
    lua_createtable(thread, 0, 2);
    SetString(thread, "id", id);
    SetBool(thread, "removed", true);
    return 1;
}

int RenderLayerRegister(lua_State *thread) {
    constexpr const char *kCall = "game.render.layer_register";
    std::string           message;
    const std::string     id = HudId(thread, kCall, message);
    if (id.empty()) {
        return Fail(thread, message, "invalid_argument");
    }
    const std::optional<std::string> text = HudText(thread, "text", ui::script_hud::kMostText);
    if (!text) {
        return Fail(thread, std::format("{}: text is 1 to {} characters of text, without control characters or braces (or {{key, text, args}}: docs/SCRIPTING.md, \"Text the player reads\")", kCall, ui::script_hud::kMostText),
                    "invalid_argument");
    }
    const std::optional<ui::script_hud::Where> where = HudWhere(thread, kCall, message);
    if (!where) {
        return Fail(thread, message, "invalid_argument");
    }
    lua_createtable(thread, 0, 3);
    switch (ui::script_hud::SetLine(id, {.text = *text, .where = *where})) {
        case ui::script_hud::Placed::Full:
            return Fail(thread, std::format("{}: {} bars and lines are on the HUD already, every pack's together; remove one first", kCall, ui::script_hud::kMostEntries),
                        "failed");
        case ui::script_hud::Placed::OtherKind:
            return Fail(thread, std::format("{}: {} is a bar's id (render.bar_register); a line takes another", kCall, id), "invalid_argument");
        case ui::script_hud::Placed::BossShown:
        case ui::script_hud::Placed::Added:
        case ui::script_hud::Placed::Updated:
            break;
    }
    SetString(thread, "id", id);
    SetString(thread, "text", *text);
    SetString(thread, "status", "registered");
    return 1;
}

int RenderLayerRemove(lua_State *thread) {
    constexpr const char *kCall = "game.render.layer_remove";
    std::string           message;
    const std::string     id = HudId(thread, kCall, message);
    if (id.empty()) {
        return Fail(thread, message, "invalid_argument");
    }
    if (!ui::script_hud::RemoveLine(id)) {
        return Fail(thread, std::format("{}: this pack has no line called {}", kCall, id), "invalid_argument");
    }
    lua_createtable(thread, 0, 2);
    SetString(thread, "id", id);
    SetBool(thread, "removed", true);
    return 1;
}

int UiHudSet(lua_State *thread) {
    constexpr const char                                      *kCall = "game.ui.hud_set";
    const std::string_view                                     pack = CallingPack(thread);
    const std::string                                          wrong = std::format("{}: values is a table of 1 to {} of this pack's names (1 to {} of a-z, 0-9 and _), each a finite number, "
                                                                                   "true or false, or 1 to {} characters of text without control characters or braces (or {{key, text, args}}: docs/SCRIPTING.md, \"Text the player reads\")",
                                                                                   kCall, ui::script_hud::kMostValues, ui::script_hud::kMostName, ui::script_hud::kMostValueText);
    std::vector<std::pair<std::string, ui::script_hud::Value>> given;
    lua_getfield(thread, 1, "values");
    bool good = lua_istable(thread, -1);
    if (good) {
        lua_pushnil(thread);
        while (lua_next(thread, -2) != 0) {
            std::string name;
            if (lua_type(thread, -2) == LUA_TSTRING) {
                std::size_t size = 0;
                const char *key = lua_tolstring(thread, -2, &size);
                name = OwnName(std::string_view(key, size), pack);
            }
            std::optional<ui::script_hud::Value> value;
            if (lua_type(thread, -1) == LUA_TNUMBER && std::isfinite(lua_tonumber(thread, -1))) {
                value = lua_tonumber(thread, -1);
            } else if (lua_isboolean(thread, -1)) {
                value = lua_toboolean(thread, -1) != 0;
            } else if (lua_type(thread, -1) == LUA_TSTRING || lua_istable(thread, -1)) {
                if (std::optional<std::string> text = ShownText(thread, -1, 1, ui::script_hud::kMostValueText, Counted::Characters)) {
                    value = std::move(*text);
                }
            }
            lua_pop(thread, 1);
            // A name given twice (rats and <pack>:rats) is refused rather than one of them kept by the table's order.
            const bool twice = std::ranges::find(given, name, &std::pair<std::string, ui::script_hud::Value>::first) != given.end();
            if (name.empty() || !value || twice || given.size() >= ui::script_hud::kMostValues) {
                good = false;
                lua_pop(thread, 1);
                break;
            }
            given.emplace_back(std::move(name), std::move(*value));
        }
    }
    lua_pop(thread, 1);
    if (!good || given.empty()) {
        return Fail(thread, wrong, "invalid_argument");
    }
    // All of them or none: a pack holds at most kMostValues.
    std::size_t added = 0;
    for (const auto &[name, value] : given) {
        added += ui::script_hud::FindValue(name) == nullptr ? 1 : 0;
    }
    if (ui::script_hud::ValueCount(pack) + added > ui::script_hud::kMostValues) {
        return Fail(thread, std::format("{}: a pack holds {} values at most; this would make {}", kCall, ui::script_hud::kMostValues, ui::script_hud::ValueCount(pack) + added),
                    "failed");
    }
    for (auto &[name, value] : given) {
        ui::script_hud::SetValue(pack, name, std::move(value));
    }
    lua_createtable(thread, 0, 1);
    SetNumber(thread, "set", static_cast<double>(given.size()));
    return 1;
}

// An input action's or context's local name (1 to 64 of letters, digits, _, . and -, as Jeffie's API has them) or one qualified with the
// pack's ID: the qualified name, or empty for anything else (another pack's among them).
std::string InputName(std::string_view given, std::string_view pack) {
    std::string_view local = given;
    if (const std::size_t colon = given.find(':'); colon != std::string_view::npos) {
        if (given.substr(0, colon) != pack) {
            return {};
        }
        local = given.substr(colon + 1);
    }
    const auto plain = [](char c) { return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '_' || c == '.' || c == '-'; };
    if (pack.empty() || local.empty() || local.size() > input::pack_actions::kMostLocalId || !std::ranges::all_of(local, plain)) {
        return {};
    }
    return std::format("{}:{}", pack, local);
}

// A request's named field as one of this pack's input names, or empty (said in message).
std::string InputNameField(lua_State *thread, const char *call, const char *field, std::string &message) {
    const std::optional<std::string> given = StringField(thread, field);
    std::string                      name = given ? InputName(*given, CallingPack(thread)) : std::string();
    if (name.empty()) {
        message = std::format("{}: {} is one of this pack's names: 1 to 64 of letters, digits, _, . and -, or {}:<name>", call, field, CallingPack(thread));
    }
    return name;
}

// The pack's action a request's id names, or none (said in message).
const input::pack_actions::Action *OwnAction(lua_State *thread, const char *call, std::string &message) {
    const std::string id = InputNameField(thread, call, "id", message);
    if (id.empty()) {
        return nullptr;
    }
    const input::pack_actions::Action *action = input::pack_actions::Find(id);
    if (action == nullptr) {
        message = std::format("{}: this pack has no action called {} (input.bind)", call, id);
    }
    return action;
}

void PushNames(lua_State *thread, const std::vector<input::pack_actions::Source> &sources) {
    lua_createtable(thread, static_cast<int>(sources.size()), 0);
    for (std::size_t i = 0; i < sources.size(); i++) {
        lua_pushstring(thread, input::pack_actions::NameOf(sources[i]).c_str());
        lua_rawseti(thread, -2, static_cast<int>(i) + 1);
    }
}

int InputBind(lua_State *thread) {
    constexpr const char  *kCall = "game.input.bind";
    const std::string_view pack = CallingPack(thread);
    std::string            message;
    const std::string      id = InputNameField(thread, kCall, "id", message);
    if (id.empty()) {
        return Fail(thread, message, "invalid_argument");
    }
    std::string context(input::pack_actions::kDefaultContext);
    if (HasField(thread, "context")) {
        const std::optional<std::string> given = StringField(thread, "context");
        if (given != input::pack_actions::kDefaultContext) {
            context = InputNameField(thread, kCall, "context", message);
            if (context.empty()) {
                return Fail(thread, message + ", or \"default\"", "invalid_argument");
            }
        }
    }
    std::string label;
    if (HasField(thread, "label")) {
        const std::optional<std::string> given = HudText(thread, "label", input::pack_actions::kMostLabel);
        if (!given) {
            return Fail(thread,
                        std::format("{}: label is 1 to {} characters of text, without control characters or braces (or {{key, text, args}}: docs/SCRIPTING.md, \"Text the player reads\")", kCall, input::pack_actions::kMostLabel),
                        "invalid_argument");
        }
        label = *given;
    }
    // Its keys: 1 to 8 names, each read as a source and checked against the game's own bindings as they are now.
    const std::string                        wrong = std::format("{}: keys is a list of 1 to {} keys (SDL's names, as F or Left Shift), mouse buttons "
                                                                 "(Mouse1 to Mouse5) or gamepad buttons (Gamepad:a, Gamepad:lefttrigger...); not Escape",
                                                                 kCall, input::pack_actions::kMostKeys);
    std::vector<input::pack_actions::Source> sources;
    std::string                              bad;
    lua_getfield(thread, 1, "keys");
    const bool list = lua_istable(thread, -1);
    const int  count = list ? static_cast<int>(lua_objlen(thread, -1)) : 0;
    // A list too long is refused before any of it is read.
    const int read = count <= static_cast<int>(input::pack_actions::kMostKeys) ? count : 0;
    for (int i = 1; i <= read && bad.empty(); i++) {
        lua_rawgeti(thread, -1, i);
        if (lua_type(thread, -1) != LUA_TSTRING) {
            bad = "a key that isn't a name";
        } else {
            std::size_t      size = 0;
            const char      *text = lua_tolstring(thread, -1, &size);
            std::string_view name(text, size);
            if (const std::optional<input::pack_actions::Source> source = input::pack_actions::Parse(name); source && size <= 64) {
                if (std::ranges::find(sources, *source) == sources.end()) {
                    sources.push_back(*source);
                }
            } else {
                bad = std::format("{} names no key, mouse button or gamepad button", name);
            }
        }
        lua_pop(thread, 1);
    }
    lua_pop(thread, 1);
    if (!list || count < 1 || count > static_cast<int>(input::pack_actions::kMostKeys) || !bad.empty()) {
        return Fail(thread, bad.empty() ? wrong : std::format("{}: {}", wrong, bad), "invalid_argument");
    }
    for (const input::pack_actions::Source &source : sources) {
        if (const std::string game = input::pack_actions::GameActionOn(source); !game.empty()) {
            // Where the player sets it: the Bindings page, or config.json's keys that give the cursor back.
            const std::string_view set = game == "mouse_release" ? "config.json, input.mouse_release" : "Options, Bindings";
            return Fail(thread,
                        std::format("{}: {} is the game's {} now ({}); a pack's key can't be one the game uses, though the player may "
                                    "choose it on the Mods page",
                                    kCall, input::pack_actions::NameOf(source), game, set),
                        "failed");
        }
    }
    // Without a label, its name, as long as the Mods page's row takes.
    if (label.empty()) {
        label = id.substr(pack.size() + 1, input::pack_actions::kMostLabel);
    }
    if (input::pack_actions::Bind(id, std::string(pack), std::move(label), context, std::move(sources)) == input::pack_actions::Bound::TooMany) {
        return Fail(thread, std::format("{}: a pack has {} actions at most; unbind one first", kCall, input::pack_actions::kMostActions), "failed");
    }
    const input::pack_actions::Action *action = input::pack_actions::Find(id);
    lua_createtable(thread, 0, 4);
    SetString(thread, "id", id);
    PushNames(thread, action->sources);
    lua_setfield(thread, -2, "keys");
    SetString(thread, "context", context);
    SetBool(thread, "player_chosen", action->player);
    return 1;
}

int InputUnbind(lua_State *thread) {
    std::string                        message;
    const input::pack_actions::Action *action = OwnAction(thread, "game.input.unbind", message);
    if (action == nullptr) {
        return Fail(thread, message, "invalid_argument");
    }
    const std::string id = action->id;
    input::pack_actions::Unbind(id);
    lua_createtable(thread, 0, 2);
    SetString(thread, "id", id);
    SetBool(thread, "removed", true);
    return 1;
}

int InputState(lua_State *thread) {
    std::string                        message;
    const input::pack_actions::Action *action = OwnAction(thread, "game.input.state", message);
    if (action == nullptr) {
        return Fail(thread, message, "invalid_argument");
    }
    lua_createtable(thread, 0, 4);
    SetString(thread, "id", action->id);
    SetString(thread, "context", action->context);
    SetBool(thread, "active", input::pack_actions::Active(action->context));
    SetBool(thread, "down", action->held && input::pack_actions::Active(action->context));
    return 1;
}

int InputConsume(lua_State *thread) {
    std::string                        message;
    const input::pack_actions::Action *action = OwnAction(thread, "game.input.consume", message);
    if (action == nullptr) {
        return Fail(thread, message, "invalid_argument");
    }
    const std::string id = action->id;
    const std::string context = action->context;
    const bool        pressed = input::pack_actions::Consume(id);
    lua_createtable(thread, 0, 4);
    SetString(thread, "id", id);
    SetString(thread, "context", context);
    SetBool(thread, "active", input::pack_actions::Active(context));
    SetBool(thread, "pressed", pressed);
    return 1;
}

int InputAxis(lua_State *thread) {
    constexpr const char                     *kCall = "game.input.axis";
    constexpr std::array<std::string_view, 6> kAxes = {"left_x", "left_y", "right_x", "right_y", "left_trigger", "right_trigger"};
    const std::optional<std::string>          axis = StringField(thread, "axis");
    const auto                                found = axis ? std::ranges::find(kAxes, *axis) : kAxes.end();
    if (found == kAxes.end()) {
        return Fail(thread, std::format("{}: axis is left_x, left_y, right_x, right_y, left_trigger or right_trigger", kCall), "invalid_argument");
    }
    std::string              message;
    const std::optional<int> pad = WholeField(thread, kCall, "pad", 0, 1, 0, message);
    if (!pad) {
        return Fail(thread, message, "invalid_argument");
    }
    const InputPadState &state = InputGetPad(*pad);
    // A stick as the game reads it, -1 to 1 from its byte about the centre; a trigger as the game sees it, the L2 or R2 button: 0 or 1.
    const auto stick = [](std::uint8_t byte) {
        const double off = static_cast<double>(byte) - kInputAxisCentre;
        return std::clamp(off / (off < 0.0 ? kInputAxisCentre : 255.0 - kInputAxisCentre), -1.0, 1.0);
    };
    double value = 0.0;
    switch (found - kAxes.begin()) {
        case 0:
            value = stick(state.left_x);
            break;
        case 1:
            value = stick(state.left_y);
            break;
        case 2:
            value = stick(state.right_x);
            break;
        case 3:
            value = stick(state.right_y);
            break;
        case 4:
            value = (state.buttons & game::PAD_L2) != 0 ? 1.0 : 0.0;
            break;
        default:
            value = (state.buttons & game::PAD_R2) != 0 ? 1.0 : 0.0;
            break;
    }
    lua_createtable(thread, 0, 4);
    SetString(thread, "axis", *axis);
    SetNumber(thread, "pad", *pad);
    SetBool(thread, "connected", state.connected);
    SetNumber(thread, "value", value);
    return 1;
}

int InputContextPush(lua_State *thread) {
    constexpr const char *kCall = "game.input.context_push";
    std::string           message;
    if (StringField(thread, "id") == input::pack_actions::kDefaultContext) {
        return Fail(thread, std::format("{}: \"default\" is no pack's to push", kCall), "invalid_argument");
    }
    const std::string id = InputNameField(thread, kCall, "id", message);
    if (id.empty()) {
        return Fail(thread, message, "invalid_argument");
    }
    std::string token;
    switch (input::pack_actions::Push(id, std::string(CallingPack(thread)), token)) {
        case input::pack_actions::Pushed::Full:
            return Fail(thread, std::format("{}: {} contexts are on the stack already, every pack's together", kCall, input::pack_actions::kMostContexts), "failed");
        case input::pack_actions::Pushed::PackFull:
            return Fail(thread, std::format("{}: a pack has {} contexts on the stack at most", kCall, input::pack_actions::kMostPackContexts), "failed");
        case input::pack_actions::Pushed::Pushed:
            break;
    }
    lua_createtable(thread, 0, 4);
    SetString(thread, "id", id);
    SetString(thread, "token", token);
    SetString(thread, "active", input::pack_actions::ActiveContext());
    SetNumber(thread, "depth", static_cast<double>(input::pack_actions::Stack().size()));
    return 1;
}

int InputContextPop(lua_State *thread) {
    const std::optional<std::string> token = StringField(thread, "token");
    const std::string                id = token && !token->empty() && token->size() <= 128 ? input::pack_actions::Pop(*token, CallingPack(thread)) : std::string();
    if (id.empty()) {
        return Fail(thread, "game.input.context_pop: token is one this pack's context_push gave, still on the stack", "invalid_argument");
    }
    lua_createtable(thread, 0, 3);
    SetString(thread, "id", id);
    SetString(thread, "active", input::pack_actions::ActiveContext());
    SetNumber(thread, "depth", static_cast<double>(input::pack_actions::Stack().size()));
    return 1;
}

int InputContextGet(lua_State *thread) {
    const auto &stack = input::pack_actions::Stack();
    lua_createtable(thread, 0, 3);
    SetString(thread, "active", input::pack_actions::ActiveContext());
    SetNumber(thread, "depth", static_cast<double>(stack.size()));
    lua_createtable(thread, static_cast<int>(stack.size()), 0);
    for (std::size_t i = 0; i < stack.size(); i++) {
        lua_createtable(thread, 0, 3);
        SetString(thread, "id", stack[i].id);
        SetString(thread, "token", stack[i].token);
        SetString(thread, "owner", stack[i].owner);
        lua_rawseti(thread, -2, static_cast<int>(i) + 1);
    }
    lua_setfield(thread, -2, "stack");
    return 1;
}

// A text field the player reads of the table on the stack's top (ShownText); absent where least is 0.
bool ChoiceShown(lua_State *thread, const char *field, std::size_t least, std::size_t most, std::string &out) {
    lua_getfield(thread, -1, field);
    bool good = lua_isnil(thread, -1) && least == 0;
    if (!lua_isnil(thread, -1)) {
        std::optional<std::string> text = ShownText(thread, -1, least, most);
        good = text.has_value();
        out = text.value_or(std::string());
    }
    lua_pop(thread, 1);
    return good;
}

// A string field of the table on the stack's top: its bytes where it's a string of plain text (PlainText) and 1 (0 where it may be empty)
// to most bytes; nothing where it's absent and may be; refused (false) otherwise.
bool ChoiceText(lua_State *thread, const char *field, std::size_t least, std::size_t most, std::string &out) {
    lua_getfield(thread, -1, field);
    bool good = false;
    if (lua_isnil(thread, -1)) {
        good = least == 0;
    } else if (lua_type(thread, -1) == LUA_TSTRING) {
        std::size_t size = 0;
        const char *text = lua_tolstring(thread, -1, &size);
        out.assign(text, size);
        good = size >= least && size <= most && PlainText(out);
    }
    lua_pop(thread, 1);
    return good;
}

// The fields a table on the stack's top has that aren't among known, as for a request's own fields.
bool OnlyFields(lua_State *thread, std::initializer_list<std::string_view> known) {
    bool good = true;
    lua_pushnil(thread);
    while (lua_next(thread, -2) != 0) {
        lua_pop(thread, 1);
        if (lua_type(thread, -1) != LUA_TSTRING || std::ranges::find(known, std::string_view(lua_tostring(thread, -1))) == known.end()) {
            good = false;
        }
    }
    return good;
}

// Whether the table on the stack's top is a plain list: only the keys 1 to its length, as lua_objlen reads it.
bool PlainList(lua_State *thread) {
    const auto length = static_cast<int>(lua_objlen(thread, -1));
    int        keys = 0;
    lua_pushnil(thread);
    while (lua_next(thread, -2) != 0) {
        lua_pop(thread, 1);
        keys++;
    }
    return keys == length;
}

// An option of a question, the table on the stack's top: {title, subtitle, lines}, each line a string or {text, tone}.
std::optional<dialog::script_choice::Option> ChoiceOption(lua_State *thread) {
    namespace choice = dialog::script_choice;
    if (!lua_istable(thread, -1) || !OnlyFields(thread, {"title", "subtitle", "lines"})) {
        return std::nullopt;
    }
    choice::Option option;
    if (!ChoiceShown(thread, "title", 1, choice::kMostOptionTitle, option.title) || !ChoiceShown(thread, "subtitle", 0, choice::kMostOptionSubtitle, option.subtitle)) {
        return std::nullopt;
    }
    lua_getfield(thread, -1, "lines");
    bool good = lua_isnil(thread, -1);
    if (lua_istable(thread, -1)) {
        const int count = static_cast<int>(lua_objlen(thread, -1));
        good = count <= static_cast<int>(choice::kMostLines) && PlainList(thread);
        for (int i = 1; i <= count && good; i++) {
            lua_rawgeti(thread, -1, i);
            choice::Line line;
            if (lua_type(thread, -1) == LUA_TSTRING) {
                const std::optional<std::string> text = ShownText(thread, -1, 0, choice::kMostLine);
                line.text = text.value_or(std::string());
                good = text.has_value();
            } else if (const std::optional<std::string> text = lua_istable(thread, -1) ? ShownText(thread, -1, 0, choice::kMostLine, Counted::Bytes, {"tone"})
                                                                                      : std::nullopt) {
                line.text = *text;
                std::string tone;
                if (ChoiceText(thread, "tone", 0, 8, tone)) {
                    constexpr std::array<std::pair<std::string_view, choice::Tone>, 5> kTones = {
                        {
                         {"", choice::Tone::Plain},
                         {"good", choice::Tone::Good},
                         {"bad", choice::Tone::Bad},
                         {"dim", choice::Tone::Dim},
                         {"gold", choice::Tone::Gold},
                         }
                    };
                    const auto found = std::ranges::find(kTones, tone, &std::pair<std::string_view, choice::Tone>::first);
                    good = found != kTones.end();
                    line.tone = good ? found->second : choice::Tone::Plain;
                } else {
                    good = false;
                }
            } else {
                good = false;
            }
            lua_pop(thread, 1);
            option.lines.push_back(std::move(line));
        }
    }
    lua_pop(thread, 1);
    if (!good) {
        return std::nullopt;
    }
    return option;
}

int UiChoiceOpen(lua_State *thread) {
    namespace choice = dialog::script_choice;
    constexpr const char *kCall = "game.ui.choice_open";
    std::string           message;
    choice::Request       request;
    request.pack = std::string(CallingPack(thread));
    lua_pushvalue(thread, 1);
    const bool texts = ChoiceText(thread, "id", 1, choice::kMostId, request.id) && ChoiceShown(thread, "title", 1, choice::kMostTitle, request.title) &&
                       ChoiceShown(thread, "subtitle", 0, choice::kMostSubtitle, request.subtitle);
    lua_pop(thread, 1);
    if (!texts) {
        return Fail(thread,
                    std::format("{}: id is 1 to {} bytes and title 1 to {}, subtitle up to {}, of text without control characters or braces (or {{key, text, args}}: docs/SCRIPTING.md, \"Text the player reads\")", kCall,
                                choice::kMostId, choice::kMostTitle, choice::kMostSubtitle),
                    "invalid_argument");
    }
    for (const char *flag : {"cancel", "town"}) {
        if (HasField(thread, flag)) {
            const std::optional<bool> on = BoolField(thread, kCall, flag, message);
            if (!on) {
                return Fail(thread, message, "invalid_argument");
            }
            if (std::string_view(flag) == "cancel") {
                request.cancel = *on;
            }
        }
    }
    lua_getfield(thread, 1, "options");
    const int count = lua_istable(thread, -1) ? static_cast<int>(lua_objlen(thread, -1)) : 0;
    bool      good = count >= 1 && count <= static_cast<int>(choice::kMostOptions) && PlainList(thread);
    for (int i = 1; i <= count && good; i++) {
        lua_rawgeti(thread, -1, i);
        std::optional<choice::Option> option = ChoiceOption(thread);
        lua_pop(thread, 1);
        good = option.has_value();
        if (option) {
            request.options.push_back(std::move(*option));
        }
    }
    lua_pop(thread, 1);
    if (!good) {
        return Fail(thread,
                    std::format("{}: options is a list of 1 to {} options, each {{title, subtitle, lines}}: title 1 to {} bytes, subtitle up to {}, "
                                "up to {} lines, each up to {} bytes or {{text, tone}} with tone good, bad, dim or gold; text without control "
                                "characters or braces",
                                kCall, choice::kMostOptions, choice::kMostOptionTitle, choice::kMostOptionSubtitle, choice::kMostLines, choice::kMostLine),
                    "invalid_argument");
    }
    const std::optional<int> cursor = WholeField(thread, kCall, "cursor", 1, count, 1, message);
    if (!cursor) {
        return Fail(thread, message, "invalid_argument");
    }
    request.cursor = *cursor - 1;
    // The window has ten rows (ClsMes's): the title and subtitle as wrapped there (a villager's conversation's width), then the options.
    std::string prompt = request.title;
    if (!request.subtitle.empty()) {
        prompt += "\n" + request.subtitle;
    }
    // Only where the game's font measures already (not as the game starts, before it's loaded): the question checks again as it opens.
    // A font not yet loaded measures nothing as too wide (the framework's float max), not as 0.
    const float       letter = dialog::MeasureMarkupLineWidth("M");
    const bool        measured = letter > 0.0f && letter < std::numeric_limits<float>::max();
    const std::size_t rows = measured ? dialog::BuildWrappedSlice(prompt, 380.0f).wrapped_markup_lines.size() + request.options.size() : 0;
    if (rows > 10) {
        return Fail(thread, std::format("{}: its title, subtitle and options take {} rows of the window's 10", kCall, rows), "invalid_argument");
    }
    const std::string id = request.id;
    if (!choice::Open(std::move(request))) {
        return Fail(thread, std::format("{}: a question is waiting or open already; one at a time", kCall), "failed");
    }
    lua_createtable(thread, 0, 1);
    SetString(thread, "id", id);
    return 1;
}

int UiChoiceClose(lua_State *thread) {
    dialog::script_choice::Close(CallingPack(thread));
    lua_createtable(thread, 0, 1);
    SetBool(thread, "closed", true);
    return 1;
}

int UiBossCard(lua_State *thread) {
    constexpr const char *kCall = "game.ui.boss_card";
    // A line of the card: plain text of at most most bytes; empty or absent where it may be.
    const auto line = [thread](const char *field, std::size_t most, bool needed) -> std::optional<std::string> {
        if (!needed && !HasField(thread, field)) {
            return std::string();
        }
        return ShownField(thread, field, needed ? 1 : 0, most);
    };
    const std::optional<std::string> name = line("name", ui::boss_caption::kMostName, true);
    const std::optional<std::string> kicker = line("kicker", ui::boss_caption::kMostKicker, false);
    const std::optional<std::string> epithet = line("epithet", ui::boss_caption::kMostEpithet, false);
    if (!name || !kicker || !epithet) {
        return Fail(thread,
                    std::format("{}: name is 1 to {} bytes of text, kicker up to {} and epithet up to {}, without control characters or braces (or {{key, text, args}}: docs/SCRIPTING.md, \"Text the player reads\")", kCall,
                                ui::boss_caption::kMostName, ui::boss_caption::kMostKicker, ui::boss_caption::kMostEpithet),
                    "invalid_argument");
    }
    std::string              message;
    const std::optional<int> frames = WholeField(thread, kCall, "frames", ui::boss_caption::kLeastFrames, ui::boss_caption::kMostFrames,
                                                 ui::boss_caption::kDefaultFrames, message);
    if (!frames) {
        return Fail(thread, message, "invalid_argument");
    }
    if (Game().Dungeon() < 0) {
        return Fail(thread, std::format("{}: a boss's card shows in a dungeon only", kCall), "failed");
    }
    if (!text::caption::BossReady()) {
        return Fail(thread, std::format("{}: the bosses' name font isn't there to letter it", kCall), "failed");
    }
    lua_createtable(thread, 0, 1); // before the card is queued: a script out of memory fails here, with nothing queued
    if (!ui::boss_caption::Ask({.pack = std::string(CallingPack(thread)), .kicker = *kicker, .name = *name, .epithet = *epithet, .frames = *frames})) {
        return Fail(thread, std::format("{}: a card is waiting or showing already; try again once it has gone", kCall), "failed");
    }
    SetNumber(thread, "frames", *frames);
    return 1;
}

constexpr std::string_view kLife =
    "{character: string, character_id: number, hp: number, max_hp: number, water: number, max_water: number, ailments: {" DC_AILMENT "}}";
constexpr std::string_view kStatusRemove = "{status: " DC_AILMENT ", character: string, character_id: number, removed: boolean, active: false, ailments: {" DC_AILMENT "}}";
constexpr std::string_view kStatusRemoveTakes = "(request: {status: " DC_AILMENT ", character: string?})";
constexpr std::string_view kThirst = "{character: string, character_id: number, previous_water: number, water: number, max_water: number, "
                                     "drained_out: boolean, dried_out: boolean, changed: boolean}";
constexpr std::string_view kCharacter = "{id: string, kind: \"playable\", character_id: number, in_party: boolean?, active: boolean?, hp: number?, "
                                        "max_hp: number?, water: number?, max_water: number?, ailments: {" DC_AILMENT "}?}";
#undef DC_AILMENT
constexpr std::string_view kShop = "{id: string, shop_no: number, keeper: string, currency: \"gilda\", item_count: number, items: {{slot: number, id: string, "
                                   "buy_price: number, sell_price: number}}}";
#define DC_QUEST "{id: string, stage: string, status: \"registered\" | \"active\" | \"completed\", stages: {string}, vars: {[string]: number}}"
// One quest's record with an id given; without one, this pack's quests.
constexpr std::string_view kQuestsGet = DC_QUEST " | {quests: {" DC_QUEST "}}";
#undef DC_QUEST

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
    "magic_max: number, sockets: number, poise_scale: number, stamina_scale: number, guard_cost_scale: number, broken: boolean, elements: " DC_WEAPON_ELEMENTS ", families: " DC_WEAPON_FAMILIES
    ", owned_count: number, instances: {" DC_WEAPON_COPY "}}";
constexpr std::string_view kWeaponStats = "(request: {id: string, character: string?, slot: number?, attack: number?, endurance: number?, "
                                          "speed: number?, magic: number?, durability: number?, elements: {[string]: number}?, families: {[string]: number}?})";
constexpr std::string_view kWeaponStatsResult = "{id: string, previous: " DC_WEAPON_COPY ", weapon: " DC_WEAPON_COPY "}";
#undef DC_WEAPON_COPY
#undef DC_WEAPON_FAMILIES
#undef DC_WEAPON_ELEMENTS

// ---- enemies (combat/control.hpp, docs/COMBAT_FRAMEWORK.md "Enemy control") ----

// The most steps a script's reaction may have, and the most ticks a step may loop.
constexpr int kMostReactionSteps = 16;
constexpr int kMostLoopTicks = 3600;

// A live monster's record, into the table on top of the stack: enemy, slot, species, state ("standing", "downed", "staggered"), and the
// reaction holding it.
void FillEnemy(lua_State *thread, const combat::Enemy &enemy) {
    SetNumber(thread, "enemy", enemy.handle);
    SetNumber(thread, "slot", enemy.slot);
    SetString(thread, "species", enemy.species >= 0 ? enemies::SpeciesId(enemy.species) : std::string("none"));
    const combat::Reaction *held = combat::HeldReaction(enemy.slot);
    SetString(thread, "state", held != nullptr ? combat::StateName(held->state) : std::string_view("standing"));
    if (held != nullptr) {
        SetString(thread, "reaction", held->name);
    }
    // Its poise, where its species has some (combat/poise.hpp): full until a hit takes from it.
    if (const combat::PoiseSettings *settings = combat::SpeciesPoise(enemy.species)) {
        const combat::Meter *meter = combat::PoiseMeter(enemy.slot);
        SetNumber(thread, "poise", meter != nullptr ? meter->poise : settings->meter);
        SetNumber(thread, "max_poise", settings->meter);
    }
}

// The live monster a request's enemy names, or none (said in message, with code): a handle from an enemy event or enemies.list, its
// monster still alive ("not_found" otherwise), a whole number ("invalid_argument" otherwise).
const combat::Enemy *EnemyField(lua_State *thread, const char *call, std::string &message, const char *&code) {
    const std::optional<int> handle = WholeField(thread, call, "enemy", 0, std::numeric_limits<int>::max(), std::nullopt, message);
    code = "invalid_argument";
    if (!handle) {
        return nullptr;
    }
    const combat::Enemy *enemy = combat::EnemyOf(*handle);
    if (enemy == nullptr) {
        message = std::format("{}: enemy {} is no live monster (defeated, or its floor left)", call, *handle);
        code = "not_found";
    }
    return enemy;
}

int EnemiesList(lua_State *thread) {
    const std::vector<combat::Enemy> live = combat::Enemies();
    lua_createtable(thread, static_cast<int>(live.size()), 0);
    for (std::size_t i = 0; i < live.size(); i++) {
        lua_createtable(thread, 0, 5);
        FillEnemy(thread, live[i]);
        lua_rawseti(thread, -2, static_cast<int>(i) + 1);
    }
    return 1;
}

int EnemiesGet(lua_State *thread) {
    std::string          message;
    const char          *code = nullptr;
    const combat::Enemy *enemy = EnemyField(thread, "game.enemies.get", message, code);
    if (enemy == nullptr) {
        return Fail(thread, message, code);
    }
    lua_createtable(thread, 0, 5);
    FillEnemy(thread, *enemy);
    return 1;
}

// Asks a monster to be held with reaction, which it takes up as its next tick starts; returns {enemy, state, reaction, queued}.
int AskHold(lua_State *thread, const combat::Enemy &enemy, combat::Reaction reaction) {
    const std::string name = reaction.name;
    const combat::State state = reaction.state;
    combat::Ask(enemy.slot, {.kind = combat::Request::Kind::Hold, .reaction = std::move(reaction)});
    lua_createtable(thread, 0, 4);
    SetNumber(thread, "enemy", enemy.handle);
    SetString(thread, "state", combat::StateName(state));
    SetString(thread, "reaction", name);
    SetBool(thread, "queued", true);
    return 1;
}

int EnemiesDown(lua_State *thread) {
    std::string          message;
    const char          *code = nullptr;
    const combat::Enemy *enemy = EnemyField(thread, "game.enemies.down", message, code);
    if (enemy == nullptr) {
        return Fail(thread, message, code);
    }
    // Its own fall and get-up (fitted to the rules' length by its species' marks, where it has them); a model that can't fall staggers.
    std::optional<combat::Reaction> reaction =
        combat::KnockReaction(enemy->model, combat::MotionKeys(enemy->model), true, combat::SpeciesPoise(enemy->species), combat::CurrentRules());
    if (!reaction) {
        return Fail(thread, std::format("game.enemies.down: {} has no motion to fall or stagger with", enemies::SpeciesId(enemy->species)), "failed");
    }
    return AskHold(thread, *enemy, std::move(*reaction));
}

int EnemiesStagger(lua_State *thread) {
    std::string          message;
    const char          *code = nullptr;
    const combat::Enemy *enemy = EnemyField(thread, "game.enemies.stagger", message, code);
    if (enemy == nullptr) {
        return Fail(thread, message, code);
    }
    std::optional<combat::Reaction> reaction = combat::StaggerReaction(enemy->model, combat::MotionKeys(enemy->model));
    if (!reaction) {
        return Fail(thread, std::format("game.enemies.stagger: {} has no hit reaction to stagger with", enemies::SpeciesId(enemy->species)), "failed");
    }
    return AskHold(thread, *enemy, std::move(*reaction));
}

// One step of a script's reaction, the table on the stack's top: {motion, loop_ticks?, speed?, end_frame?}, its motion one the model has.
std::optional<combat::MotionStep> ReactionStep(lua_State *thread, const combat::Enemy &enemy, std::string &message) {
    if (!lua_istable(thread, -1) || !OnlyFields(thread, {"motion", "loop_ticks", "speed", "end_frame"})) {
        message = "game.enemies.play: a step is {motion: string, loop_ticks: number?, speed: number?, end_frame: number?}";
        return std::nullopt;
    }
    combat::MotionStep step;
    lua_getfield(thread, -1, "motion");
    if (lua_type(thread, -1) == LUA_TSTRING) {
        step.motion = lua_tostring(thread, -1);
    }
    lua_pop(thread, 1);
    if (combat::MotionIndex(enemy.model, step.motion) < 0) {
        message = std::format("game.enemies.play: {}'s model has no motion called \"{}\"", enemies::SpeciesId(enemy.species), step.motion);
        return std::nullopt;
    }
    const auto number = [&](const char *field, double least, double most, double &out) {
        lua_getfield(thread, -1, field);
        bool good = true;
        if (!lua_isnil(thread, -1)) {
            const double value = lua_type(thread, -1) == LUA_TNUMBER ? lua_tonumber(thread, -1) : std::nan("");
            good = std::isfinite(value) && value >= least && value <= most;
            out = value;
        }
        lua_pop(thread, 1);
        return good;
    };
    double loop = 0.0;
    double speed = -1.0;
    double end_frame = -1.0;
    if (!number("loop_ticks", 1.0, kMostLoopTicks, loop) || loop != std::floor(loop) || !number("speed", 0.0, 100.0, speed) || speed == 0.0 ||
        !number("end_frame", 0.0, 100000.0, end_frame) || end_frame != std::floor(end_frame)) {
        message = std::format("game.enemies.play: a step's loop_ticks is a whole number from 1 to {}, its speed above 0 and at most 100 frames a tick, its end_frame a whole frame "
                              "from 0",
                              kMostLoopTicks);
        return std::nullopt;
    }
    step.loop_ticks = static_cast<int>(loop);
    step.speed = static_cast<float>(speed);
    step.until = static_cast<int>(end_frame);
    return step;
}

int EnemiesPlay(lua_State *thread) {
    std::string          message;
    const char          *code = nullptr;
    const combat::Enemy *enemy = EnemyField(thread, "game.enemies.play", message, code);
    if (enemy == nullptr) {
        return Fail(thread, message, code);
    }
    combat::Reaction reaction;
    const std::optional<std::string> name = StringField(thread, "name");
    if (!name || name->empty() || name->size() > 64) {
        return Fail(thread, "game.enemies.play: name is the reaction's own, 1 to 64 characters, as events tell it", "invalid_argument");
    }
    reaction.name = *name;
    reaction.lock_on = StringField(thread, "lock_on").value_or("");
    if (HasField(thread, "state")) {
        const std::optional<std::string> state = StringField(thread, "state");
        if (state != "downed" && state != "staggered") {
            return Fail(thread, "game.enemies.play: state is \"downed\" (it lies on the ground, hit where it lies) or \"staggered\"", "invalid_argument");
        }
        reaction.state = *state == "downed" ? combat::State::Downed : combat::State::Staggered;
    }
    lua_getfield(thread, 1, "steps");
    const bool listed = lua_istable(thread, -1) && PlainList(thread);
    const int  count = listed ? static_cast<int>(lua_objlen(thread, -1)) : 0;
    if (count < 1 || count > kMostReactionSteps) {
        lua_pop(thread, 1);
        return Fail(thread, std::format("game.enemies.play: steps is a list of 1 to {} steps", kMostReactionSteps), "invalid_argument");
    }
    for (int i = 1; i <= count; i++) {
        lua_rawgeti(thread, -1, i);
        std::optional<combat::MotionStep> step = ReactionStep(thread, *enemy, message);
        lua_pop(thread, 1);
        if (!step) {
            lua_pop(thread, 1);
            return Fail(thread, message, "invalid_argument");
        }
        reaction.steps.push_back(std::move(*step));
    }
    lua_pop(thread, 1);
    return AskHold(thread, *enemy, std::move(reaction));
}

int EnemiesRelease(lua_State *thread) {
    std::string          message;
    const char          *code = nullptr;
    const combat::Enemy *enemy = EnemyField(thread, "game.enemies.release", message, code);
    if (enemy == nullptr) {
        return Fail(thread, message, code);
    }
    // A hold asked for and not yet taken up is called off too: the release replaces it.
    const bool held = combat::Held(enemy->slot) || combat::Asked(enemy->slot);
    if (held) {
        combat::Ask(enemy->slot, {.kind = combat::Request::Kind::Release});
    }
    lua_createtable(thread, 0, 2);
    SetNumber(thread, "enemy", enemy->handle);
    SetBool(thread, "queued", held);
    return 1;
}

// ---- entities (Jeffie's entities.* and physics.query, on the combat framework's handles: docs/SCRIPTING.md "Calls") ----

// Retail's and the species documents' ranges for what a script sets on a live monster.
constexpr int kMostMonsterHp = 1000000;     // a most set by a script, as vanilla:enemy.spawn's (enemies/hooks.cpp)
constexpr int kMostMonsterLife = 9999999;   // its life, up to the most a species document may give
constexpr int kMostMonsterStat = 32767;
// A shove's speed in game units a tick, clamped as Jeffie's is, and a query's reach.
constexpr double kLeastKnock = 0.5;
constexpr double kMostKnock = 40.0;
// A tint's longest, a minute (Jeffie's), and a scale's bounds: a monster drawn at half to three times its own size.
constexpr int    kMostTintFrames = 3600;
constexpr double kLeastScale = 0.5;
constexpr double kMostScale = 3.0;
constexpr double kMostQueryRadius = 10000.0;
constexpr double kMostCoordinate = 1000000.0;

// A whole number at index as a handle, or none.
std::optional<int> HandleNumber(lua_State *thread, int index) {
    if (lua_type(thread, index) != LUA_TNUMBER) {
        return std::nullopt;
    }
    const double number = lua_tonumber(thread, index);
    return number == std::floor(number) && number >= 0.0 && number <= std::numeric_limits<int>::max() ? std::optional(static_cast<int>(number)) : std::nullopt;
}

// The handle a value names: a whole number (an enemy event's enemy, entities.query's id), or a table {id = handle}, its id a number;
// none otherwise.
std::optional<int> HandleValue(lua_State *thread, int index) {
    if (!lua_istable(thread, index)) {
        return HandleNumber(thread, index);
    }
    lua_getfield(thread, index, "id");
    const std::optional<int> handle = HandleNumber(thread, -1);
    lua_pop(thread, 1);
    return handle;
}

// The live monster a request's entity names, and its state as the game holds it; none (said in message, with code) for a handle that
// isn't one ("invalid_argument") or names no live monster ("not_found").
struct LiveEntity {
    combat::Enemy       enemy;
    quest::MonsterState state;
};

std::optional<LiveEntity> EntityField(lua_State *thread, const char *call, std::string &message, const char *&code) {
    std::optional<int> handle;
    if (lua_istable(thread, 1)) {
        lua_getfield(thread, 1, "entity");
        handle = HandleValue(thread, -1);
        lua_pop(thread, 1);
    }
    code = "invalid_argument";
    if (!handle) {
        message = std::format("{}: entity is a monster's handle (an enemy event's enemy), or {{id = handle}}", call);
        return std::nullopt;
    }
    const combat::Enemy *enemy = combat::EnemyOf(*handle);
    const std::optional<quest::MonsterState> state = enemy != nullptr ? Game().Monster(enemy->slot) : std::nullopt;
    if (!state) {
        message = std::format("{}: entity {} is no live monster (defeated, or its floor left)", call, *handle);
        code = "not_found";
        return std::nullopt;
    }
    return LiveEntity{.enemy = *enemy, .state = *state};
}

// An item's ID by its number, "none" for none (a number nothing loaded has too).
std::string ItemIdOf(int number) {
    const item::Def *def = number >= 0 ? item::Find(item::Definition(number)) : nullptr;
    return def != nullptr ? def->id : std::string("none");
}

void SetPosition(lua_State *thread, const char *field, float x, float y, float z) {
    lua_createtable(thread, 0, 3);
    SetNumber(thread, "x", x);
    SetNumber(thread, "y", y);
    SetNumber(thread, "z", z);
    lua_setfield(thread, -2, field);
}

// A live monster's record, into the table on top of the stack: what enemies.get gives (its handle as id), its life, stats and place.
void FillEntity(lua_State *thread, const LiveEntity &live) {
    SetNumber(thread, "id", live.enemy.handle);
    SetString(thread, "type", "monster");
    SetString(thread, "status", "alive");
    FillEnemy(thread, live.enemy);
    lua_pushnil(thread);
    lua_setfield(thread, -2, "enemy"); // it's id here, as Jeffie's
    lua_createtable(thread, 0, 2);
    SetNumber(thread, "current", live.state.hp);
    SetNumber(thread, "maximum", live.state.max_hp);
    lua_setfield(thread, -2, "health");
    lua_createtable(thread, 0, 3);
    SetNumber(thread, "defense", live.state.defense);
    SetNumber(thread, "reward_exp", live.state.reward_exp);
    SetNumber(thread, "reward_money", live.state.reward_money);
    lua_setfield(thread, -2, "combat");
    SetString(thread, "drop_item", ItemIdOf(live.state.drop_item));
    SetBool(thread, "revealed", live.state.revealed);
    SetBool(thread, "in_play", live.state.in_play);
    SetPosition(thread, "position", live.state.x, live.state.y, live.state.z);
}

// Every live monster the game holds, by slot.
std::vector<LiveEntity> LiveEntities() {
    std::vector<LiveEntity> live;
    for (const combat::Enemy &enemy : combat::Enemies()) {
        if (const std::optional<quest::MonsterState> state = Game().Monster(enemy.slot)) {
            live.push_back({.enemy = enemy, .state = *state});
        }
    }
    return live;
}

int EntitiesQuery(lua_State *thread) {
    // The one filter, Jeffie's: {type = "monster"}, the default.
    if (lua_istable(thread, 1)) {
        lua_getfield(thread, 1, "type");
        const bool monster = lua_isnil(thread, -1) || (lua_type(thread, -1) == LUA_TSTRING && std::string_view(lua_tostring(thread, -1)) == "monster");
        lua_pop(thread, 1);
        if (!monster) {
            return Fail(thread, "game.entities.query: type is \"monster\", the only kind of entity", "invalid_argument");
        }
    }
    const std::vector<LiveEntity> live = LiveEntities();
    lua_createtable(thread, 0, 3);
    SetString(thread, "type", "monster");
    SetNumber(thread, "count", static_cast<double>(live.size()));
    lua_createtable(thread, static_cast<int>(live.size()), 0);
    for (std::size_t i = 0; i < live.size(); i++) {
        lua_createtable(thread, 0, 14);
        FillEntity(thread, live[i]);
        lua_rawseti(thread, -2, static_cast<int>(i) + 1);
    }
    lua_setfield(thread, -2, "entities");
    return 1;
}

int EntitiesGet(lua_State *thread) {
    if (lua_gettop(thread) != 1) {
        return Fail(thread, "game.entities.get takes one handle, or {id = handle}", "invalid_argument");
    }
    const std::optional<int> handle = HandleValue(thread, 1);
    if (!handle) {
        return Fail(thread, "game.entities.get: a monster's handle (an enemy event's enemy), or {id = handle}", "invalid_argument");
    }
    const combat::Enemy *enemy = combat::EnemyOf(*handle);
    const std::optional<quest::MonsterState> state = enemy != nullptr ? Game().Monster(enemy->slot) : std::nullopt;
    // A stale handle is an answer, as Jeffie's: its monster gone, or its floor left.
    if (!state) {
        lua_createtable(thread, 0, 3);
        SetNumber(thread, "id", *handle);
        SetString(thread, "type", "monster");
        SetString(thread, "status", "expired");
        return 1;
    }
    lua_createtable(thread, 0, 14);
    FillEntity(thread, {.enemy = *enemy, .state = *state});
    return 1;
}

int EntitiesSetStats(lua_State *thread) {
    constexpr const char *kCall = "game.entities.set_stats";
    std::string           message;
    const char           *code = nullptr;
    const std::optional<LiveEntity> live = EntityField(thread, kCall, message, code);
    if (!live) {
        return Fail(thread, message, code);
    }
    quest::MonsterStats stats;
    struct Bound {
        const char         *field;
        int                 most;
        std::optional<int> *into;
        int                 least;
    };
    for (const Bound &bound : {Bound{"hp", kMostMonsterLife, &stats.hp, 1}, Bound{"max_hp", kMostMonsterHp, &stats.max_hp, 1},
                               Bound{"defense", kMostMonsterStat, &stats.defense, 0}, Bound{"reward_exp", kMostMonsterStat, &stats.reward_exp, 0},
                               Bound{"reward_money", kMostMoney, &stats.reward_money, 0}}) {
        lua_getfield(thread, 1, bound.field);
        const bool given = !lua_isnil(thread, -1);
        lua_pop(thread, 1);
        if (given) {
            *bound.into = WholeField(thread, kCall, bound.field, bound.least, bound.most, std::nullopt, message);
            if (!*bound.into) {
                return Fail(thread, message, "invalid_argument");
            }
        }
    }
    lua_getfield(thread, 1, "drop_item");
    if (!lua_isnil(thread, -1)) {
        const std::string id = lua_type(thread, -1) == LUA_TSTRING ? lua_tostring(thread, -1) : "";
        const item::Def  *def = id == "none" ? nullptr : item::Find(std::string_view(id));
        if (id != "none" && def == nullptr) {
            lua_pop(thread, 1);
            return Fail(thread, std::format("{}: drop_item is an item's ID, or \"none\"", kCall), "invalid_argument");
        }
        stats.drop_item = def != nullptr ? def->number : -1;
    }
    lua_pop(thread, 1);
    // The floor's exit key a monster carries stays with it: without it the floor couldn't be left.
    if (stats.drop_item && live->state.drop_item >= 0 && *stats.drop_item != live->state.drop_item) {
        const item::Def        *carried = item::Find(item::Definition(live->state.drop_item));
        const item::DungeonKey *key = carried != nullptr ? carried->Get<item::DungeonKey>() : nullptr;
        if (key != nullptr && key->opens == item::DungeonKey::Opens::FloorExit) {
            return Fail(thread, std::format("{}: the monster carries the floor's key, {}, which stays with it", kCall, carried->id), "failed");
        }
    }
    if (!stats.hp && !stats.max_hp && !stats.defense && !stats.reward_exp && !stats.reward_money && !stats.drop_item) {
        return Fail(thread, std::format("{}: give at least one of hp, max_hp, defense, reward_exp, reward_money, drop_item", kCall), "invalid_argument");
    }
    if (stats.hp && *stats.hp > stats.max_hp.value_or(live->state.max_hp)) {
        return Fail(thread, std::format("{}: hp {} is more than the monster's most, {}", kCall, *stats.hp, stats.max_hp.value_or(live->state.max_hp)), "invalid_argument");
    }
    if (!Game().SetMonsterStats(live->enemy.slot, stats)) {
        return Fail(thread, std::format("{}: entity {} is no live monster", kCall, live->enemy.handle), "not_found");
    }
    const std::optional<quest::MonsterState> after = Game().Monster(live->enemy.slot);
    lua_createtable(thread, 0, 4);
    SetNumber(thread, "entity", live->enemy.handle);
    const auto fill = [&](const char *field, const quest::MonsterState &state) {
        lua_createtable(thread, 0, 6);
        SetNumber(thread, "hp", state.hp);
        SetNumber(thread, "max_hp", state.max_hp);
        SetNumber(thread, "defense", state.defense);
        SetNumber(thread, "reward_exp", state.reward_exp);
        SetNumber(thread, "reward_money", state.reward_money);
        SetString(thread, "drop_item", ItemIdOf(state.drop_item));
        lua_setfield(thread, -2, field);
    };
    const quest::MonsterState now = after.value_or(live->state);
    fill("previous", live->state);
    fill("stats", now);
    SetBool(thread, "changed", now.hp != live->state.hp || now.max_hp != live->state.max_hp || now.defense != live->state.defense ||
                                   now.reward_exp != live->state.reward_exp || now.reward_money != live->state.reward_money || now.drop_item != live->state.drop_item);
    return 1;
}

int EntitiesKnockback(lua_State *thread) {
    constexpr const char *kCall = "game.entities.knockback";
    std::string           message;
    const char           *code = nullptr;
    const std::optional<LiveEntity> live = EntityField(thread, kCall, message, code);
    if (!live) {
        return Fail(thread, message, code);
    }
    double x = std::nan("");
    double z = std::nan("");
    lua_getfield(thread, 1, "direction");
    if (lua_istable(thread, -1)) {
        lua_getfield(thread, -1, "x");
        x = lua_type(thread, -1) == LUA_TNUMBER ? lua_tonumber(thread, -1) : std::nan("");
        lua_getfield(thread, -2, "z");
        z = lua_type(thread, -1) == LUA_TNUMBER ? lua_tonumber(thread, -1) : std::nan("");
        lua_pop(thread, 2);
    }
    lua_pop(thread, 1);
    if (!std::isfinite(x) || !std::isfinite(z) || (x == 0.0 && z == 0.0)) {
        return Fail(thread, std::format("{}: direction is {{x, z}}, along the ground, not zero", kCall), "invalid_argument");
    }
    const std::optional<double> speed = FiniteField(thread, "speed");
    if (!speed) {
        return Fail(thread, std::format("{}: speed is a number, game units a tick", kCall), "invalid_argument");
    }
    // Made of length 1 here, in double, so no size of number given turns into nothing or into infinities.
    const double scale = std::max(std::abs(x), std::abs(z));
    const double ux = x / scale;
    const double uz = z / scale;
    const double length = std::sqrt(ux * ux + uz * uz);
    // A species no blow moves isn't shoved either.
    if (!(live->state.knockback > 0.0f)) {
        return Fail(thread, std::format("{}: entity {}'s species is moved by no blow (its knockback is 0)", kCall, live->enemy.handle), "failed");
    }
    // A monster a reaction holds stands still each tick, which would cancel the shove (combat/control.hpp).
    if (combat::Held(live->enemy.slot) || combat::Asked(live->enemy.slot)) {
        return Fail(thread, std::format("{}: entity {} is held by a reaction, which keeps it still", kCall, live->enemy.handle), "failed");
    }
    const double clamped = std::clamp(*speed, kLeastKnock, kMostKnock);
    if (!Game().KnockMonster(live->enemy.slot, static_cast<float>(ux / length), static_cast<float>(uz / length), static_cast<float>(clamped))) {
        return Fail(thread, std::format("{}: entity {} is no live monster", kCall, live->enemy.handle), "not_found");
    }
    lua_createtable(thread, 0, 2);
    SetNumber(thread, "entity", live->enemy.handle);
    SetNumber(thread, "speed", clamped);
    return 1;
}

// A colour a live monster is drawn in for a while (Jeffie's entities.tint): each channel multiplies the lights it's drawn in, so white
// leaves it as it is; a new tint replaces the last, 0 frames ends it, and it ends with the monster.
int EntitiesTint(lua_State *thread) {
    constexpr const char *kCall = "game.entities.tint";
    std::string           message;
    const char           *code = nullptr;
    const std::optional<LiveEntity> live = EntityField(thread, kCall, message, code);
    if (!live) {
        return Fail(thread, message, code);
    }
    std::array<int, 3> channels{};
    bool               colour = false;
    lua_getfield(thread, 1, "color");
    if (lua_istable(thread, -1)) {
        colour = true;
        for (std::size_t i = 0; i < channels.size(); ++i) {
            lua_getfield(thread, -1, std::array{"r", "g", "b"}[i]);
            const double value = lua_type(thread, -1) == LUA_TNUMBER ? lua_tonumber(thread, -1) : -1.0;
            lua_pop(thread, 1);
            if (!(value == std::floor(value) && value >= 0.0 && value <= 255.0)) {
                colour = false;
                break;
            }
            channels[i] = static_cast<int>(value);
        }
    }
    lua_pop(thread, 1);
    if (!colour) {
        return Fail(thread, std::format("{}: color is {{r, g, b}}, each a whole number from 0 to 255", kCall), "invalid_argument");
    }
    const std::optional<int> frames = WholeField(thread, kCall, "frames", 0, kMostTintFrames, std::nullopt, message);
    if (!frames) {
        return Fail(thread, message, "invalid_argument");
    }
    const combat::Tint tint{.r = static_cast<float>(channels[0]) / 255.0f, .g = static_cast<float>(channels[1]) / 255.0f,
                            .b = static_cast<float>(channels[2]) / 255.0f, .frames = *frames};
    if (!combat::SetTint(live->enemy.slot, tint)) {
        return Fail(thread, std::format("{}: entity {} is no live monster", kCall, live->enemy.handle), "failed");
    }
    lua_createtable(thread, 0, 3);
    SetNumber(thread, "entity", live->enemy.handle);
    lua_createtable(thread, 0, 3);
    SetNumber(thread, "r", channels[0]);
    SetNumber(thread, "g", channels[1]);
    SetNumber(thread, "b", channels[2]);
    lua_setfield(thread, -2, "color");
    SetNumber(thread, "frames", *frames);
    return 1;
}

// A live monster drawn at a size (Jeffie's entities.scale_set): its own size times scale, model and shadow; its spheres go where the
// larger or smaller model's frames are, at their own radius. The scale is the calling pack's: another pack's script can't change it, 1
// gives it back, and it's given back with the monster or as the pack's scripts are suspended.
int EntitiesScaleSet(lua_State *thread) {
    constexpr const char *kCall = "game.entities.scale_set";
    std::string           message;
    const char           *code = nullptr;
    const std::optional<LiveEntity> live = EntityField(thread, kCall, message, code);
    if (!live) {
        return Fail(thread, message, code);
    }
    const std::optional<double> scale = FiniteField(thread, "scale");
    if (!scale || *scale < kLeastScale || *scale > kMostScale) {
        return Fail(thread, std::format("{}: scale is a number from {} to {}", kCall, kLeastScale, kMostScale), "invalid_argument");
    }
    const std::string_view pack = CallingPack(thread);
    const combat::Scale   *held = combat::ScaleOf(live->enemy.slot);
    if (held != nullptr && held->owner != pack) {
        return Fail(thread, std::format("{}: entity {}'s scale is pack {}'s", kCall, live->enemy.handle, held->owner), "failed");
    }
    const double previous = held != nullptr ? held->factor : 1.0;
    const double factor = *scale;
    if (!combat::SetScale(live->enemy.slot, factor == 1.0 ? std::nullopt : std::optional{combat::Scale{.factor = factor, .owner = std::string(pack)}})) {
        return Fail(thread, std::format("{}: entity {} is no live monster", kCall, live->enemy.handle), "failed");
    }
    lua_createtable(thread, 0, 5);
    SetNumber(thread, "entity", live->enemy.handle);
    SetBool(thread, "changed", previous != factor);
    SetNumber(thread, "previous_factor", previous);
    SetNumber(thread, "scale", factor);
    SetString(thread, "owner", factor == 1.0 ? std::string_view("") : pack); // a literal: Lua copies from its pointer, never null
    return 1;
}

// The most a status lasts, in ticks, as Jeffie's.
constexpr int kMostStatusTicks = 32767;

int CombatDamage(lua_State *thread) {
    constexpr const char *kCall = "game.combat.damage";
    std::string           message;
    const char           *code = nullptr;
    const std::optional<LiveEntity> live = EntityField(thread, kCall, message, code);
    if (!live) {
        return Fail(thread, message, code);
    }
    const std::optional<int> amount = WholeField(thread, kCall, "amount", 1, combat::kMostScriptDamage, std::nullopt, message);
    if (!amount) {
        return Fail(thread, message, "invalid_argument");
    }
    if (!live->state.revealed) {
        return Fail(thread, std::format("{}: entity {} is a mimic still in its chest, which takes no damage", kCall, live->enemy.handle), "failed");
    }
    // Taken as the monster's next tick starts, a hit with no character (combat/control.hpp, CMonstorUnit's tick).
    const int waiting = combat::AskDamage(live->enemy.slot, *amount);
    lua_createtable(thread, 0, 5);
    SetNumber(thread, "entity", live->enemy.handle);
    SetNumber(thread, "amount", *amount);
    SetNumber(thread, "waiting", waiting);
    SetNumber(thread, "hp", live->state.hp);
    SetBool(thread, "queued", true);
    return 1;
}

int CombatStatusAdd(lua_State *thread) {
    constexpr const char *kCall = "game.combat.status_add";
    std::string           message;
    const char           *code = nullptr;
    const std::optional<LiveEntity> live = EntityField(thread, kCall, message, code);
    if (!live) {
        return Fail(thread, message, code);
    }
    lua_getfield(thread, 1, "status");
    const std::string status = lua_type(thread, -1) == LUA_TSTRING ? lua_tostring(thread, -1) : "";
    lua_pop(thread, 1);
    if (status != "slow" && status != "stop") {
        return Fail(thread, std::format("{}: status is \"slow\" or \"stop\"", kCall), "invalid_argument");
    }
    const std::optional<int> ticks = WholeField(thread, kCall, "duration_frames", 1, kMostStatusTicks, std::nullopt, message);
    if (!ticks) {
        return Fail(thread, message, "invalid_argument");
    }
    const std::optional<quest::MonsterStatusResult> result =
        Game().GiveMonsterStatus(live->enemy.slot, status == "slow" ? quest::MonsterStatus::Slow : quest::MonsterStatus::Stop, *ticks);
    if (!result) {
        return Fail(thread, std::format("{}: entity {} is no live monster", kCall, live->enemy.handle), "not_found");
    }
    using Refused = quest::MonsterStatusResult::Refused;
    if (result->refused != Refused::No) {
        const std::string_view why = result->refused == Refused::Immune      ? "its species takes no status"
                                     : result->refused == Refused::Slowed    ? "the game slowed it already, until a stop, poison or anger ends it"
                                                                             : "another status holds it (a stop, poison or anger), as a slowing hit wouldn't take";
        return Fail(thread, std::format("{}: entity {}: {}", kCall, live->enemy.handle, why), "failed");
    }
    lua_createtable(thread, 0, 5);
    SetNumber(thread, "entity", live->enemy.handle);
    SetString(thread, "status", status);
    SetNumber(thread, "duration_frames", result->frames);
    SetNumber(thread, "previous_frames", result->previous);
    SetBool(thread, "changed", result->frames != result->previous);
    return 1;
}

// A pack's bursts a tick (game.effects.burst): a volley's, well short of the game's places for them (three blasts, sixteen of each of
// the others), so one pack's loop can't fill them in a tick.
constexpr int kMostBurstsTick = 4;

int EffectsBurst(lua_State *thread) {
    constexpr const char *kCall = "game.effects.burst";
    constexpr std::array<std::pair<std::string_view, quest::Burst>, 5> kKinds = {{{"explosion", quest::Burst::Explosion},
                                                                                  {"heal", quest::Burst::Heal},
                                                                                  {"sparks", quest::Burst::Sparks},
                                                                                  {"guard", quest::Burst::Guard},
                                                                                  {"impact", quest::Burst::Impact}}};
    lua_getfield(thread, 1, "kind");
    const std::string kind = lua_type(thread, -1) == LUA_TSTRING ? lua_tostring(thread, -1) : "";
    lua_pop(thread, 1);
    const auto found = std::ranges::find(kKinds, std::string_view(kind), &std::pair<std::string_view, quest::Burst>::first);
    if (found == kKinds.end()) {
        return Fail(thread, std::format("{}: kind is \"explosion\", \"heal\", \"sparks\", \"guard\" or \"impact\"", kCall), "invalid_argument");
    }
    double position[3] = {std::nan(""), std::nan(""), std::nan("")};
    lua_getfield(thread, 1, "position");
    if (lua_istable(thread, -1)) {
        const char *axes[3] = {"x", "y", "z"};
        for (int a = 0; a < 3; a++) {
            lua_getfield(thread, -1, axes[a]);
            position[a] = lua_type(thread, -1) == LUA_TNUMBER ? lua_tonumber(thread, -1) : std::nan("");
            lua_pop(thread, 1);
        }
    }
    lua_pop(thread, 1);
    if (std::ranges::any_of(position, [](double v) { return !std::isfinite(v) || std::abs(v) > kMostCoordinate; })) {
        return Fail(thread, std::format("{}: position is {{x, y, z}}, each within {:g}", kCall, kMostCoordinate), "invalid_argument");
    }
    double scale = 1.0;
    lua_getfield(thread, 1, "scale");
    const bool given = !lua_isnil(thread, -1);
    lua_pop(thread, 1);
    if (given) {
        const std::optional<double> number = FiniteField(thread, "scale");
        if (!number || *number < 0.1 || *number > 4.0) {
            return Fail(thread, std::format("{}: scale is a number from 0.1 to 4", kCall), "invalid_argument");
        }
        scale = *number;
    }
    if (CountThisTick(thread, "effects.burst") > kMostBurstsTick) {
        return Fail(thread, std::format("{}: a pack plays at most {} bursts a tick", kCall, kMostBurstsTick), "failed");
    }
    // A main script runs as the game starts, before there's a game to ask.
    if (quest::Game() == nullptr || !Game().PlayBurst(found->second, static_cast<float>(position[0]), static_cast<float>(position[1]), static_cast<float>(position[2]),
                          static_cast<float>(scale))) {
        return Fail(thread,
                    std::format("{}: no dungeon floor is under the player's control{}", kCall, found->second == quest::Burst::Explosion ? ", or this floor has no bomb's picture" : ""),
                    "failed");
    }
    lua_createtable(thread, 0, 1);
    SetString(thread, "kind", kind);
    return 1;
}

int PhysicsQuery(lua_State *thread) {
    constexpr const char *kCall = "game.physics.query";
    lua_getfield(thread, 1, "shape");
    const bool sphere = lua_type(thread, -1) == LUA_TSTRING && std::string_view(lua_tostring(thread, -1)) == "sphere";
    lua_pop(thread, 1);
    if (!sphere) {
        return Fail(thread, std::format("{}: shape is \"sphere\", the only one", kCall), "invalid_argument");
    }
    double center[3] = {std::nan(""), std::nan(""), std::nan("")};
    lua_getfield(thread, 1, "center");
    if (lua_istable(thread, -1)) {
        const char *axes[3] = {"x", "y", "z"};
        for (int a = 0; a < 3; a++) {
            lua_getfield(thread, -1, axes[a]);
            center[a] = lua_type(thread, -1) == LUA_TNUMBER ? lua_tonumber(thread, -1) : std::nan("");
            lua_pop(thread, 1);
        }
    }
    lua_pop(thread, 1);
    if (std::ranges::any_of(center, [](double v) { return !std::isfinite(v) || std::abs(v) > kMostCoordinate; })) {
        return Fail(thread, std::format("{}: center is {{x, y, z}}, each within {:g}", kCall, kMostCoordinate), "invalid_argument");
    }
    const std::optional<double> radius = FiniteField(thread, "radius");
    if (!radius || *radius < 0.0 || *radius > kMostQueryRadius) {
        return Fail(thread, std::format("{}: radius is a number from 0 to {:g}", kCall, kMostQueryRadius), "invalid_argument");
    }
    // Monsters' positions (their origins: not their size, walls or what stands between), within the sphere or on it, by slot.
    std::vector<std::pair<LiveEntity, double>> matches;
    for (LiveEntity &live : LiveEntities()) {
        const double dx = live.state.x - center[0];
        const double dy = live.state.y - center[1];
        const double dz = live.state.z - center[2];
        const double distance = std::sqrt(dx * dx + dy * dy + dz * dz);
        if (distance <= *radius) {
            matches.emplace_back(std::move(live), distance);
        }
    }
    lua_createtable(thread, 0, 5);
    SetString(thread, "shape", "sphere");
    lua_createtable(thread, 0, 3);
    SetNumber(thread, "x", center[0]);
    SetNumber(thread, "y", center[1]);
    SetNumber(thread, "z", center[2]);
    lua_setfield(thread, -2, "center");
    SetNumber(thread, "radius", *radius);
    SetNumber(thread, "count", static_cast<double>(matches.size()));
    lua_createtable(thread, static_cast<int>(matches.size()), 0);
    for (std::size_t i = 0; i < matches.size(); i++) {
        const auto &[live, distance] = matches[i];
        lua_createtable(thread, 0, 5);
        SetNumber(thread, "entity", live.enemy.handle);
        SetString(thread, "type", "monster");
        SetNumber(thread, "slot", live.enemy.slot);
        SetPosition(thread, "position", live.state.x, live.state.y, live.state.z);
        SetNumber(thread, "distance", distance);
        lua_rawseti(thread, -2, static_cast<int>(i) + 1);
    }
    lua_setfield(thread, -2, "matches");
    return 1;
}

#define DC_ENEMY "{enemy: number, slot: number, species: string, state: \"standing\" | \"downed\" | \"staggered\", reaction: string?, poise: number?, max_poise: number?}"
#define DC_ASKED "{enemy: number, state: \"downed\" | \"staggered\", reaction: string, queued: true}"
#define DC_POSITION "{x: number, y: number, z: number}"
#define DC_ENTITY                                                                                                                                 \
    "{id: number, type: \"monster\", status: \"alive\", slot: number, species: string, state: \"standing\" | \"downed\" | \"staggered\", reaction: string?, " \
    "poise: number?, max_poise: number?, health: {current: number, maximum: number}, combat: {defense: number, reward_exp: number, reward_money: number}, " \
    "drop_item: string, revealed: boolean, in_play: boolean, position: " DC_POSITION "}"
#define DC_ENTITY_OR_GONE DC_ENTITY " | {id: number, type: \"monster\", status: \"expired\"}"
#define DC_ENTITY_STATS "{hp: number, max_hp: number, defense: number, reward_exp: number, reward_money: number, drop_item: string}"

const std::array kCalls = {
    Call{.domain = "session", .name = "get", .summary = "Whether a save is being played (story) or not (title).", .takes = "()", .returns = "{kind: \"title\" | \"story\"}", .phase = Phase::Any, .function = SessionGet},
    Call{.domain = "api", .name = "supports", .summary = "Whether this game offers a call, an event, a hook or an attached script's handler by that name, and which it is.", .takes = "(path: string)", .returns = "{path: string, supported: boolean, status: \"supported\" | \"unsupported\", reason: string, kind: (\"call\" | \"event\" | \"hook\" | \"handler\" | \"decision\")?}", .phase = Phase::Any, .function = ApiSupports, .args = Args::Positional},
    Call{.domain = "api", .name = "list", .summary = "Every call, event, hook and attached script's handler this game offers scripts, with what each does.", .takes = "()", .returns = "{{path: string, kind: \"call\" | \"event\" | \"hook\" | \"handler\" | \"decision\", summary: string, since: string, supported: true, status: \"supported\", reason: string, domain: string?, operation: string?, phase: string?, permission: string?, alias: string?, scripts: boolean?, of: string?, event: string?, hook: string?}}", .phase = Phase::Any, .function = ApiList},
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
    Call{.domain = "player", .name = "stamina_get", .summary = "The action gauge, the active character's stamina, in a dungeon.", .takes = "()", .returns = "{stamina: number, max_stamina: number}", .phase = Phase::Any, .function = PlayerStaminaGet},
    Call{.domain = "player", .name = "stamina_set", .summary = "Sets the action gauge (stamina, 0 to 100) or adds to it (add; less with a negative number), in a dungeon.", .takes = "(request: {stamina: number?, add: number?})", .returns = "{previous: number, stamina: number, max_stamina: number}", .phase = Phase::Any, .permission = Permission::Write, .function = PlayerStaminaSet, .args = Args::Table, .fields = "stamina add"},
    Call{.domain = "world", .name = "get", .summary = "Where the player is: a town, or a dungeon (by its ID) and floor.", .takes = "()", .returns = "{context: \"town\" | \"dungeon\", dungeon: string?, floor: number?}", .function = WorldGet},
    Call{.domain = "world", .name = "transition", .summary = "Goes to a town or a dungeon the world map offers now, from a town as its Move menu does, at the town's next frame of walking.", .takes = "(target: {id: string})", .returns = "{id: string, context: \"town\" | \"dungeon\", queued: boolean, changed: boolean}", .phase = Phase::Free, .permission = Permission::Write, .function = WorldTransition, .args = Args::Table, .fields = "id"},
    Call{.domain = "world", .name = "story_flag_get", .summary = "One of the save's story flags, 0 to 8,191, as the towns' scripts read it.", .takes = "(query: {id: number})", .returns = "{id: number, value: boolean}", .function = StoryFlagGet, .args = Args::Table, .fields = "id"},
    Call{.domain = "world", .name = "story_flag_set", .summary = "Sets or clears a story flag: only one whose meaning is known.", .takes = "(request: {id: number, value: boolean})", .returns = "{id: number, previous: boolean, value: boolean, changed: boolean}", .phase = Phase::Free, .permission = Permission::Write, .function = StoryFlagSet, .args = Args::Table, .fields = "id value"},
    Call{.domain = "world", .name = "map_flag_get", .summary = "One of a map's flags (maps 0 to 79, flags 1 to 511), as the towns' scripts read it.", .takes = "(query: {map_id: number, flag_id: number})", .returns = "{map_id: number, flag_id: number, value: boolean}", .function = MapFlagGet, .args = Args::Table, .fields = "map_id flag_id"},
    Call{.domain = "world", .name = "map_flag_set", .summary = "Sets or clears a map's flag.", .takes = "(request: {map_id: number, flag_id: number, value: boolean})", .returns = "{map_id: number, flag_id: number, previous: boolean, value: boolean, changed: boolean}", .phase = Phase::Free, .permission = Permission::Write, .function = MapFlagSet, .args = Args::Table, .fields = "map_id flag_id value"},
    Call{.domain = "world", .name = "number_get", .summary = "One of the save's 32 game numbers, as the towns' scripts read it.", .takes = "(query: {slot: number})", .returns = "{slot: number, value: number}", .function = NumberGet, .args = Args::Table, .fields = "slot"},
    Call{.domain = "world", .name = "number_set", .summary = "Sets one of the save's game numbers.", .takes = "(request: {slot: number, value: number})", .returns = "{slot: number, previous: number, value: number, changed: boolean}", .phase = Phase::Free, .permission = Permission::Write, .function = NumberSet, .args = Args::Table, .fields = "slot value"},
    Call{.domain = "shops", .name = "get", .summary = "A shop's goods as its documents leave them now, by ID or number, with what each costs and fetches.", .takes = "(query: {id: string?, shop_no: number?})", .returns = kShop, .function = ShopsGet, .args = Args::Table, .fields = "id shop_no"},
    Call{.domain = "dungeons", .name = "get", .summary = "A dungeon by ID: its number and floors, and with a save being played the deepest floor reached.", .takes = "(query: {id: string})", .returns = "{id: string, native_id: number, floor_count: number, deepest_floor_reached: number?, started: boolean?}", .phase = Phase::Any, .function = DungeonsGet, .args = Args::Table, .fields = "id"},
    Call{.domain = "dungeons", .name = "set_seed", .summary = "Builds the next random floor built from a seed you kept, once; {} drops a seed not yet used.", .takes = "(request: {seed: number?})", .returns = "{seed: number | \"random\", previous: number | \"random\"}", .phase = Phase::Play, .permission = Permission::Write, .function = DungeonsSetSeed, .args = Args::Table, .fields = "seed"},
    Call{.domain = "dungeons", .name = "set_modifiers", .summary = "Asks for more rooms, monsters and treasure boxes, in percent, on the random floors built from now on, within the game's tables; every pack's added together.", .takes = "(request: {rooms: number?, monsters: number?, chests: number?, chest_value: number?})", .returns = "{rooms: number, monsters: number, chests: number, chest_value: number}", .phase = Phase::Play, .permission = Permission::Write, .function = DungeonsSetModifiers, .args = Args::Table, .fields = "rooms monsters chests chest_value"},
    Call{.domain = "dungeons", .name = "set_layout", .summary = "Sets how many rooms the random floors built from now on have (2 to 16), the square they're placed in and their sizes; {} for the game's own.", .takes = "(request: {rooms: number?, area: number?, room_min: number?, room_max: number?})", .returns = "{rooms: number | \"native\", area: number, room_min: number, room_max: number, grid: number, room_limit: number}", .phase = Phase::Play, .permission = Permission::Write, .function = DungeonsSetLayout, .args = Args::Table, .fields = "rooms area room_min room_max"},
    Call{.domain = "save", .name = "slot_id", .summary = "The numbered save being played, 1 up (nil for a new game, or the autosave until saved to a numbered save), and the character it's of, 1 up (nil until a new game's first save).", .takes = "()", .returns = "{slot_id: number?, character: number?}", .phase = Phase::Any, .function = SaveSlotId},
    Call{.domain = "quests", .name = "get", .summary = "A quest by ID, or this pack's own: its stage, stages, status and numbers.", .takes = "(query: {id: string}?)", .returns = kQuestsGet, .phase = Phase::Play, .function = QuestsGet, .args = Args::OptionalTable, .fields = "id"},
    Call{.domain = "quests", .name = "start", .summary = "Moves this pack's quest on from its first stage, to its second or the stage given.", .takes = "(request: {id: string, stage: string?})", .returns = "{id: string, stage: string, status: \"registered\" | \"active\" | \"completed\", idempotent: boolean}", .phase = Phase::Free, .permission = Permission::Write, .function = QuestsStart, .args = Args::Table, .fields = "id stage"},
    Call{.domain = "quests", .name = "advance", .summary = "Adds 1 to 1,000,000,000 (1 if left out) to one of this pack's quest's numbers, then its rules apply.", .takes = "(request: {id: string, objective: string, amount: number?})", .returns = "{id: string, objective: string, progress: number, advanced: number, stage: string, status: \"registered\" | \"active\" | \"completed\"}", .phase = Phase::Free, .permission = Permission::Write, .function = QuestsAdvance, .args = Args::Table, .fields = "id objective amount"},
    Call{.domain = "audio", .name = "se_play", .summary = "Plays one of the game's sound effects by its table number, 0 to 2,799, at its own volume or one of 0 to 127.", .takes = "(request: {se: number, volume: number?})", .returns = "{se: number}", .permission = Permission::Write, .function = AudioSePlay, .args = Args::Table, .fields = "se volume"},
    Call{.domain = "ui", .name = "notify", .summary = "Shows the player a notice in the game's message window: a dungeon's at the bottom right, a town's at the bottom.", .takes = "(request: {message: (string | {key: string?, text: string?, args: {string | number}?}), duration_frames: number?})", .returns = "{queued: true, duration_frames: number}", .phase = Phase::Any, .permission = Permission::Write, .function = UiNotify, .args = Args::Table, .fields = "message duration_frames"},
    Call{.domain = "ui", .name = "choice_open", .summary = "Asks the player a question in the game's window, play held: the answer is game.ui.choice_made.", .takes = "(request: {id: string, title: (string | {key: string?, text: string?, args: {string | number}?}), subtitle: (string | {key: string?, text: string?, args: {string | number}?})?, options: {{title: (string | {key: string?, text: string?, args: {string | number}?}), subtitle: (string | {key: string?, text: string?, args: {string | number}?})?, lines: {string | {key: string?, text: string?, args: {string | number}?, tone: (\"good\" | \"bad\" | \"dim\" | \"gold\")?}}?}}, cancel: boolean?, cursor: number?, town: boolean?})", .returns = "{id: string}", .phase = Phase::Any, .permission = Permission::Write, .function = UiChoiceOpen, .args = Args::Table, .fields = "id title subtitle options cancel cursor town"},
    Call{.domain = "ui", .name = "choice_close", .summary = "Takes back this pack's question, waiting or open, with no game.ui.choice_made.", .takes = "()", .returns = "{closed: true}", .phase = Phase::Any, .permission = Permission::Write, .function = UiChoiceClose, .args = Args::None},
    Call{.domain = "ui", .name = "boss_card", .summary = "Shows a boss's card in a dungeon, as the game's boss captions are lettered: the kicker, the name and an epithet under it, play held while it shows.", .takes = "(request: {name: (string | {key: string?, text: string?, args: {string | number}?}), kicker: (string | {key: string?, text: string?, args: {string | number}?})?, epithet: (string | {key: string?, text: string?, args: {string | number}?})?, frames: number?})", .returns = "{frames: number}", .phase = Phase::Play, .permission = Permission::Write, .function = UiBossCard, .args = Args::Table, .fields = "name kicker epithet frames"},
    Call{.domain = "ui", .name = "hud_set", .summary = "Sets this pack's named values, which its HUD scenes show ({\"script_value\": \"pack:name\"}).", .takes = "(request: {values: {[string]: number | boolean | string | {key: string?, text: string?, args: {string | number}?}}})", .returns = "{set: number}", .phase = Phase::Any, .permission = Permission::Write, .function = UiHudSet, .args = Args::Table, .fields = "values"},
    Call{.domain = "input", .name = "bind", .summary = "Binds one of this pack's actions to 1 to 8 keys, mouse buttons or gamepad buttons, which the player may rebind on the Mods page.", .takes = "(request: {id: string, keys: {string}, context: string?, label: (string | {key: string?, text: string?, args: {string | number}?})?})", .returns = "{id: string, keys: {string}, context: string, player_chosen: boolean}", .phase = Phase::Any, .permission = Permission::Write, .function = InputBind, .args = Args::Table, .fields = "id keys context label"},
    Call{.domain = "input", .name = "unbind", .summary = "Removes one of this pack's actions.", .takes = "(request: {id: string})", .returns = "{id: string, removed: true}", .phase = Phase::Any, .permission = Permission::Write, .function = InputUnbind, .args = Args::Table, .fields = "id"},
    Call{.domain = "input", .name = "state", .summary = "Whether one of this pack's actions is held, in free play with its context active.", .takes = "(request: {id: string})", .returns = "{id: string, context: string, active: boolean, down: boolean}", .phase = Phase::Any, .permission = Permission::Read, .function = InputState, .args = Args::Table, .fields = "id"},
    Call{.domain = "input", .name = "consume", .summary = "Takes one press of one of this pack's actions.", .takes = "(request: {id: string})", .returns = "{id: string, context: string, active: boolean, pressed: boolean}", .phase = Phase::Any, .permission = Permission::Write, .function = InputConsume, .args = Args::Table, .fields = "id"},
    Call{.domain = "input", .name = "axis", .summary = "Reads a stick or trigger of a pad as the game sees it.", .takes = "(request: {axis: \"left_x\" | \"left_y\" | \"right_x\" | \"right_y\" | \"left_trigger\" | \"right_trigger\", pad: number?})", .returns = "{axis: string, pad: number, connected: boolean, value: number}", .phase = Phase::Any, .permission = Permission::Read, .function = InputAxis, .args = Args::Table, .fields = "axis pad"},
    Call{.domain = "input", .name = "context_push", .summary = "Pushes one of this pack's input contexts, making it the active one: only actions in it count.", .takes = "(request: {id: string})", .returns = "{id: string, token: string, active: string, depth: number}", .phase = Phase::Any, .permission = Permission::Write, .function = InputContextPush, .args = Args::Table, .fields = "id"},
    Call{.domain = "input", .name = "context_pop", .summary = "Pops one of this pack's input contexts by its token.", .takes = "(request: {token: string})", .returns = "{id: string, active: string, depth: number}", .phase = Phase::Any, .permission = Permission::Write, .function = InputContextPop, .args = Args::Table, .fields = "token"},
    Call{.domain = "input", .name = "context_get", .summary = "Reads the active input context and the stack, oldest first.", .takes = "()", .returns = "{active: string, depth: number, stack: {{id: string, token: string, owner: string}}}", .phase = Phase::Any, .permission = Permission::Read, .function = InputContextGet, .args = Args::None},
    Call{.domain = "render", .name = "bar_register", .summary = "Shows or changes one of this pack's bars on the HUD: under the status at the top left, or a boss bar at the bottom.", .takes = "(request: {id: string, label: (string | {key: string?, text: string?, args: {string | number}?}), current: number, max: number, boss: boolean?, color: {number}?, where: (\"town\" | \"dungeon\" | \"both\")?})", .returns = "{id: string, label: string, current: number, max: number, percent: number, status: \"registered\"}", .phase = Phase::Any, .permission = Permission::Write, .function = RenderBarRegister, .args = Args::Table, .fields = "id label current max boss color where"},
    Call{.domain = "render", .name = "bar_remove", .summary = "Takes one of this pack's bars off the HUD.", .takes = "(request: {id: string})", .returns = "{id: string, removed: true}", .phase = Phase::Any, .permission = Permission::Write, .function = RenderBarRemove, .args = Args::Table, .fields = "id"},
    Call{.domain = "render", .name = "layer_register", .summary = "Shows or changes one of this pack's lines of text on the HUD, under its bars at the top left.", .takes = "(request: {id: string, text: (string | {key: string?, text: string?, args: {string | number}?}), where: (\"town\" | \"dungeon\" | \"both\")?})", .returns = "{id: string, text: string, status: \"registered\"}", .phase = Phase::Any, .permission = Permission::Write, .function = RenderLayerRegister, .args = Args::Table, .fields = "id text where"},
    Call{.domain = "render", .name = "layer_remove", .summary = "Takes one of this pack's lines off the HUD.", .takes = "(request: {id: string})", .returns = "{id: string, removed: true}", .phase = Phase::Any, .permission = Permission::Write, .function = RenderLayerRemove, .args = Args::Table, .fields = "id"},
    Call{.domain = "weapons", .name = "get", .summary = "A weapon's starting stats, and every copy of it the party holds.", .takes = "(request: {id: string})", .returns = kWeapon, .phase = Phase::Any, .function = WeaponsGet, .args = Args::Table, .fields = "id"},
    Call{.domain = "weapons", .name = "give", .summary = "Gives a weapon to its owner, into their first empty slot, as a treasure box does, while they hold fewer than ten.", .takes = "(request: {id: string, character: string?})", .returns = "{id: string, character: string, slot: number, added: true}", .phase = Phase::Free, .permission = Permission::Write, .function = WeaponsGive, .args = Args::Table, .fields = "id character"},
    Call{.domain = "weapons", .name = "durability_set", .summary = "Sets a held weapon's durability, 1 to its most, fractions and all.", .takes = "(request: {id: string, durability: number, character: string?, slot: number?})", .returns = "{id: string, character: string, slot: number, previous: number, durability: number, max_durability: number}", .phase = Phase::Free, .permission = Permission::Write, .function = WeaponsDurabilitySet, .args = Args::Table, .fields = "id durability character slot"},
    Call{.domain = "weapons", .name = "abs_add", .summary = "Adds ABS to a held weapon (or takes it, with a negative amount), 0 to what its next level takes; it doesn't level up by itself.", .takes = "(request: {id: string, amount: number, character: string?, slot: number?})", .returns = "{id: string, character: string, slot: number, level: number, previous_abs: number, abs: number, abs_max: number, added: number, ready: boolean}", .phase = Phase::Free, .permission = Permission::Write, .function = WeaponsAbsAdd, .args = Args::Table, .fields = "id amount character slot"},
    Call{.domain = "weapons", .name = "stats_set", .summary = "Sets a held weapon's stats, most durability, elements and families, within retail's caps.", .takes = kWeaponStats, .returns = kWeaponStatsResult, .phase = Phase::Free, .permission = Permission::Write, .function = WeaponsStatsSet, .args = Args::Table, .fields = "id character slot attack endurance speed magic durability elements families"},
    Call{.domain = "enemies", .name = "list", .summary = "The floor's live monsters, each with its handle, place, species and state, and the reaction holding it.", .takes = "()", .returns = "{" DC_ENEMY "}", .phase = Phase::Any, .function = EnemiesList},
    Call{.domain = "enemies", .name = "get", .summary = "A live monster by its handle (an enemy event's enemy).", .takes = "(query: {enemy: number})", .returns = DC_ENEMY, .phase = Phase::Any, .function = EnemiesGet, .args = Args::Table, .fields = "enemy"},
    Call{.domain = "enemies", .name = "down", .summary = "Knocks a live monster down with its own fall and get-up, as its next tick starts; one that can't fall staggers.", .takes = "(request: {enemy: number})", .returns = DC_ASKED, .phase = Phase::Any, .permission = Permission::Write, .function = EnemiesDown, .args = Args::Table, .fields = "enemy"},
    Call{.domain = "enemies", .name = "stagger", .summary = "Staggers a live monster with its own hit reaction and a moment standing, as its next tick starts.", .takes = "(request: {enemy: number})", .returns = "{enemy: number, state: \"staggered\", reaction: \"stagger\", queued: true}", .phase = Phase::Any, .permission = Permission::Write, .function = EnemiesStagger, .args = Args::Table, .fields = "enemy"},
    Call{.domain = "enemies", .name = "play", .summary = "Downs or staggers a live monster with its own motions by name, in order, then gives it back to its script.", .takes = "(request: {enemy: number, name: string, steps: {{motion: string, loop_ticks: number?, speed: number?, end_frame: number?}}, state: (\"downed\" | \"staggered\")?, lock_on: string?})", .returns = DC_ASKED, .phase = Phase::Any, .permission = Permission::Write, .function = EnemiesPlay, .args = Args::Table, .fields = "enemy name steps state lock_on"},
    Call{.domain = "enemies", .name = "release", .summary = "Ends a held monster's reaction as its next tick starts, giving it back to its script; calls off one asked for and not yet begun.", .takes = "(request: {enemy: number})", .returns = "{enemy: number, queued: boolean}", .phase = Phase::Any, .permission = Permission::Write, .function = EnemiesRelease, .args = Args::Table, .fields = "enemy"},
    Call{.domain = "entities", .name = "query", .summary = "The floor's live monsters, by place: each one's handle (id), species, state, life, stats, drop and position.", .takes = "(filter: {type: \"monster\"?}?)", .returns = "{type: \"monster\", count: number, entities: {" DC_ENTITY "}}", .phase = Phase::Any, .function = EntitiesQuery, .args = Args::OptionalTable, .fields = "type"},
    Call{.domain = "entities", .name = "get", .summary = "A monster by its handle: alive, with its life, stats and position, or expired (defeated, or its floor left).", .takes = "(entity: number | {id: number})", .returns = DC_ENTITY_OR_GONE, .phase = Phase::Any, .function = EntitiesGet, .args = Args::Positional},
    Call{.domain = "entities", .name = "set_stats", .summary = "Sets a live monster's life (within its most), most life, defense, rewards or drop.", .takes = "(request: {entity: number | {id: number}, hp: number?, max_hp: number?, defense: number?, reward_exp: number?, reward_money: number?, drop_item: string?})", .returns = "{entity: number, changed: boolean, previous: " DC_ENTITY_STATS ", stats: " DC_ENTITY_STATS "}", .phase = Phase::Any, .permission = Permission::Write, .function = EntitiesSetStats, .args = Args::Table, .fields = "entity hp max_hp defense reward_exp reward_money drop_item"},
    Call{.domain = "entities", .name = "knockback", .summary = "Shoves a live monster along the ground at a speed (0.5 to 40 game units a tick) that slows to a stop, scaled by its species' knockback as a blow's.", .takes = "(request: {entity: number | {id: number}, direction: {x: number, z: number}, speed: number})", .returns = "{entity: number, speed: number}", .phase = Phase::Any, .permission = Permission::Write, .function = EntitiesKnockback, .args = Args::Table, .fields = "entity direction speed"},
    Call{.domain = "entities", .name = "tint", .summary = "Draws a live monster in a colour for up to 3600 ticks, each channel (0 to 255) multiplying the lights it's drawn in; 0 ticks ends it.", .takes = "(request: {entity: number | {id: number}, color: {r: number, g: number, b: number}, frames: number})", .returns = "{entity: number, color: {r: number, g: number, b: number}, frames: number}", .phase = Phase::Any, .permission = Permission::Write, .function = EntitiesTint, .args = Args::Table, .fields = "entity color frames"},
    Call{.domain = "entities", .name = "scale_set", .summary = "Draws a live monster at 0.5 to 3 times its own size, model and shadow, as the calling pack's until 1 gives it back.", .takes = "(request: {entity: number | {id: number}, scale: number})", .returns = "{entity: number, changed: boolean, previous_factor: number, scale: number, owner: string}", .phase = Phase::Any, .permission = Permission::Write, .function = EntitiesScaleSet, .args = Args::Table, .fields = "entity scale"},
    Call{.domain = "combat", .name = "damage", .summary = "Takes 1 to 1,000,000 life from a live monster as its next tick starts, a hit with no character: its number, flash and hit or death handlers as a blow's.", .takes = "(request: {entity: number | {id: number}, amount: number})", .returns = "{entity: number, amount: number, waiting: number, hp: number, queued: true}", .phase = Phase::Any, .permission = Permission::Write, .function = CombatDamage, .args = Args::Table, .fields = "entity amount"},
    Call{.domain = "combat", .name = "status_add", .summary = "Slows or stops a live monster for 1 to 32,767 ticks, as retail's statuses take, a timer only lengthened.", .takes = "(request: {entity: number | {id: number}, status: \"slow\" | \"stop\", duration_frames: number})", .returns = "{entity: number, status: \"slow\" | \"stop\", duration_frames: number, previous_frames: number, changed: boolean}", .phase = Phase::Any, .permission = Permission::Write, .function = CombatStatusAdd, .args = Args::Table, .fields = "entity status duration_frames"},
    Call{.domain = "effects", .name = "burst", .summary = "Plays one of the game's own effects once at a point on the dungeon floor, drawn only: a blast, healing sparkles, a blow's or a guard's hit marks or a bullet's hit.", .takes = "(request: {kind: \"explosion\" | \"heal\" | \"sparks\" | \"guard\" | \"impact\", position: {x: number, y: number, z: number}, scale: number?})", .returns = "{kind: string}", .phase = Phase::Any, .permission = Permission::Write, .function = EffectsBurst, .args = Args::Table, .fields = "kind position scale"},
    Call{.domain = "physics", .name = "query", .summary = "The live monsters whose position lies within a sphere, by place, with their handles and distances.", .takes = "(request: {shape: \"sphere\", center: {x: number, y: number, z: number}, radius: number})", .returns = "{shape: \"sphere\", center: {x: number, y: number, z: number}, radius: number, count: number, matches: {{entity: number, type: \"monster\", slot: number, position: {x: number, y: number, z: number}, distance: number}}}", .phase = Phase::Any, .function = PhysicsQuery, .args = Args::Table, .fields = "shape center radius"},
};

} // namespace

std::span<const Call> GameCalls() {
    return kCalls;
}

} // namespace dc::script
