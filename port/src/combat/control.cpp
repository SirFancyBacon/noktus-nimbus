#include "combat/control.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <format>
#include <initializer_list>
#include <map>
#include <utility>

#include <nlohmann/json.hpp>

#include "data/data_read.hpp"

namespace dc::combat {

namespace {

using Json = nlohmann::json;

struct Slot {
    std::optional<Reaction> reaction;
    std::size_t             step = 0;
    int                     ticks = 0; // ticks the step has played
    std::optional<Enemy>    enemy;
    std::optional<Request>  request;
    int                     damage = 0; // a script's (game.combat.damage), waiting for the monster's next tick
    int                     slow = 0;   // ticks left of a slow a script gave (game.combat.status_add), which retail never counts down
    Tint                    tint;       // a script's colour (game.entities.tint), while its frames last
    std::optional<Scale>    scale;      // a pack's script's size (game.entities.scale_set)
};

std::array<Slot, kMonsterSlots>          g_slots;
int                                      g_next_handle = 0;
std::map<std::string, std::vector<MotionKey>> g_keys;

bool InRange(int slot) {
    return slot >= 0 && slot < kMonsterSlots;
}

Slot &At(int slot) {
    return g_slots[static_cast<std::size_t>(slot)];
}

const MotionKey *Find(std::span<const MotionKey> keys, std::string_view name) {
    const auto found = std::ranges::find(keys, name, &MotionKey::name);
    return found == keys.end() ? nullptr : &*found;
}

bool SameFrames(const MotionKey &a, const MotionKey &b) {
    return a.start == b.start && a.end == b.end;
}

// The model plays name with frames of its own: some, and not a placeholder on its idle's (the first key's).
const MotionKey *Played(std::span<const MotionKey> keys, std::string_view name) {
    const MotionKey *key = Find(keys, name);
    if (key == nullptr || key->end <= key->start) {
        return nullptr;
    }
    if (key != keys.data() && SameFrames(*key, keys.front())) {
        return nullptr;
    }
    return key;
}

// The first of candidates the model plays, or empty.
std::string First(std::span<const MotionKey> keys, std::initializer_list<std::string_view> candidates) {
    for (std::string_view candidate : candidates) {
        if (Played(keys, candidate) != nullptr) {
            return std::string(candidate);
        }
    }
    return {};
}

// The roll on the ground is sped up to fit a down's length, never by more than this, and never slowed.
constexpr float kFastestRoll = 3.0f;

// After a stagger the monster stands for a moment before its script attacks again.
constexpr int kStaggerStand = 50;

// Master Utan pants this long on his knee.
constexpr int kUtanPant = 120;

} // namespace

std::string_view StateName(State state) {
    return state == State::Downed ? "downed" : "staggered";
}

const std::vector<MotionKey> &MotionKeys(const std::string &model) {
    if (const auto found = g_keys.find(model); found != g_keys.end()) {
        return found->second;
    }
    std::vector<MotionKey>    keys;
    std::vector<std::uint8_t> bytes;
    // A model's table is the data's: none without it (a test with no game data).
    if (!model.empty() && data::DataReadIndexed() && data::DataReadReadFile(std::format("dun/monstor/{}.game.json", model), bytes)) {
        const Json document = Json::parse(bytes.begin(), bytes.end(), nullptr, false);
        // The profile the game reads (SetupBaseModel: info.cfg).
        const Json *commands = nullptr;
        if (document.is_object() && document.contains("profiles") && document["profiles"].is_object() && document["profiles"].contains("info") &&
            document["profiles"]["info"].is_object() && document["profiles"]["info"].contains("commands")) {
            commands = &document["profiles"]["info"]["commands"];
        }
        for (const Json &command : commands != nullptr && commands->is_array() ? *commands : Json::array()) {
            if (!command.is_object() || command.value("command", "") != "KEY" || !command.contains("args") || !command["args"].is_array()) {
                continue;
            }
            // KEY name, first frame, the frame after its last, speed; -1 -1 ends the table.
            const Json &args = command["args"];
            const auto  value = [&](std::size_t i) -> const Json * {
                return i < args.size() && args[i].is_object() && args[i].contains("value") ? &args[i]["value"] : nullptr;
            };
            MotionKey key;
            if (const Json *name = value(0); name != nullptr && name->is_string()) {
                key.name = name->get<std::string>();
            }
            if (const Json *start = value(1); start != nullptr && start->is_number()) {
                key.start = start->get<int>();
            }
            if (const Json *end = value(2); end != nullptr && end->is_number()) {
                key.end = end->get<int>();
            }
            if (key.start == -1 && key.end == -1) {
                break;
            }
            if (const Json *speed = value(3); speed != nullptr && speed->is_number()) {
                key.speed = speed->get<float>();
            }
            keys.push_back(std::move(key));
        }
    }
    return g_keys.emplace(model, std::move(keys)).first->second;
}

int MotionIndex(const std::string &model, std::string_view name) {
    const std::vector<MotionKey> &keys = MotionKeys(model);
    const auto                    found = std::ranges::find(keys, name, &MotionKey::name);
    return found == keys.end() ? -1 : static_cast<int>(found - keys.begin());
}

void ForgetMotionKeys() {
    g_keys.clear();
}

void UseMotionKeys(const std::string &model, std::vector<MotionKey> keys) {
    g_keys[model] = std::move(keys);
}

HoldTick Hold(int slot, Reaction reaction) {
    if (!InRange(slot)) {
        return {.action = HoldAction::Release};
    }
    Slot &held = At(slot);
    held.reaction = std::move(reaction);
    held.step = 0;
    held.ticks = 0;
    if (held.reaction->steps.empty()) {
        held.reaction.reset();
        return {.action = HoldAction::Release};
    }
    return {.action = HoldAction::Play, .step = 0};
}

std::size_t HeldStep(int slot) {
    return Held(slot) ? At(slot).step : 0;
}

bool Held(int slot) {
    return InRange(slot) && At(slot).reaction.has_value();
}

const Reaction *HeldReaction(int slot) {
    return Held(slot) ? &*At(slot).reaction : nullptr;
}

HoldTick StepHold(int slot, float frame, bool motion_ended) {
    if (!Held(slot)) {
        return {};
    }
    Slot             &held = At(slot);
    const MotionStep &step = held.reaction->steps[held.step];
    held.ticks++;
    const bool reached = (step.until >= 0 && frame >= static_cast<float>(step.until)) || motion_ended;
    const bool done = step.loop_ticks > 0 ? held.ticks >= step.loop_ticks : (reached && held.ticks > 1);
    if (!done) {
        return {};
    }
    held.ticks = 0;
    if (++held.step < held.reaction->steps.size()) {
        return {.action = HoldAction::Play, .step = held.step};
    }
    held.reaction.reset();
    return {.action = HoldAction::Release};
}

void Release(int slot) {
    if (InRange(slot)) {
        At(slot).reaction.reset();
        At(slot).step = 0;
        At(slot).ticks = 0;
    }
}

void ReleaseAll() {
    for (int slot = 0; slot < kMonsterSlots; slot++) {
        MonsterGone(slot);
    }
}

std::optional<Reaction> DownReaction(std::span<const MotionKey> keys, const DownMarks *marks, int ticks) {
    const MotionKey *fall = Played(keys, "damage_2");
    const MotionKey *rise = Played(keys, "get_up");
    if (fall == nullptr || rise == nullptr || SameFrames(*fall, *rise)) {
        return std::nullopt;
    }
    const bool fits = marks != nullptr && fall->speed > 0 && rise->speed > 0 && marks->ground < marks->still && marks->still < fall->end - fall->start &&
                      marks->upright < rise->end - rise->start;
    if (!fits) {
        return Reaction{.name = "down", .steps = {{.motion = "damage_2"}, {.motion = "get_up"}}, .state = State::Downed};
    }
    const float on_feet = (static_cast<float>(marks->ground) / fall->speed) + (static_cast<float>(marks->upright) / rise->speed);
    const float left = static_cast<float>(ticks) - on_feet;
    const float rolled = static_cast<float>(marks->still - marks->ground);
    const float roll = std::clamp(left > 0 ? rolled / left : fall->speed * kFastestRoll, fall->speed, fall->speed * kFastestRoll);
    return Reaction{.name = "down",
                    .steps = {{.motion = "damage_2", .until = marks->ground},
                              {.motion = "damage_2", .speed = roll, .until = marks->still, .carry_on = true},
                              {.motion = "get_up", .until = marks->upright}},
                    .state = State::Downed};
}

std::optional<Reaction> StaggerReaction(std::string_view model, std::span<const MotionKey> keys) {
    if (model == "c14a" && Played(keys, "damage_left_foot_enter") && Played(keys, "panting_loop") && Played(keys, "damage_left_foot_return")) {
        return Reaction{.name = "stagger",
                        .steps = {{.motion = "damage_left_foot_enter"}, {.motion = "panting_loop", .loop_ticks = kUtanPant}, {.motion = "damage_left_foot_return"}},
                        .lock_on = "face"};
    }
    const std::string hit = First(keys, {"damage_1", "damage", "damage_6_1", "damage_face", "damage_eye"});
    if (hit.empty()) {
        return std::nullopt;
    }
    Reaction          reaction{.name = "stagger", .steps = {{.motion = hit}}};
    const std::string stand = First(keys, {"idle", "idle_0", "wait", "base_idle_0"});
    if (!stand.empty()) {
        reaction.steps.push_back({.motion = stand, .loop_ticks = kStaggerStand});
    }
    return reaction;
}

bool ReachesDowned(const float *hit, float hit_radius, const float *sphere, float sphere_radius, float low, float high) {
    const float across = hit[0] - sphere[0];
    const float along = hit[2] - sphere[2];
    const float reach = hit_radius + sphere_radius;
    if ((across * across) + (along * along) > reach * reach) {
        return false;
    }
    return hit[1] + hit_radius >= low && hit[1] - hit_radius <= high;
}

void MonsterStarted(int slot, int species, std::string model) {
    if (!InRange(slot)) {
        return;
    }
    MonsterGone(slot);
    // A handle's low bits are its place; the rest count the monsters started, so a later one in the place has another.
    At(slot).enemy = Enemy{.handle = (g_next_handle++ % 0x1000000) * kMonsterSlots + slot, .slot = slot, .species = species, .model = std::move(model)};
}

void MonsterGone(int slot) {
    if (InRange(slot)) {
        At(slot) = Slot{};
    }
}

const Enemy *EnemyAt(int slot) {
    return InRange(slot) && At(slot).enemy ? &*At(slot).enemy : nullptr;
}

const Enemy *EnemyOf(int handle) {
    if (handle < 0) {
        return nullptr;
    }
    const Enemy *enemy = EnemyAt(handle % kMonsterSlots);
    return enemy != nullptr && enemy->handle == handle ? enemy : nullptr;
}

std::vector<Enemy> Enemies() {
    std::vector<Enemy> live;
    for (const Slot &slot : g_slots) {
        if (slot.enemy) {
            live.push_back(*slot.enemy);
        }
    }
    return live;
}

bool Ask(int slot, Request request) {
    if (EnemyAt(slot) == nullptr) {
        return false;
    }
    At(slot).request = std::move(request);
    return true;
}

bool Asked(int slot) {
    return InRange(slot) && At(slot).request.has_value();
}

std::optional<Request> TakeRequest(int slot) {
    if (!InRange(slot)) {
        return std::nullopt;
    }
    return std::exchange(At(slot).request, std::nullopt);
}

int AskDamage(int slot, int amount) {
    if (EnemyAt(slot) == nullptr || amount <= 0) {
        return 0;
    }
    At(slot).damage = std::min(At(slot).damage + amount, kMostScriptDamage);
    return At(slot).damage;
}

int TakeDamage(int slot) {
    return InRange(slot) ? std::exchange(At(slot).damage, 0) : 0;
}

int ScriptSlow(int slot) {
    return InRange(slot) ? At(slot).slow : 0;
}

void SetScriptSlow(int slot, int ticks) {
    if (EnemyAt(slot) != nullptr) {
        At(slot).slow = std::max(ticks, 0);
    }
}

bool SetTint(int slot, Tint tint) {
    if (EnemyAt(slot) == nullptr) {
        return false;
    }
    tint.frames = std::max(tint.frames, 0);
    At(slot).tint = tint;
    return true;
}

std::optional<Tint> TintOf(int slot) {
    if (!InRange(slot) || At(slot).tint.frames <= 0) {
        return std::nullopt;
    }
    return At(slot).tint;
}

void StepTint(int slot) {
    if (InRange(slot) && At(slot).tint.frames > 0) {
        At(slot).tint.frames--;
    }
}

bool SetScale(int slot, std::optional<Scale> scale) {
    if (EnemyAt(slot) == nullptr) {
        return false;
    }
    At(slot).scale = std::move(scale);
    return true;
}

const Scale *ScaleOf(int slot) {
    return InRange(slot) && At(slot).scale ? &*At(slot).scale : nullptr;
}

void ForgetScalesOf(std::string_view owner) {
    for (Slot &slot : g_slots) {
        if (slot.scale && slot.scale->owner == owner) {
            slot.scale.reset();
        }
    }
}

} // namespace dc::combat
