#include "monster_control.hpp"

#include <libvu0.h>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "character.hpp"
#include "collisiondata.hpp"
#include "btitem.hpp"
#include "combat/hits.hpp"
#include "combat/hooks.hpp"
#include "combat/poise.hpp"
#include "combat/shapes.hpp"
#include "combat/trace.hpp"
#include "dun/gameloop.hpp"
#include "frame.hpp"
#include "itemdata.hpp"
#include "monster_combat.hpp"
#include "monstorunit.hpp"
#include "script/bridges.hpp"

namespace dc::game {

namespace {

// Where each held monster's lock-on stood before its reaction moved it.
struct SavedLockOn {
    bool    saved = false;
    CFrame *frame = nullptr;
    float   scale_x = 1.0f;
    float   scale_y = 1.0f;
};

// The heights a lying monster's spheres spanned as it stood when it went down, from its feet.
struct StandingSpan {
    float low = 0.0f;
    float high = 0.0f;
};

std::array<SavedLockOn, 16>  g_lock_on{};
std::array<StandingSpan, 16> g_span{};
std::array<int, 16>          g_landed{}; // the record that last landed on each monster, -1 none
std::array<int, 16>          g_waited{}; // ticks each held monster's step has waited for its motion to be taken up
std::array<combat::Outcome, 16> g_outcome{}; // what the hit judged this tick makes each monster do
// Each monster's own size while a script's scale (game.entities.scale_set) is drawn on it, to put back: the game sets a character's size
// only as its model is loaded, so a monster left scaled would pass its size on to the next monster in the place.
std::array<std::optional<std::array<float, 3>>, 16> g_own_scale{};
// A killed monster's tint, drawn through its death motion until it's removed (its combat slot goes at the killing blow).
std::array<std::optional<combat::Tint>, 16> g_dying_tint{};

// Slot's monster drawn at its own size again, where a script's scale changed it.
void RestoreScale(CMonstorUnit &unit, int monster) {
    std::optional<std::array<float, 3>> &own = g_own_scale[static_cast<std::size_t>(monster)];
    if (own) {
        unit.chara[monster][0].SetScale((*own)[0], (*own)[1], (*own)[2]);
        own.reset();
    }
}

// A script's scale on slot's monster, taken up on its tick: its own size times the factor (model and shadow, its attachments with them),
// or its own size back once the scale is given up.
void ApplyScale(CMonstorUnit &unit, int monster) {
    const combat::Scale *scale = combat::ScaleOf(monster);
    if (scale == nullptr) {
        // Given back by its script; a killed monster (its slot gone) keeps its size through its death motion, restored as it's removed.
        if (combat::EnemyAt(monster) != nullptr) {
            RestoreScale(unit, monster);
        }
        return;
    }
    CCharacter                          &character = unit.chara[monster][0];
    std::optional<std::array<float, 3>> &own = g_own_scale[static_cast<std::size_t>(monster)];
    if (!own) {
        own = std::array<float, 3>{character.scale[0], character.scale[1], character.scale[2]};
    }
    const auto factor = static_cast<float>(scale->factor);
    character.SetScale((*own)[0] * factor, (*own)[1] * factor, (*own)[2] * factor);
}

// The most ticks a step waits for its motion to be taken up (a blend takes about 10).
constexpr int kMostBlendTicks = 30;

// A swing makes a fresh hit every tick of its window; a common monster's hit handler keeps it from landing more than once with 6 to 9
// steps of immunity. A held monster's handler doesn't run, so the hold gives a hit that much itself.
constexpr int kHeldHitImmunity = 8;

bool InRange(int monster) {
    return monster >= 0 && monster < 16;
}

std::string ModelName(const CMonstorUnit &unit, int monster) {
    const int model = unit.monster[monster].base_model;
    return model >= 0 && model < 9 ? std::string(unit.model[model].model_name[0], strnlen(unit.model[model].model_name[0], sizeof(unit.model[model].model_name[0])))
                                   : std::string();
}

// DC_COMBAT_TEST=down: a finisher or charged hit downs the monster (or staggers one that can't fall), to try control in play.
bool TestingDowns() {
    static const bool on = [] {
        const char *value = std::getenv("DC_COMBAT_TEST");
        return value != nullptr && std::string_view(value) == "down";
    }();
    return on;
}

void Say(const CMonstorUnit &unit, int monster, std::string_view what) {
    if (combat::trace::On()) {
        combat::trace::Say(std::format("monster {} ({}) {}", monster, ModelName(unit, monster), what));
    }
}

// Notes the span of the monster's spheres as it stands.
void NoteStandingSpan(CMonstorUnit &unit, int monster) {
    sceVu0FVECTOR feet;
    unit.chara[monster][0].GetPosition(feet);
    StandingSpan span;
    for (int i = 0; i < 16; i++) {
        if (unit.effect[monster].timer[i] != 0) {
            span.low = std::min(span.low, unit.effect[monster].position[i][1] - unit.effect[monster].radius[i] - feet[1]);
            span.high = std::max(span.high, unit.effect[monster].position[i][1] + unit.effect[monster].radius[i] - feet[1]);
        }
    }
    g_span[static_cast<std::size_t>(monster)] = span;
}

// Plays a reaction's step as _SET_MOTION does, attachments included: the first snaps into its motion and holds its last frame, as a hit
// reaction does (mode 6); later ones blend in and hold (2); a loop loops (0). A step that carries on only changes the playing motion's
// speed.
bool PlayStep(CMonstorUnit &unit, int monster, const combat::MotionStep &step, bool first) {
    const int motion = combat::MotionIndex(ModelName(unit, monster), step.motion);
    if (motion < 0) {
        return false;
    }
    const int mode = step.loop_ticks > 0 ? 0 : (first ? 6 : 2);
    float     speed = step.speed;
    // Slowed, it plays at half its speed, the step's or the motion's own.
    if (unit.monster[monster].slow_timer > 0) {
        const MOTION_INFO *info = unit.chara[monster][0].GetMotionInfo(motion);
        speed = 0.5f * (speed > 0.0f ? speed : info != nullptr ? info->speed : 1.0f);
    }
    if (!step.carry_on) {
        unit.chara[monster][0].SetMotion(motion, mode);
        unit.monster[monster].requested_motion = motion;
        unit.monster[monster].requested_motion_flags = mode;
    }
    unit.chara[monster][0].SetMotionSpeed(speed);
    unit.monster[monster].requested_motion_speed = speed;
    for (int i = 0; i < unit.monster[monster].attachment_count; i++) {
        if (!step.carry_on) {
            unit.chara[monster][i + 1].SetMotion(motion, mode);
        }
        unit.chara[monster][i + 1].SetMotionSpeed(speed);
    }
    return true;
}

// A held monster stands where it is: no walking, turning or knockback.
void StandStill(CMonstorUnit &unit, int monster) {
    unit.monster[monster].movement_speed = 0.0f;
    unit.monster[monster].turn_speed = 0.0f;
    unit.monster[monster].knockback[0] = 0.0f;
}

// Ends the hold called name, of state (copies: releasing the hold frees its reaction). give_back starts the monster's script at its loop
// again, as after its hit handler; how says why, for its event.
void EndHold(CMonstorUnit &unit, int monster, std::string name, combat::State state, bool give_back, std::string_view how) {
    SavedLockOn &saved = g_lock_on[static_cast<std::size_t>(monster)];
    if (saved.saved) {
        unit.monster[monster].lockon_frame = saved.frame;
        unit.monster[monster].lockon_scale_x = saved.scale_x;
        unit.monster[monster].lockon_scale_y = saved.scale_y;
        saved = {};
    }
    combat::Release(monster);
    if (give_back) {
        unit.script_state[monster] = 0;
    }
    Say(unit, monster, std::format("{} ends: {}", name, how));
    if (const combat::Enemy *enemy = combat::EnemyAt(monster)) {
        script::PostEnemyRecovered(enemy->handle, monster, enemy->species, combat::StateName(state), name, how);
    }
}

// Ends the monster's hold, if it has one.
void EndHeld(CMonstorUnit &unit, int monster, bool give_back, std::string_view how) {
    if (const combat::Reaction *held = combat::HeldReaction(monster)) {
        EndHold(unit, monster, std::string(held->name), held->state, give_back, how);
    }
}

// Its poise broke: its species' break reaction, in place of its hit handler.
bool TakeBreak(CMonstorUnit &unit, int monster) {
    const combat::PoiseSettings *settings = combat::SpeciesPoise(MonsterCombatSpecies(monster));
    if (settings == nullptr || settings->on_break == combat::Break::None) {
        return false;
    }
    const std::string               model = ModelName(unit, monster);
    std::optional<combat::Reaction> reaction =
        combat::KnockReaction(model, combat::MotionKeys(model), settings->on_break == combat::Break::Down, settings, combat::CurrentRules());
    return reaction && MonsterControlBegin(unit, monster, std::move(*reaction));
}

} // namespace

void MonsterControlNoteKind(CMonstorUnit &unit, int slot) {
    if (slot >= 0 && slot < 9) {
        combat::MotionKeys(std::string(unit.model[slot].model_name[0], strnlen(unit.model[slot].model_name[0], sizeof(unit.model[slot].model_name[0]))));
    }
}

void MonsterControlStarted(CMonstorUnit &unit, int monster, int species) {
    if (!InRange(monster)) {
        return;
    }
    // A monster that held the place before can't leave its reaction behind, nor its size or tint: the new one's character is a fresh copy
    // of its kind's, so the size kept for the last is only forgotten.
    g_own_scale[static_cast<std::size_t>(monster)].reset();
    g_dying_tint[static_cast<std::size_t>(monster)].reset();
    combat::MonsterStarted(monster, species, ModelName(unit, monster));
    combat::ForgetPoise(monster);
    g_lock_on[static_cast<std::size_t>(monster)] = {};
    g_landed[static_cast<std::size_t>(monster)] = -1;
    g_outcome[static_cast<std::size_t>(monster)] = combat::Outcome::Retail;
}

void MonsterControlCleared() {
    // The floor's monsters are gone with their holds: scripts told so, as "cleared".
    for (int monster = 0; monster < 16; monster++) {
        const combat::Reaction *held = combat::HeldReaction(monster);
        const combat::Enemy    *enemy = combat::EnemyAt(monster);
        if (held != nullptr && enemy != nullptr) {
            script::PostEnemyRecovered(enemy->handle, monster, enemy->species, combat::StateName(held->state), held->name, "cleared");
        }
    }
    // The floor's characters are gone with it (their frames the mode's): the sizes kept are only forgotten, each next monster a fresh copy.
    g_own_scale.fill({});
    g_dying_tint.fill({});
    combat::ReleaseAll();
    combat::ForgetAllPoise();
    g_lock_on.fill({});
    g_landed.fill(-1);
    g_waited.fill(0);
    g_outcome.fill(combat::Outcome::Retail);
}

void MonsterControlRemoved(CMonstorUnit &unit, int monster) {
    if (!InRange(monster)) {
        return;
    }
    // A killed monster kept its size and tint through its death motion, its slot already gone: both end here.
    RestoreScale(unit, monster);
    g_dying_tint[static_cast<std::size_t>(monster)].reset();
    if (combat::EnemyAt(monster) == nullptr) {
        return;
    }
    EndHeld(unit, monster, false, "removed");
    combat::MonsterGone(monster);
    combat::ForgetPoise(monster);
    g_lock_on[static_cast<std::size_t>(monster)] = {};
    g_outcome[static_cast<std::size_t>(monster)] = combat::Outcome::Retail;
}

std::optional<combat::Tint> MonsterControlTint(int monster) {
    if (!InRange(monster)) {
        return std::nullopt;
    }
    if (std::optional<combat::Tint> tint = combat::TintOf(monster)) {
        return tint;
    }
    const std::optional<combat::Tint> &dying = g_dying_tint[static_cast<std::size_t>(monster)];
    return dying && dying->frames > 0 ? dying : std::nullopt;
}

void MonsterControlTintDrawn(int monster) {
    if (!InRange(monster)) {
        return;
    }
    if (combat::TintOf(monster)) {
        combat::StepTint(monster);
    } else if (std::optional<combat::Tint> &dying = g_dying_tint[static_cast<std::size_t>(monster)]; dying && --dying->frames <= 0) {
        dying.reset();
    }
}

void MonsterControlTakeRequest(CMonstorUnit &unit, int monster) {
    if (InRange(monster)) {
        g_landed[static_cast<std::size_t>(monster)] = -1; // a hit noted last tick that ran no hit handler is no hit of this one
        g_outcome[static_cast<std::size_t>(monster)] = combat::Outcome::Retail;
        combat::StepPoise(monster, combat::CurrentRules());
        ApplyScale(unit, monster);
    }
    std::optional<combat::Request> request = combat::TakeRequest(monster);
    if (!request) {
        return;
    }
    if (request->kind == combat::Request::Kind::Release) {
        EndHeld(unit, monster, true, "released");
    } else {
        MonsterControlBegin(unit, monster, std::move(request->reaction));
    }
}

int MonsterControlFindHit(CMonstorUnit &unit, int monster, int sphere) {
    float *const            position = unit.effect[monster].position[sphere];
    const float             radius = unit.effect[monster].radius[sphere];
    const combat::Reaction *held = combat::HeldReaction(monster);
    if (held == nullptr || held->state != combat::State::Downed) {
        return NowColData->FindMonsterHit(position, radius, MonsterCombatBodyEnd(monster, sphere));
    }
    sceVu0FVECTOR feet;
    unit.chara[monster][0].GetPosition(feet);
    const StandingSpan &span = g_span[static_cast<std::size_t>(monster)];
    for (int h = 0; h < 96; h++) {
        const COLLISION_HIT &hit = NowColData->hit[h];
        if (NowColData->active[h] == 0 || !(hit.target_mask & 2) || hit.phase != hit.ready_phase) {
            continue;
        }
        // A capsule reaches as its point nearest the sphere does.
        float at[3] = {hit.pos[0], hit.pos[1], hit.pos[2]};
        if (hit.capsule != 0) {
            combat::shapes::NearestOnSegment(hit.pos, hit.end, position, at);
        }
        if (combat::ReachesDowned(at, hit.radius, position, radius, feet[1] + span.low, feet[1] + span.high)) {
            return h;
        }
    }
    return -1;
}

void MonsterControlLanded(int monster, int record) {
    if (InRange(monster)) {
        g_landed[static_cast<std::size_t>(monster)] = record;
    }
}

bool MonsterControlHit(CMonstorUnit &unit, int monster) {
    if (!InRange(monster)) {
        return false;
    }
    const int record = std::exchange(g_landed[static_cast<std::size_t>(monster)], -1);
    // A held monster takes the damage and keeps its reaction, which the hit handler would end.
    if (combat::Held(monster)) {
        unit.monster[monster].invincible_timer = kHeldHitImmunity;
        return true;
    }
    const combat::Outcome outcome = std::exchange(g_outcome[static_cast<std::size_t>(monster)], combat::Outcome::Retail);
    if (outcome == combat::Outcome::Break && TakeBreak(unit, monster)) {
        return true;
    }
    if (outcome == combat::Outcome::Unmoved) {
        const combat::PoiseSettings *settings = combat::SpeciesPoise(MonsterCombatSpecies(monster));
        unit.monster[monster].invincible_timer = settings != nullptr ? settings->immunity : kHeldHitImmunity;
        return true;
    }
    if (TestingDowns()) {
        const combat::hits::Hit *hit = combat::hits::Find(record);
        if (hit != nullptr && (hit->move == combat::hits::Move::Finisher || hit->move == combat::hits::Move::Charged)) {
            const std::string             model = ModelName(unit, monster);
            std::optional<combat::Reaction> reaction = combat::KnockReaction(model, combat::MotionKeys(model), true,
                                                                             combat::SpeciesPoise(MonsterCombatSpecies(monster)), combat::CurrentRules());
            return reaction && MonsterControlBegin(unit, monster, std::move(*reaction));
        }
    }
    return false;
}

bool MonsterControlPoiseDamage(CMonstorUnit &unit, int monster, float damage) {
    // A monster held, or with a script's request waiting for its next tick, takes none: the request comes first, and a break it
    // would override would be used up for nothing.
    if (!InRange(monster) || damage <= 0.0f || combat::Held(monster) || combat::Asked(monster) || combat::EnemyAt(monster) == nullptr) {
        return false;
    }
    const combat::PoiseSettings *settings = combat::SpeciesPoise(MonsterCombatSpecies(monster));
    if (settings == nullptr) {
        return false;
    }
    const bool broke = combat::LandPoise(monster, settings->meter, damage);
    if (combat::trace::On()) {
        const combat::Meter *after = combat::PoiseMeter(monster);
        combat::trace::Say(std::format("monster {} ({}) poise {:g}/{:g} after {:g} back from a hit on the player{}", monster, ModelName(unit, monster),
                                       after != nullptr ? after->poise : settings->meter, settings->meter, damage, broke ? ": broke" : ""));
    }
    if (!broke || settings->on_break == combat::Break::None) {
        return broke;
    }
    // Asked, not begun: the monster is in the middle of its attack, which its own tick ends as it takes the request up.
    const std::string               model = ModelName(unit, monster);
    std::optional<combat::Reaction> reaction =
        combat::KnockReaction(model, combat::MotionKeys(model), settings->on_break == combat::Break::Down, settings, combat::CurrentRules());
    if (reaction) {
        combat::Ask(monster, {.kind = combat::Request::Kind::Hold, .reaction = std::move(*reaction)});
    }
    return true;
}

void MonsterControlNoHandler(CMonstorUnit &unit, int monster) {
    if (InRange(monster) && std::exchange(g_outcome[static_cast<std::size_t>(monster)], combat::Outcome::Retail) == combat::Outcome::Break) {
        TakeBreak(unit, monster);
    }
}

float MonsterControlDamageScale(int monster) {
    const combat::Reaction *held = combat::HeldReaction(monster);
    return held != nullptr ? combat::HeldDamage(held, combat::SpeciesPoise(MonsterCombatSpecies(monster)), combat::CurrentRules()) : 1.0f;
}

void MonsterControlJudge(CMonstorUnit &unit, int monster, int record) {
    if (!InRange(monster) || combat::Held(monster)) {
        return;
    }
    const int                    species = MonsterCombatSpecies(monster);
    const combat::PoiseSettings *settings = combat::SpeciesPoise(species);
    if (settings == nullptr) {
        return;
    }
    // Dran's hit handler is his fight's mechanics: hit in the air he comes down, hit by Xiao's shot (damage id 10, as CheckDmg has just
    // noted it) he rushes. Those hits run it whatever his poise says, and take nothing from his meter.
    if (ModelName(unit, monster) == "c12a") {
        sceVu0FVECTOR position;
        unit.chara[monster][0].GetPosition(position);
        if (position[1] > 1.0f || unit.monster[monster].last_hit_id == 10) {
            g_outcome[static_cast<std::size_t>(monster)] = combat::Outcome::Retail;
            return;
        }
    }
    const combat::Rules     &rules = combat::CurrentRules();
    const combat::hits::Hit *hit = combat::hits::Find(record);
    const combat::hits::Hit  none;
    const combat::hits::Hit &landed = hit != nullptr ? *hit : none;
    // The hit's own poise damage, or the rules' for what isn't an action's.
    float damage = landed.poise;
    if (damage <= 0.0f) {
        damage = landed.move == combat::hits::Move::Thrown ? rules.thrown_poise
                 : landed.move == combat::hits::Move::Blast ? rules.blast_poise
                 : landed.move == combat::hits::Move::Trap  ? rules.trap_poise
                                                            : 0.0f;
    }
    const combat::Meter *meter = combat::PoiseMeter(monster);
    const int            character = landed.attacker == combat::hits::Attacker::Character ? landed.who : -1;
    const WEAPON_HAVE   *weapon = character >= 0 ? EquippedWeapon(character) : nullptr;
    if (combat::EnemyPoiseHook().Active()) {
        damage = combat::RunEnemyPoise({.character = character,
                                        .weapon = weapon != nullptr ? weapon->item_no : -1,
                                        .species = species,
                                        .slot = monster,
                                        .move = landed.move,
                                        .step = landed.step,
                                        .poise = meter != nullptr ? meter->poise : settings->meter,
                                        .max_poise = settings->meter,
                                        .damage = damage});
    }
    const bool            broke = combat::LandPoise(monster, settings->meter, damage);
    const combat::Outcome outcome = combat::Judge(*settings, rules, damage, broke);
    // A monster the hit doesn't move isn't pushed back either.
    if (outcome == combat::Outcome::Unmoved) {
        unit.monster[monster].knockback[0] = 0.0f;
    }
    g_outcome[static_cast<std::size_t>(monster)] = outcome;
    if (combat::trace::On()) {
        const combat::Meter *after = combat::PoiseMeter(monster);
        combat::trace::Say(std::format("monster {} ({}) poise {:g}/{:g} after {:g}: {}", monster, ModelName(unit, monster), after != nullptr ? after->poise : settings->meter,
                                       settings->meter, damage, outcome == combat::Outcome::Break ? "broke" : outcome == combat::Outcome::Unmoved ? "unmoved" : "flinch"));
    }
}

void MonsterControlKilled(CMonstorUnit &unit, int monster) {
    if (!InRange(monster)) {
        return;
    }
    EndHeld(unit, monster, false, "killed");
    // Its size stays as it was and its tint is kept, for its death motion, until it's removed.
    g_dying_tint[static_cast<std::size_t>(monster)] = combat::TintOf(monster);
    combat::MonsterGone(monster);
    combat::ForgetPoise(monster);
    g_lock_on[static_cast<std::size_t>(monster)] = {};
    g_outcome[static_cast<std::size_t>(monster)] = combat::Outcome::Retail;
}

bool MonsterControlHeld(int monster) {
    return combat::Held(monster);
}

void MonsterControlStep(CMonstorUnit &unit, int monster) {
    StandStill(unit, monster);
    const combat::Reaction *held = combat::HeldReaction(monster);
    if (held == nullptr) {
        return;
    }
    CCharacter               &chara = unit.chara[monster][0];
    const combat::MotionStep &step = held->steps[combat::HeldStep(monster)];
    const int                 motion = combat::MotionIndex(ModelName(unit, monster), step.motion);
    const MOTION_INFO        *info = chara.GetMotionInfo(motion);
    if (info == nullptr) {
        EndHold(unit, monster, held->name, held->state, true, "finished");
        return;
    }
    // A motion blended into keeps the one before's time until it's taken up: a step played once is judged on its own frames, once
    // they play (or, should another motion take the model meanwhile, after a while regardless).
    int &waited = g_waited[static_cast<std::size_t>(monster)];
    const tagMOTION_TYPE &type = chara.motion_type;
    if (step.loop_ticks == 0 && (type.state.playing_no != motion || type.state.blending != 0) && waited < kMostBlendTicks) {
        waited++;
        return;
    }
    waited = 0;
    // Its end as CCharacter::Step tells it: within a tick's step of its last frame, the step its speed or the motion's own. A motion that
    // doesn't move (a speed of 0) is at its end at once.
    const float time = type.state.time;
    const float advance = chara.motion_speed > 0.0f ? chara.motion_speed : info->speed;
    const bool  ended = !(advance > 0.0f) || static_cast<float>(info->end) - advance - 0.01f <= time;
    const std::string      name = held->name; // StepHold drops the reaction as it ends
    const combat::State    state = held->state;
    const combat::HoldTick tick = combat::StepHold(monster, time - static_cast<float>(info->start), ended);
    if (tick.action == combat::HoldAction::Play) {
        PlayStep(unit, monster, combat::HeldReaction(monster)->steps[tick.step], false);
    } else if (tick.action == combat::HoldAction::Release) {
        EndHold(unit, monster, name, state, true, "finished");
    }
}

bool MonsterControlBegin(CMonstorUnit &unit, int monster, combat::Reaction reaction) {
    if (!InRange(monster) || combat::EnemyAt(monster) == nullptr || reaction.steps.empty() ||
        combat::MotionIndex(ModelName(unit, monster), reaction.steps.front().motion) < 0) {
        return false;
    }
    EndHeld(unit, monster, false, "replaced");
    std::string lock_on = reaction.lock_on; // SearchFrame takes a char *
    const std::string name = reaction.name;
    const combat::State state = reaction.state;
    const combat::HoldTick tick = combat::Hold(monster, std::move(reaction));
    if (tick.action != combat::HoldAction::Play) {
        return false;
    }
    StandStill(unit, monster);
    // At least the hit handler's immunity; a longer one its script gave (a boss's) stays.
    unit.monster[monster].invincible_timer = std::max(unit.monster[monster].invincible_timer, kHeldHitImmunity);
    g_waited[static_cast<std::size_t>(monster)] = 0;
    if (state == combat::State::Downed) {
        NoteStandingSpan(unit, monster);
    }
    if (!lock_on.empty() && unit.chara[monster][0].frame != nullptr) {
        if (CFrame *frame = unit.chara[monster][0].frame->SearchFrame(lock_on.data()); frame != nullptr) {
            g_lock_on[static_cast<std::size_t>(monster)] = {.saved = true,
                                                            .frame = unit.monster[monster].lockon_frame,
                                                            .scale_x = unit.monster[monster].lockon_scale_x,
                                                            .scale_y = unit.monster[monster].lockon_scale_y};
            unit.monster[monster].lockon_frame = frame;
        }
    }
    PlayStep(unit, monster, combat::HeldReaction(monster)->steps[tick.step], true);
    Say(unit, monster, name);
    if (const combat::Enemy *enemy = combat::EnemyAt(monster)) {
        script::PostEnemyState(enemy->handle, monster, enemy->species, combat::StateName(state), name);
    }
    return true;
}

} // namespace dc::game
