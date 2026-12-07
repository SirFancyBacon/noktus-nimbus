#include "combat/trace.hpp"

#include <cstdlib>
#include <print>
#include <string_view>

namespace dc::combat::trace {

bool On() {
    static const bool on = [] {
        const char *value = std::getenv("DC_COMBAT_TRACE");
        return value != nullptr && std::string_view(value) == "1";
    }();
    return on;
}

void Say(std::string_view line) {
    std::println(stderr, "combat: {}", line);
}

} // namespace dc::combat::trace
