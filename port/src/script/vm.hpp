#pragma once

/**
 * @file
 * The Luau virtual machine packs' scripts will run in (roadmap/MOD_API_LUAU.md, slice L1): one state, sandboxed, its libraries read-only,
 * each chunk run in a sandboxed thread of its own whose globals are its own. The host's events, calls, budget and packs' scripts build on
 * it (slice L2); nothing in the game runs a script yet.
 */

#include <optional>
#include <string>
#include <string_view>

struct lua_State;

namespace dc::script {

class Vm {
public:
    Vm();
    ~Vm();
    Vm(const Vm &) = delete;
    Vm &operator=(const Vm &) = delete;

    /**
     * Compiles source, named chunk in its messages, and runs it to its end in a new sandboxed thread. Returns nothing when it ran, or
     * the message of the error that stopped it: a syntax error, or one raised as it ran, which names "<chunk>:<line>:" first unless the
     * script raised it without a position (error(message, 0)); an error that isn't text is "an error with no message". The VM compiles
     * every source itself: bytecode is never loaded from outside it, as Luau doesn't verify bytecode. No time or memory budget yet (the
     * host's, slice L2): never hand it a pack's code before then.
     */
    std::optional<std::string> Run(std::string_view chunk, std::string_view source);

    [[nodiscard]] lua_State *State() const { return state_; }

private:
    lua_State *state_ = nullptr;
};

} // namespace dc::script
