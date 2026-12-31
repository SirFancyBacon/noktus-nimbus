#include "action_events.hpp"

#include <libvu0.h>

#include <algorithm>
#include <format>
#include <optional>
#include <print>
#include <set>
#include <utility>
#include <string>
#include <string_view>

#include "btactstatus.hpp"
#include "btitem.hpp"
#include "btmisc.hpp"
#include "character.hpp"
#include "collisiondata.hpp"
#include "combat/trace.hpp"
#include "dun/gameloop.hpp"
#include "combat/hits.hpp"
#include "frame.hpp"
#include "framevu1.hpp"
#include "item/host.hpp"
#include "itemdata.hpp"
#include "motionmodel.hpp"
#include "shot_effect.hpp"
#include "shot_freefuncs.hpp"
#include "snd.hpp"
#include "weaponeffect.hpp"

namespace dc::game {

namespace {

// Tags the hit just set on NowColData with the held weapon's stats, its owner and attack kind.
void basic_damage(int kind, int owner) {
    auto &hit = NowColData->hit[NowColData->now_hit];

    hit.vs_monster = NowWeaponHave->vs_monster;
    hit.weapon_flags = NowWeaponHave->flags;
    hit.flags = GetWeaponElementAttr(NowWeaponHave->best_elem);
    hit.owner = owner;
    hit.attack_no = kind;
    if (combat::trace::On()) {
        combat::trace::Say(std::format("hit's owner {} attack {} flags {} weapon flags {}", owner, kind, hit.flags, hit.weapon_flags));
    }
}

// The named frame of `frame`'s model, or none: said once a name, as a pack's document may name one the model hasn't (a typo, or a custom
// model without it).
CFrame *Point(CFrame *frame, const std::string &name, combat::Character character, const char *whose) {
    std::string search = name;
    CFrame     *found = frame == nullptr ? nullptr : frame->SearchFrame(search.data());
    if (found == nullptr) {
        static std::set<std::string> said;
        if (said.insert(std::format("{} {}", whose, name)).second) {
            std::println(stderr, "combat: {}'s action names a point the {} hasn't: {}", combat::CharacterName(character), whose, name);
        }
    }
    return found;
}

// An event's hits as combat::hits::FromEvent describes them, their poise scaled by the character's weapon (docs/ITEM_FRAMEWORK.md,
// "Weapons in combat").
combat::hits::Hit Described(combat::Character character, bool aimed, const combat::Event &event, std::string_view point) {
    combat::hits::Hit hit = combat::hits::FromEvent(character, aimed, event, point);
    hit.poise *= item::ScalesOf(HeldWeaponNo(static_cast<int>(character))).poise;
    return hit;
}

void Attack(const combat::Event &event, combat::Character character, bool aimed, int &damage) {
    if (event.damage != 1.0f) {
        // As retail's float product; held below an int's top, however many scales a pack's events chain in a tick.
        damage = static_cast<int>(std::min(static_cast<float>(damage) * event.damage, 2147483520.0f));
    }
    sceVu0FVECTOR chara_pos;
    sceVu0CopyVector(chara_pos, CharaMain.pos);
    for (const std::string &point : event.points) {
        CFrame *frame = Point(NowWeapon->frame, point, character, "held weapon");
        if (frame == nullptr) {
            continue;
        }
        sceVu0FVECTOR hit_pos;
        sceVu0FVECTOR origin = {};
        frame->GetWorldPosition(hit_pos, origin);
        // Described where made: a record the game couldn't make (-1) isn't, though retail's tagging carries on, as it did.
        const int hit = NowColData->Set(hit_pos, damage, 1, event.radius, 0.0f, 2, 2, 0, 0);
        basic_damage(event.attack, static_cast<int>(character));
        combat::hits::Describe(hit, Described(character, aimed, event, point));
        if (event.knockback) {
            NowColData->SetKickBack(chara_pos, event.knockback->speed, event.knockback->decay, 2);
        }
    }
    // One record a capsule, as a sphere: a record lands once, so a capsule takes one monster a tick, as retail's sphere did. A model
    // with only one of its ends (a pack's weapon) hits with a sphere there.
    for (const auto &[first, second] : event.capsules) {
        CFrame *from = Point(NowWeapon->frame, first, character, "held weapon");
        CFrame *to = Point(NowWeapon->frame, second, character, "held weapon");
        if (from == nullptr) {
            std::swap(from, to);
        }
        if (from == nullptr) {
            continue;
        }
        sceVu0FVECTOR hit_pos;
        sceVu0FVECTOR origin = {};
        from->GetWorldPosition(hit_pos, origin);
        const int hit = NowColData->Set(hit_pos, damage, 1, event.radius, 0.0f, 2, 2, 0, 0);
        if (hit < 0) {
            continue;
        }
        if (to != nullptr) {
            sceVu0FVECTOR end_pos;
            to->GetWorldPosition(end_pos, origin);
            NowColData->SetEnd(hit, end_pos);
        }
        basic_damage(event.attack, static_cast<int>(character));
        combat::hits::Describe(hit, Described(character, aimed, event, first));
        if (event.knockback) {
            NowColData->SetKickBack(chara_pos, event.knockback->speed, event.knockback->decay, 2);
        }
    }
}

// Xiao's pebble: from the weapon's point, forward, at the locked target, or along the aimed view.
void Pebble(const combat::Event &event, combat::Character character, bool aimed, int damage) {
    CFrame *hand = Point(NowWeapon->frame, event.points.front(), character, "held weapon");
    if (hand == nullptr) {
        return;
    }
    sceVu0FVECTOR world;
    sceVu0FVECTOR vector;
    float         offset[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    hand->GetWorldPosition(world, offset);
    if (aimed) {
        setShotVector(vector, event.speed, viewAngleH__2, viewAngleV__2);
    } else if (lockOnTargetFlag == 0) {
        setShotVector(vector, event.speed, CharaMain.GetRotation()->y, 0.0f);
    } else {
        vector[0] = BtActStatus.target_position[0] - world[0];
        vector[1] = BtActStatus.target_position[1] - world[1];
        vector[2] = BtActStatus.target_position[2] - world[2];
        sceVu0Normalize(vector, vector);
        vector[0] *= event.speed;
        vector[1] *= event.speed;
        vector[2] *= event.speed;
    }
    if (event.damage != 1.0f) {
        damage = static_cast<int>(std::min(static_cast<float>(damage) * event.damage, 2147483520.0f));
    }
    SpawnShot(world, vector, damage);
    BtActStatus.frames_since_attack = 0;
}

// Ruby's spell, from the character's own `weapon` frame; its twin follows the first's path.
void Spell(const combat::Event &event, combat::Character character, CCharacter &chara, bool aimed) {
    if (Point(chara.frame, "weapon", character, "character's model") != nullptr) {
        BattleActionShotRuby(&chara, aimed ? 1 : 0, event.damage, 0);
        if (event.twin) {
            BattleActionShotRuby(&chara, aimed ? 1 : 0, event.damage, 1);
        }
    }
    BtActStatus.frames_since_attack = 0;
}

// Goro's shockwave: from the weapon's point, up, with its knockback on the last hit record.
void Shockwave(const combat::Event &event, combat::Character character, int damage) {
    CFrame *point = Point(NowWeapon->frame, event.points.front(), character, "held weapon");
    if (point == nullptr) {
        return;
    }
    sceVu0FVECTOR hit_pos;
    sceVu0FVECTOR origin = {};
    sceVu0FVECTOR shot_vector = {0.001f, 1.0f, 0.001f, 1.0f};
    sceVu0FVECTOR chara_pos;
    point->GetWorldPosition(hit_pos, origin);
    sceVu0CopyVector(chara_pos, CharaMain.pos);
    NowMainEffect->Set(hit_pos, shot_vector, 2, -1, 0, nullptr, -1);
    NowMainEffect->SetWepStatus(NowWeaponHave->flags);
    NowMainEffect->SetVsMonster(NowWeaponHave->vs_monster);
    NowMainEffect->SetDmg(static_cast<int>(std::min(event.damage * static_cast<float>(damage), 2147483520.0f)));
    NowMainEffect->SetWait(45);
    NowMainEffect->SetAttribute(GetWeaponElementAttr(NowWeaponHave->best_elem));
    if (event.knockback) {
        NowColData->SetKickBack(chara_pos, event.knockback->speed, event.knockback->decay, 2);
    }
}

// Straight up, landing after its ticks under its gravity: the jump retail's leap worked out (towards a point at its own height, its
// sideways speed then dropped).
void Leap(const combat::Event &event) {
    sceVu0FVECTOR from;
    sceVu0CopyVector(from, CharaMain.pos);
    BtActStatus.jumping = 1;
    ParabolicInitialVector(&BtActStatus.jump_velocity_x, from, from, event.gravity, event.leap_frames);
    BtActStatus.jump_velocity_z = 0.0f;
    BtActStatus.jump_velocity_x = 0.0f;
}

} // namespace

std::optional<float> ActionStart(const CCharacter &chara, int action) {
    const MOTION_INFO *keys = chara.motion_type.motion_info;
    if (keys == nullptr || action < 0 || action > 255) {
        return std::nullopt;
    }
    for (int i = 0; i <= action; i++) {
        if (keys[i].start == -1 && keys[i].end == -1) {
            return std::nullopt;
        }
    }
    return static_cast<float>(keys[action].start);
}

bool InAction(const CCharacter &chara, int action, double from, double to, bool until) {
    const std::optional<float> start = ActionStart(chara, action);
    if (!start) {
        return false;
    }
    const float time = chara.motion_type.state.time;
    const float first = combat::Placed(*start, from);
    const float last = combat::Placed(*start, to);
    return time >= first && (until ? time < last : time <= last);
}

namespace {

ActionWindows g_windows;

} // namespace

ActionWindows TakeActionWindows() {
    return std::exchange(g_windows, ActionWindows{});
}

void PlayActionEvents(combat::Character character, CCharacter &chara, bool aimed, int &damage) {
    const float time = chara.motion_type.state.time;
    // Ruby's spell's charge: held its full 60 ticks.
    const bool full = BtActStatus.charge_time >= 60.0f;
    for (const combat::Event *event :
         combat::ActiveEvents(character, aimed, time, [&](int action) { return ActionStart(chara, action); })) {
        if (event->charge != combat::Charge::Any && (event->charge == combat::Charge::Full) != full) {
            continue;
        }
        if (event->in_action && BtActStatus.action_no != event->action) {
            continue;
        }
        switch (event->type) {
            case combat::Event::Type::Attack:
                Attack(*event, character, aimed, damage);
                break;
            case combat::Event::Type::Sound:
                SndSePlay(event->sound, -1, 0);
                break;
            case combat::Event::Type::Trail:
                CWeaponFx.Set(event->hold, event->fade, event->fade_out);
                break;
            case combat::Event::Type::Move:
                BtActStatus.move_power = event->power;
                BtActStatus.move_power_decay = event->power_decay;
                break;
            case combat::Event::Type::Shake:
                BtActStatus.camera_shake = event->shake;
                BtActStatus.camera_shake_decay = event->shake_decay;
                BtActStatus.camera_shake_frames = event->shake_frames;
                break;
            case combat::Event::Type::Leap:
                Leap(*event);
                break;
            case combat::Event::Type::Wear:
                SwordDmgCheck1(event->wear, 0);
                break;
            case combat::Event::Type::Shot:
                // The shot carries the event's description to the records it makes as it flies.
                combat::hits::BeginFiring(Described(character, aimed, *event, event->points.empty() ? std::string_view() : event->points.front()));
                switch (event->shot) {
                    case combat::Shot::Pebble:
                        Pebble(*event, character, aimed, damage);
                        break;
                    case combat::Shot::Spell:
                        Spell(*event, character, chara, aimed);
                        break;
                    case combat::Shot::Shockwave:
                        Shockwave(*event, character, damage);
                        break;
                }
                combat::hits::EndFiring();
                break;
            case combat::Event::Type::Armor:
                g_windows.armor = std::max(g_windows.armor, event->armor);
                break;
            case combat::Event::Type::Invincible:
                g_windows.invincible = true;
                break;
            case combat::Event::Type::EndChargeGlow:
                if (ruby_effect_id != -1) {
                    NowMainEffect->OffEffect(ruby_effect_id);
                    ruby_effect_id = -1;
                }
                break;
        }
    }
}

} // namespace dc::game
