#include "world/bending.hpp"

#include <array>

#include "character.hpp"
#include "collisiondata.hpp"
#include "dun/gameloop.hpp"
#include "editloop.hpp"
#include "main.hpp"
#include "monstorunit.hpp"
#include "npcharacter.hpp"
#include "render/noktus_host.hpp"

namespace dc::world::bending {

namespace {

// In the game's units, ten to a metre: a person's body from the feet up, and a monster's (the combat framework's own bodies are only spheres at
// the hit's height; the grass wants the feet).
constexpr float kPersonRadius = 3.0f;
constexpr float kPersonHeight = 12.0f;
constexpr float kMonsterRadius = 5.0f;
constexpr float kMonsterHeight = 12.0f;
constexpr float kSwingStrength = 0.8f;

void Body(game::CCharacter &chara, float radius, float height) {
    float place[4] = {};
    chara.GetPosition(place);
    render::NoktusAddPush({place[0], place[1], place[2]}, {place[0], place[1] + height, place[2]}, radius, 1.0f);
}

} // namespace

void Publish() {
    if (game::mode == game::GAME_MODE_EDIT && game::NowEditMap >= 0) {
        if (game::Chara != nullptr) {
            Body(*game::Chara, kPersonRadius, kPersonHeight);
        }
        for (game::CNPCharacter &villager : game::EdVillager) {
            if (villager.initialized != 0 && villager.draw_enabled != 0) {
                Body(villager, kPersonRadius, kPersonHeight);
            }
        }
        return;
    }
    if (game::mode != game::GAME_MODE_DUNGEON) {
        return;
    }
    Body(game::CharaMain, kPersonRadius, kPersonHeight);
    if (game::NowMonstorUnit != nullptr) {
        for (int i = 0; i < 16; i++) {
            if (game::NowMonstorUnit->monster[i].state == 2) {
                Body(game::NowMonstorUnit->chara[i][0], kMonsterRadius, kMonsterHeight);
            }
        }
    }
    // Every hit that's live: a sword's swing, a claw, a shot, as the combat framework sweeps it (a capsule, or a sphere).
    if (game::NowColData != nullptr) {
        for (int i = 0; i < 96; i++) {
            const game::COLLISION_HIT &hit = game::NowColData->hit[i];
            if (game::NowColData->active[i] == 0 || hit.life <= 0 || hit.radius <= 0.0f) {
                continue;
            }
            const float *end = hit.capsule != 0 ? hit.end : hit.pos;
            render::NoktusAddPush({hit.pos[0], hit.pos[1], hit.pos[2]}, {end[0], end[1], end[2]}, hit.radius, kSwingStrength);
        }
    }
}

} // namespace dc::world::bending
