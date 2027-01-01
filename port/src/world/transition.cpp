#include "world/transition.hpp"

#include <utility>

namespace dc::world {

namespace {

std::optional<int> g_asked;

} // namespace

int TransitionMap(bool dungeon, int number) {
    if (!dungeon) {
        return number >= 0 && number < 5 ? number : -1;
    }
    if (number == 6) {
        return 60;
    }
    return number >= 0 && number < 6 ? 200 + number : -1;
}

void AskTransition(int map) {
    g_asked = map;
}

std::optional<int> TakeAskedTransition() {
    return std::exchange(g_asked, std::nullopt);
}

void ForgetTransition() {
    g_asked.reset();
}

} // namespace dc::world
