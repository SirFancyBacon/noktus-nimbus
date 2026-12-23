#include "lua.h"
#include "luacode.h"
#include "lualib.h"
#include "script/vm.hpp"

#include <cstdlib>
#include <format>
#include <memory>
#include <string>

namespace dc::script {

Vm::Vm() : state_(luaL_newstate()) {
    luaL_openlibs(state_);
    // Every library table and the globals' own read-only from here; a thread made with luaL_sandboxthread writes to globals of its own.
    luaL_sandbox(state_);
}

Vm::~Vm() {
    lua_close(state_);
}

std::optional<std::string> Vm::Run(std::string_view chunk, std::string_view source) {
    lua_State *thread = lua_newthread(state_);
    luaL_sandboxthread(thread);
    std::size_t bytecode_size = 0;
    // luau_compile always answers bytecode: for source that doesn't compile, bytecode that luau_load refuses with the message.
    const std::unique_ptr<char, decltype(&std::free)> bytecode(luau_compile(source.data(), source.size(), nullptr, &bytecode_size), &std::free);
    const std::string                                 name = std::format("={}", chunk);
    std::optional<std::string>                        error;
    if (luau_load(thread, name.c_str(), bytecode.get(), bytecode_size, 0) != 0 || lua_pcall(thread, 0, 0, 0) != LUA_OK) {
        const char *message = lua_tostring(thread, -1);
        error = message != nullptr ? message : "an error with no message";
    }
    // The thread was left on the main state's stack by lua_newthread; popped, it's collected with what it held.
    lua_pop(state_, 1);
    return error;
}

} // namespace dc::script
