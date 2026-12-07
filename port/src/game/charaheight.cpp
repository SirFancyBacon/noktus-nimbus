#include "charaheight.hpp"

#include <array>

#include "combat/actions.hpp"

namespace dc::game {

namespace {

// Retail's, which the game's own document holds too.
constexpr std::array<float, 6> kHeights = {16.0f, 14.0f, 16.0f, 16.0f, 18.0f, 15.0f};

} // namespace

float CharaHeight(CUserStatus *status) {
    if (const auto body = combat::BodyOf(static_cast<combat::Character>(status->cur_chara))) {
        return body->height;
    }
    return kHeights[static_cast<std::size_t>(status->cur_chara)];
}

float CharaRadius(CUserStatus *status) {
    const auto body = combat::BodyOf(static_cast<combat::Character>(status->cur_chara));
    return body ? body->radius : 0.0f;
}

} // namespace dc::game
