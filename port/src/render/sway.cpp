#include "render/sway.hpp"

#include <cstdlib>
#include <string_view>

namespace dc::render::sway {

namespace {

std::optional<Shape> g_shape; // game thread

} // namespace

bool On() {
    static const bool allowed = [] {
        const char *value = std::getenv("DC_SWAY");
        return value == nullptr || std::string_view(value) != "0";
    }();
    return allowed;
}

Scope::Scope(const std::optional<Shape> &shape) : previous(g_shape) {
    g_shape = shape;
}

Scope::~Scope() {
    g_shape = previous;
}

std::optional<Shape> Wanted() {
    return On() ? g_shape : std::nullopt;
}

} // namespace dc::render::sway
