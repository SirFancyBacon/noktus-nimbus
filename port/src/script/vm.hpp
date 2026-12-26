#pragma once

/**
 * @file
 * The Luau virtual machine packs' scripts run in (roadmap/MOD_API_LUAU.md, slices L1 and L2): one state, sandboxed, its libraries and the main
 * globals read-only, each chunk run in a sandboxed thread of its own whose globals are its own. The script host (script/host.hpp) runs packs'
 * scripts on it within their budgets; Run is for a chunk the game trusts, with none.
 */

#include <cstddef>
#include <limits>
#include <optional>
#include <string>
#include <string_view>

struct lua_State;

namespace dc::script {

class Vm {
public:
    /** most_bytes: the most the VM may hold while its limit is armed (Arm). */
    explicit Vm(std::size_t most_bytes = std::numeric_limits<std::size_t>::max());
    ~Vm();
    Vm(const Vm &) = delete;
    Vm &operator=(const Vm &) = delete;

    /**
     * Compiles source, named chunk in its messages, and runs it to its end in a new sandboxed thread. Returns nothing when it ran, or
     * the message of the error that stopped it: a syntax error, or one raised as it ran, which names "<chunk>:<line>:" first unless the
     * script raised it without a position (error(message, 0)); an error that isn't text is "an error with no message". No time budget:
     * a pack's code runs through the host.
     */
    std::optional<std::string> Run(std::string_view chunk, std::string_view source);

    /**
     * Compiles source and leaves it on thread's stack as a function, or returns the message of what stopped it, with nothing pushed: a
     * syntax error, or the compiler or the loader out of memory. The VM compiles every source itself: bytecode is never loaded from outside
     * it, as Luau doesn't verify bytecode.
     */
    static std::optional<std::string> Load(lua_State *thread, std::string_view chunk, std::string_view source);

    /** While armed, an allocation that would take the VM past most_bytes fails: the script running sees an out-of-memory error. */
    void Arm(bool armed) { armed_ = armed; }

    [[nodiscard]] bool Armed() const { return armed_; }

    /** What the VM holds, in bytes. */
    [[nodiscard]] std::size_t Bytes() const { return bytes_; }

    [[nodiscard]] lua_State *State() const { return state_; }

private:
    static void *Allocate(void *vm, void *block, std::size_t old_size, std::size_t new_size);

    std::size_t most_;
    std::size_t bytes_ = 0;
    bool        armed_ = false;
    lua_State  *state_ = nullptr;
};

/** The message on top of thread's stack (an error's), or "an error with no message" where it isn't text. */
std::string ErrorText(lua_State *thread);

} // namespace dc::script
