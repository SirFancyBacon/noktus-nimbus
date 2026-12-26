#include "lua.h"
#include "luacode.h"
#include "lualib.h"

#include <cstdlib>
#include <format>
#include <memory>
#include <string>

#include "script/vm.hpp"

namespace dc::script {

Vm::Vm(std::size_t most_bytes) : most_(most_bytes), state_(lua_newstate(Allocate, this)) {
    luaL_openlibs(state_);
    // Every library table and the globals' own read-only from here; a thread made with luaL_sandboxthread writes to globals of its own.
    luaL_sandbox(state_);
}

Vm::~Vm() {
    lua_close(state_);
}

void *Vm::Allocate(void *vm, void *block, std::size_t old_size, std::size_t new_size) {
    auto *self = static_cast<Vm *>(vm);
    if (new_size == 0) {
        std::free(block);
        self->bytes_ -= old_size;
        return nullptr;
    }
    // Only growth is refused: a block shrinking or freed always succeeds, as the collector relies on.
    if (self->armed_ && new_size > old_size && self->bytes_ - old_size + new_size > self->most_) {
        return nullptr;
    }
    void *grown = std::realloc(block, new_size);
    if (grown != nullptr) {
        self->bytes_ = self->bytes_ - old_size + new_size;
    }
    return grown;
}

std::string ErrorText(lua_State *thread) {
    const char *message = lua_tostring(thread, -1);
    return message != nullptr ? message : "an error with no message";
}

std::optional<std::string> Vm::Load(lua_State *thread, std::string_view chunk, std::string_view source) {
    // An editor's byte order mark, which Luau's lexer doesn't skip.
    if (source.starts_with("\xEF\xBB\xBF")) {
        source.remove_prefix(3);
    }
    std::size_t bytecode_size = 0;
    // luau_compile answers bytecode for source that doesn't compile too, which luau_load refuses with the message; null only when the
    // compiler itself ran out of memory.
    const std::unique_ptr<char, decltype(&std::free)> bytecode(luau_compile(source.data(), source.size(), nullptr, &bytecode_size), &std::free);
    if (bytecode == nullptr) {
        return std::format("{}: the compiler ran out of memory", chunk);
    }
    const std::string name = std::format("={}", chunk);
    // luau_load runs protected itself: running out of memory is returned as an error too ("not enough memory"), never thrown.
    if (luau_load(thread, name.c_str(), bytecode.get(), bytecode_size, 0) != 0) {
        std::string error = ErrorText(thread);
        lua_pop(thread, 1);
        return error.starts_with(chunk) ? error : std::format("{}: {}", chunk, error);
    }
    return std::nullopt;
}

std::optional<std::string> Vm::Run(std::string_view chunk, std::string_view source) {
    lua_State *thread = lua_newthread(state_);
    luaL_sandboxthread(thread);
    std::optional<std::string> error = Load(thread, chunk, source);
    if (!error && lua_pcall(thread, 0, 0, 0) != LUA_OK) {
        error = ErrorText(thread);
    }
    // The thread was left on the main state's stack by lua_newthread; popped, it's collected with what it held.
    lua_pop(state_, 1);
    return error;
}

} // namespace dc::script
