#include "lua.h"
#include "lualib.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <map>
#include <print>
#include <string>
#include <vector>

#include "script/state.hpp"

namespace dc::script {

namespace {

using Json = nlohmann::json;

constexpr std::uint32_t kChunkVersion = 1;
// How deep a saved table may nest: deeper (or one holding itself) is refused rather than followed.
constexpr int         kMostDepth = 32;
constexpr std::size_t kMostKey = 128;

// A pack's store: its migration version, its values, and roughly what they take as JSON (each key and its value's text).
struct Store {
    std::int64_t version = 0;
    Json         values = Json::object();
    std::size_t  bytes = 0;
};

std::map<std::string, Store, std::less<>> &Stores() {
    static std::map<std::string, Store, std::less<>> stores;
    return stores;
}

// Whether the stores are a save's being played: from a save's load or a new game (even on the title, where a load's events arrive) until
// the title begins again.
bool g_open = false;

std::string Text(const Json &value) {
    return value.dump(-1, ' ', false, Json::error_handler_t::replace);
}

std::size_t EntryBytes(std::string_view key, const Json &value) {
    return key.size() + Text(value).size();
}

void Recount(Store &store) {
    store.bytes = 0;
    for (const auto &[key, value] : store.values.items()) {
        store.bytes += EntryBytes(key, value);
    }
}

// A value past what a store may hold, found as it's turned into JSON: the call fails ("failed") rather than raising an error.
struct TooBig {};

// Whether text is UTF-8 as JSON holds it (RFC 3629: no overlong forms, no surrogates, nothing past U+10FFFF): anything else would come
// back changed after a save and a load.
bool Utf8(std::string_view text) {
    for (std::size_t i = 0; i < text.size();) {
        const auto lead = static_cast<unsigned char>(text[i]);
        if (lead < 0x80) {
            i++;
            continue;
        }
        const std::size_t length = lead >= 0xC2 && lead <= 0xDF ? 2 : lead >= 0xE0 && lead <= 0xEF ? 3
                                                                  : lead >= 0xF0 && lead <= 0xF4   ? 4
                                                                                                   : 0;
        if (length == 0 || i + length > text.size()) {
            return false;
        }
        const auto second = static_cast<unsigned char>(text[i + 1]);
        // The second byte's range narrows after E0 (overlong), ED (surrogates), F0 (overlong) and F4 (past U+10FFFF).
        const unsigned char low = lead == 0xE0 ? 0xA0 : lead == 0xF0 ? 0x90
                                                                     : 0x80;
        const unsigned char high = lead == 0xED ? 0x9F : lead == 0xF4 ? 0x8F
                                                                      : 0xBF;
        if (second < low || second > high) {
            return false;
        }
        for (std::size_t k = 2; k < length; k++) {
            if ((static_cast<unsigned char>(text[i + k]) & 0xC0) != 0x80) {
                return false;
            }
        }
        i += length;
    }
    return true;
}

// A string the script gives, UTF-8, counted against budget (and a key's quotes).
std::string Text(lua_State *thread, int index, std::size_t &budget, const char *what) {
    std::size_t length = 0;
    const char *text = lua_tolstring(thread, index, &length);
    if (length + 2 > budget) {
        throw TooBig{};
    }
    budget -= length + 2;
    std::string kept(text, length);
    if (!Utf8(kept)) {
        luaL_error(thread, "%s kept is UTF-8 text", what);
    }
    return kept;
}

/**
 * A Lua value as JSON: nil (null), true or false, a finite number, a UTF-8 string, or a table that is a list (its keys 1 to n, nothing
 * else) or has string keys only, at most kMostDepth deep. Raises the reason for anything else; throws TooBig as soon as what it has taken
 * passes budget (each string's bytes, a few for each value), so a huge value, or one sharing a table many times over, stops at once.
 */
Json ToJson(lua_State *thread, int index, int depth, std::size_t &budget) {
    index = lua_absindex(thread, index);
    constexpr std::size_t kNode = 4; // a value's own share of its text: its separator, a number's digits counted roughly
    if (kNode > budget) {
        throw TooBig{};
    }
    budget -= kNode;
    switch (lua_type(thread, index)) {
        case LUA_TNIL:
            return nullptr;
        case LUA_TBOOLEAN:
            return lua_toboolean(thread, index) != 0;
        case LUA_TNUMBER: {
            const double number = lua_tonumber(thread, index);
            if (!std::isfinite(number)) {
                luaL_error(thread, "a value kept is a finite number, not %s", std::isnan(number) ? "NaN" : "infinity");
            }
            return number;
        }
        case LUA_TSTRING:
            return Text(thread, index, budget, "a string");
        case LUA_TTABLE:
            break;
        default:
            luaL_error(thread, "a value kept is nil, true or false, a number, a string or a table, not a %s", luaL_typename(thread, index));
    }
    if (depth >= kMostDepth) {
        luaL_error(thread, "a table kept nests at most %d deep (or holds itself)", kMostDepth);
    }
    // A list: every key one of 1 to its length (lua_objlen, raw), and as many keys as that, so no hole. Otherwise every key a string.
    const std::size_t length = lua_objlen(thread, index);
    bool              list = length > 0;
    bool              strings = true;
    std::size_t       count = 0;
    lua_pushnil(thread);
    while (lua_next(thread, index) != 0) {
        lua_pop(thread, 1);
        count++;
        if (lua_type(thread, -1) == LUA_TNUMBER) {
            const double key = lua_tonumber(thread, -1);
            list = list && key == std::floor(key) && key >= 1.0 && key <= static_cast<double>(length);
            strings = false;
        } else {
            list = false;
            strings = strings && lua_type(thread, -1) == LUA_TSTRING;
        }
    }
    if (list && count == length) {
        Json values = Json::array();
        for (std::size_t i = 1; i <= length; i++) {
            lua_rawgeti(thread, index, static_cast<int>(i));
            values.push_back(ToJson(thread, -1, depth + 1, budget));
            lua_pop(thread, 1);
        }
        return values;
    }
    if (!strings) {
        luaL_error(thread, "a table kept is a list (keys 1 to n, nothing else) or has string keys only");
    }
    Json object = Json::object();
    lua_pushnil(thread);
    while (lua_next(thread, index) != 0) {
        std::string key = Text(thread, -2, budget, "a key");
        object[std::move(key)] = ToJson(thread, -1, depth + 1, budget);
        lua_pop(thread, 1);
    }
    return object;
}

// A kept value pushed as Lua. A save's data is the game's own, but one edited by hand may nest deeper than a script could keep: past that,
// nil.
void PushJson(lua_State *thread, const Json &value, int depth = 0) {
    if (value.is_null() || depth > kMostDepth) {
        lua_pushnil(thread);
    } else if (value.is_boolean()) {
        lua_pushboolean(thread, value.get<bool>() ? 1 : 0);
    } else if (value.is_number()) {
        lua_pushnumber(thread, value.get<double>());
    } else if (value.is_string()) {
        const std::string &text = value.get_ref<const std::string &>();
        lua_pushlstring(thread, text.data(), text.size());
    } else if (value.is_array()) {
        lua_createtable(thread, static_cast<int>(value.size()), 0);
        for (std::size_t i = 0; i < value.size(); i++) {
            PushJson(thread, value[i], depth + 1);
            lua_rawseti(thread, -2, static_cast<int>(i + 1));
        }
    } else {
        lua_createtable(thread, 0, static_cast<int>(value.size()));
        for (const auto &[key, member] : value.items()) {
            lua_pushlstring(thread, key.data(), key.size()); // the whole key: one with a zero byte in it too
            PushJson(thread, member, depth + 1);
            lua_rawset(thread, -3);
        }
    }
}

// The key a call is given (1 to kMostKey bytes), or nothing (said in message).
std::optional<std::string> Key(lua_State *thread, int index, const char *call, std::string &message) {
    std::size_t length = 0;
    const char *key = lua_type(thread, index) == LUA_TSTRING ? lua_tolstring(thread, index, &length) : nullptr;
    if (key == nullptr || length == 0 || length > kMostKey || !Utf8(std::string_view(key, length))) {
        message = std::format("{} takes a key of 1 to {} bytes of UTF-8 text", call, kMostKey);
        return std::nullopt;
    }
    return std::string(key, length);
}

// The calling pack's store: made where it has none. Null with no save being played, or no pack's script running (never, as the host calls
// only from a pack's script); message says which.
Store *CallerStore(lua_State *thread, const char *call, std::string &message) {
    const std::string_view pack = CallingPack(thread);
    if (!g_open) {
        message = std::format("{} needs a save being played: not on the title, nor as the game starts", call);
        return nullptr;
    }
    if (pack.empty()) {
        message = std::format("{}: no pack's script is running", call);
        return nullptr;
    }
    return &Stores()[std::string(pack)];
}

int SaveGet(lua_State *thread) {
    std::string                      message;
    const std::optional<std::string> key = Key(thread, 1, "game.save.get", message);
    if (!key) {
        return Fail(thread, message, "invalid_argument");
    }
    // With no save being played there's nothing kept.
    const auto  store = Stores().find(CallingPack(thread));
    const Json *value = nullptr;
    if (g_open && store != Stores().end()) {
        const auto found = store->second.values.find(*key);
        value = found != store->second.values.end() ? &*found : nullptr;
    }
    if (value == nullptr) {
        lua_pushnil(thread);
    } else {
        PushJson(thread, *value);
    }
    return 1;
}

int SaveSet(lua_State *thread) {
    std::string                      message;
    const std::optional<std::string> key = Key(thread, 1, "game.save.set", message);
    if (!key || lua_gettop(thread) != 2) {
        return Fail(thread, key ? std::string("game.save.set takes a key and a value (nil takes the key away)") : message, "invalid_argument");
    }
    Store *store = CallerStore(thread, "game.save.set", message);
    if (store == nullptr) {
        return Fail(thread, message, "phase_violation");
    }
    const auto        old = store->values.find(*key);
    const std::size_t before = old != store->values.end() ? EntryBytes(*key, *old) : 0;
    // Taking a key away only ever shrinks the store.
    if (lua_isnil(thread, 2)) {
        if (old != store->values.end()) {
            store->values.erase(old);
            store->bytes -= before;
        }
        lua_pushboolean(thread, 1);
        return 1;
    }
    const std::string full = std::format("game.save.set: the pack's store would hold more than its {} KiB", kMostStateBytes / 1024);
    // What the value may take: the store's room, the key and what this key holds now aside. A save edited by hand may hold more already.
    if (store->bytes - before > kMostStateBytes) {
        return Fail(thread, full, "failed");
    }
    std::size_t budget = kMostStateBytes - (store->bytes - before);
    if (key->size() > budget) {
        return Fail(thread, full, "failed");
    }
    budget -= key->size();
    Json value;
    try {
        value = ToJson(thread, 2, 0, budget);
    } catch (const TooBig &) {
        return Fail(thread, full, "failed");
    }
    const std::size_t after = EntryBytes(*key, value);
    if (store->bytes - before + after > kMostStateBytes) {
        return Fail(thread, full, "failed");
    }
    store->values[*key] = std::move(value);
    store->bytes = store->bytes - before + after;
    lua_pushboolean(thread, 1);
    return 1;
}

int SaveVersion(lua_State *thread) {
    const auto store = Stores().find(CallingPack(thread));
    lua_pushnumber(thread, g_open && store != Stores().end() ? static_cast<double>(store->second.version) : 0.0);
    return 1;
}

// A migration's delete: nothing, or a list of keys (1 to n, each a key). Raw reads: no script code runs inside the call.
std::optional<std::vector<std::string>> DeleteList(lua_State *thread, int index, std::string &message) {
    std::vector<std::string> keys;
    if (lua_isnil(thread, index)) {
        return keys;
    }
    const std::size_t length = lua_istable(thread, index) ? lua_objlen(thread, index) : 0;
    std::size_t       count = 0;
    if (lua_istable(thread, index)) {
        lua_pushnil(thread);
        while (lua_next(thread, index) != 0) {
            lua_pop(thread, 1);
            count++;
        }
    }
    if (!lua_istable(thread, index) || count != length) {
        message = "game.save.migrate: delete is a list of keys";
        return std::nullopt;
    }
    for (std::size_t i = 1; i <= length; i++) {
        lua_rawgeti(thread, index, static_cast<int>(i));
        const std::optional<std::string> key = Key(thread, -1, "game.save.migrate's delete", message);
        lua_pop(thread, 1);
        if (!key) {
            return std::nullopt;
        }
        keys.push_back(*key);
    }
    return keys;
}

int SaveMigrate(lua_State *thread) {
    std::string message;
    Store      *store = CallerStore(thread, "game.save.migrate", message);
    if (store == nullptr) {
        return Fail(thread, message, "phase_violation");
    }
    lua_rawgetfield(thread, 1, "from_version");
    lua_rawgetfield(thread, 1, "to_version");
    const bool   numbers = lua_type(thread, -2) == LUA_TNUMBER && lua_type(thread, -1) == LUA_TNUMBER;
    const double from = lua_tonumber(thread, -2);
    const double to = lua_tonumber(thread, -1);
    lua_pop(thread, 2);
    if (!numbers || from != std::floor(from) || from < 0 || from > 2147483646.0 || to != from + 1) {
        return Fail(thread, "game.save.migrate takes from_version (0 up) and to_version, one more", "invalid_argument");
    }
    lua_rawgetfield(thread, 1, "delete");
    lua_rawgetfield(thread, 1, "set");
    const int                                     deletes = lua_absindex(thread, -2);
    const int                                     sets = lua_absindex(thread, -1);
    const std::optional<std::vector<std::string>> doomed = DeleteList(thread, deletes, message);
    if (!doomed) {
        return Fail(thread, message, "invalid_argument");
    }
    if (!lua_isnil(thread, sets) && !lua_istable(thread, sets)) {
        return Fail(thread, "game.save.migrate: set is a table of keys and values", "invalid_argument");
    }
    const auto version = static_cast<std::int64_t>(to);
    if (store->version >= version) {
        lua_createtable(thread, 0, 2);
        lua_pushboolean(thread, 0);
        lua_setfield(thread, -2, "migrated");
        lua_pushnumber(thread, static_cast<double>(store->version));
        lua_setfield(thread, -2, "version");
        return 1;
    }
    if (store->version != static_cast<std::int64_t>(from)) {
        return Fail(thread, std::format("game.save.migrate: the store is at version {}, not {}", store->version, static_cast<std::int64_t>(from)), "failed");
    }
    // The changes made on a copy, kept only if all of them can be.
    Json values = store->values;
    for (const std::string &key : *doomed) {
        values.erase(key);
    }
    std::size_t budget = kMostStateBytes;
    if (lua_istable(thread, sets)) {
        lua_pushnil(thread);
        while (lua_next(thread, sets) != 0) {
            const std::optional<std::string> key = Key(thread, -2, "game.save.migrate's set", message);
            if (!key || std::ranges::contains(*doomed, *key)) {
                return Fail(thread, key ? std::format("game.save.migrate: {} is both set and deleted", *key) : message, "invalid_argument");
            }
            try {
                values[*key] = ToJson(thread, -1, 0, budget);
            } catch (const TooBig &) {
                return Fail(thread, std::format("game.save.migrate: the pack's store would hold more than its {} KiB", kMostStateBytes / 1024), "failed");
            }
            lua_pop(thread, 1);
        }
    }
    Store changed{.version = version, .values = std::move(values)};
    Recount(changed);
    if (changed.bytes > kMostStateBytes) {
        return Fail(thread, std::format("game.save.migrate: the pack's store would hold more than its {} KiB", kMostStateBytes / 1024), "failed");
    }
    *store = std::move(changed);
    lua_createtable(thread, 0, 2);
    lua_pushboolean(thread, 1);
    lua_setfield(thread, -2, "migrated");
    lua_pushnumber(thread, static_cast<double>(store->version));
    lua_setfield(thread, -2, "version");
    return 1;
}

const std::array kCalls = {
    Call{.domain = "save", .name = "get", .summary = "A value the pack kept in the save under a key, or nil.", .takes = "(key: string)", .returns = "any", .phase = Phase::Any, .function = SaveGet, .args = Args::Positional},
    Call{.domain = "save", .name = "set", .summary = "Keeps a value (nil, true or false, a number, a string, a table) under a key, in the save; nil takes it away.", .takes = "(key: string, value: any)", .returns = "true", .phase = Phase::Save, .permission = Permission::Write, .function = SaveSet, .args = Args::Positional},
    Call{.domain = "save", .name = "version", .summary = "The pack's store's version, which game.save.migrate moves on; 0 at first.", .takes = "()", .returns = "number", .phase = Phase::Any, .function = SaveVersion},
    Call{.domain = "save", .name = "migrate", .summary = "Moves the store one version on: keys taken away, then set, all or none.", .takes = "(request: {from_version: number, to_version: number, set: {[string]: any}?, delete: {string}?})", .returns = "{migrated: boolean, version: number}", .phase = Phase::Save, .permission = Permission::Write, .function = SaveMigrate, .args = Args::Table, .fields = "from_version to_version set delete"},
};

} // namespace

std::span<const Call> StateCalls() {
    return kCalls;
}

std::optional<save::ExtensionChunk> SaveStateChunk() {
    Json stores = Json::object();
    for (const auto &[pack, store] : Stores()) {
        if (store.version != 0 || !store.values.empty()) {
            stores[pack] = {
                {"version", store.version},
                {"values",  store.values },
            };
        }
    }
    if (stores.empty()) {
        return std::nullopt;
    }
    const std::string text = Text(stores);
    return save::ExtensionChunk{
        .tag = {'S', 'C', 'P', 'T'},
        .version = kChunkVersion,
        .payload = std::vector<std::uint8_t>(text.begin(), text.end())
    };
}

void LoadStateChunk(const save::ExtensionChunk *chunk) {
    Stores().clear();
    g_open = true;
    if (chunk == nullptr) {
        return;
    }
    const Json stores = chunk->version == kChunkVersion ? Json::parse(chunk->payload.begin(), chunk->payload.end(), nullptr, false) : Json();
    if (!stores.is_object()) {
        std::println(stderr, "luau: the save's script state can't be read (version {}); every pack's store starts empty", chunk->version);
        return;
    }
    for (const auto &[pack, kept] : stores.items()) {
        const auto version = kept.is_object() ? kept.find("version") : kept.end();
        if (!kept.is_object() || !kept.contains("values") || !kept["values"].is_object() || version == kept.end() || !version->is_number_integer() ||
            version->get<std::int64_t>() < 0 || version->get<std::int64_t>() > 2147483647) {
            std::println(stderr, "luau: the save's store of {} can't be read; it starts empty", pack);
            continue;
        }
        Store store{.version = version->get<std::int64_t>(), .values = kept["values"]};
        // A key no call could name (a save edited by hand) could never be taken away: left out.
        for (auto entry = store.values.begin(); entry != store.values.end();) {
            if (entry.key().empty() || entry.key().size() > kMostKey || !Utf8(entry.key())) {
                std::println(stderr, "luau: the save's store of {} holds a key no script can name; it's left out", pack);
                entry = store.values.erase(entry);
            } else {
                ++entry;
            }
        }
        Recount(store);
        Stores()[pack] = std::move(store);
    }
}

void CloseStores() {
    Stores().clear();
    g_open = false;
}

void RegisterSaveChunk() {
    save::ExtensionRegister("SCPT", [](game::CSaveData &) { return SaveStateChunk(); }, LoadStateChunk);
}

} // namespace dc::script
