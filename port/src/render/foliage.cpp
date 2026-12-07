#include "render/foliage.hpp"

#include <cstdlib>
#include <string_view>

namespace dc::render::foliage {

namespace {

bool g_foliage = false; // game thread

} // namespace

bool On() {
    static const bool allowed = [] {
        const char *value = std::getenv("DC_FOLIAGE");
        return value == nullptr || std::string_view(value) != "0";
    }();
    return allowed;
}

Scope::Scope(bool foliage) : previous(g_foliage) {
    g_foliage = foliage;
}

Scope::~Scope() {
    g_foliage = previous;
}

bool Wanted() {
    return g_foliage && On();
}

} // namespace dc::render::foliage
