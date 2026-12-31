#include "combat/poise.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <format>
#include <map>
#include <stdexcept>
#include <utility>

#include "platform/native_config.hpp"

namespace dc::combat {

namespace {

using Json = nlohmann::json;
namespace native_config = platform::native_config;

constexpr const char         *kRulesPath = "combat/rules.json";
constexpr native_config::Kind kRulesKind{.name = "combat_rules"};

Rules                                           g_rules;
std::map<int, PoiseSettings>                    g_species;
std::array<std::optional<Meter>, kMonsterSlots> g_meters;

bool InRange(int slot) {
    return slot >= 0 && slot < kMonsterSlots;
}

// A rule's field and its range.
struct RuleField {
    const char *name;
    float Rules::*member;
    double      least;
    double      most;
};

constexpr std::array kRuleFields = {
    RuleField{"heavy_poise", &Rules::heavy_poise, 0.0, 1000.0},       RuleField{"regen_pause", &Rules::regen_pause, 0.0, 60.0},
    RuleField{"regen_rate", &Rules::regen_rate, 0.0, 10000.0},        RuleField{"down_damage", &Rules::down_damage, 0.0, 100.0},
    RuleField{"stagger_damage", &Rules::stagger_damage, 0.0, 100.0},  RuleField{"down_seconds", &Rules::down_seconds, 0.1, 60.0},
    RuleField{"thrown_poise", &Rules::thrown_poise, 0.0, 1000.0},     RuleField{"blast_poise", &Rules::blast_poise, 0.0, 1000.0},
    RuleField{"trap_poise", &Rules::trap_poise, 0.0, 1000.0},         RuleField{"perfect_guard", &Rules::perfect_guard, 0.0, 5.0},
};

// The fields a rules document names, over rules; a field out of its range refuses it whole (rules is a copy the caller keeps only if
// this returns). With changes, each field set is noted, to tell two packs' apart.
void ParseRules(const Json &document, Rules &rules, native_config::Changes *changes) {
    native_config::NoteUnknown(
        document,
        [](std::string_view name) {
            return name == "schema_version" || name == "kind" || std::ranges::any_of(kRuleFields, [&](const RuleField &field) { return name == field.name; });
        });
    for (const RuleField &field : kRuleFields) {
        const auto found = document.find(field.name);
        if (found == document.end()) {
            continue;
        }
        const double value = found->is_number() ? found->get<double>() : std::nan("");
        if (!std::isfinite(value) || value < field.least || value > field.most) {
            throw std::runtime_error(std::format("{} must be a number from {} to {}", field.name, field.least, field.most));
        }
        rules.*field.member = static_cast<float>(value);
        if (changes != nullptr) {
            changes->Set(field.name, *found);
        }
    }
}

} // namespace

const Rules &CurrentRules() {
    return g_rules;
}

void LoadRules() {
    Rules                  rules;
    native_config::Changes changes;
    native_config::ReadEach(kRulesPath, kRulesKind, [&](const Json &document) {
        Rules parsed = rules;
        ParseRules(document, parsed, &changes);
        rules = parsed;
        changes.Commit();
    });
    g_rules = rules;
}

bool LoadRulesText(std::string_view text, std::string *why) {
    g_rules = {};
    const Json document = Json::parse(text, nullptr, false);
    try {
        if (document.is_discarded() || document.value("kind", "") != kRulesKind.name || document.value("schema_version", 0) != kRulesKind.version) {
            throw std::runtime_error("not a rules document of this version");
        }
        Rules parsed;
        ParseRules(document, parsed, nullptr);
        g_rules = parsed;
        return true;
    } catch (const std::exception &error) {
        if (why != nullptr) {
            *why = error.what();
        }
    }
    return false;
}

void SetSpeciesPoise(int entry, std::optional<PoiseSettings> settings) {
    if (settings) {
        g_species[entry] = *settings;
    } else {
        g_species.erase(entry);
    }
}

const PoiseSettings *SpeciesPoise(int entry) {
    const auto found = g_species.find(entry);
    return found != g_species.end() ? &found->second : nullptr;
}

void ClearSpeciesPoise() {
    g_species.clear();
}

bool LandPoise(int slot, float max, float damage) {
    if (!InRange(slot) || max <= 0.0f || damage <= 0.0f) {
        return false;
    }
    std::optional<Meter> &meter = g_meters[static_cast<std::size_t>(slot)];
    if (!meter || meter->max != max) {
        meter = Meter{.poise = max, .max = max};
    }
    meter->since_hit = 0;
    meter->poise -= damage;
    if (meter->poise > 0.0f) {
        return false;
    }
    meter->poise = meter->max;
    return true;
}

void StepPoise(int slot, const Rules &rules) {
    if (!InRange(slot)) {
        return;
    }
    std::optional<Meter> &meter = g_meters[static_cast<std::size_t>(slot)];
    if (!meter || meter->poise >= meter->max) {
        return;
    }
    const float pause = meter->max * rules.regen_pause * static_cast<float>(kTicksPerSecond);
    if (static_cast<float>(meter->since_hit) < pause) {
        meter->since_hit++;
        return;
    }
    meter->poise = std::min(meter->max, meter->poise + (rules.regen_rate / static_cast<float>(kTicksPerSecond)));
}

const Meter *PoiseMeter(int slot) {
    return InRange(slot) && g_meters[static_cast<std::size_t>(slot)] ? &*g_meters[static_cast<std::size_t>(slot)] : nullptr;
}

void ForgetPoise(int slot) {
    if (InRange(slot)) {
        g_meters[static_cast<std::size_t>(slot)].reset();
    }
}

void ForgetAllPoise() {
    g_meters.fill(std::nullopt);
}

Outcome Judge(const PoiseSettings &settings, const Rules &rules, float poise_damage, bool broke) {
    if (broke && settings.on_break != Break::None) {
        return Outcome::Break;
    }
    switch (settings.flinch) {
        case Flinch::Every:
            return Outcome::Retail;
        case Flinch::Heavy:
            return poise_damage >= rules.heavy_poise ? Outcome::Retail : Outcome::Unmoved;
        case Flinch::Never:
            return Outcome::Unmoved;
    }
    return Outcome::Retail;
}

std::optional<Reaction> KnockReaction(std::string_view model, std::span<const MotionKey> keys, bool down, const PoiseSettings *settings, const Rules &rules) {
    if (down) {
        const DownMarks *marks = settings != nullptr && settings->down ? &*settings->down : nullptr;
        if (std::optional<Reaction> fall = DownReaction(keys, marks, static_cast<int>(std::lround(rules.down_seconds * kTicksPerSecond)))) {
            return fall;
        }
    }
    return StaggerReaction(model, keys);
}

float HeldDamage(const Reaction *held, const PoiseSettings *settings, const Rules &rules) {
    if (held == nullptr) {
        return 1.0f;
    }
    if (settings != nullptr && settings->damage_bonus) {
        return *settings->damage_bonus;
    }
    return held->state == State::Downed ? rules.down_damage : rules.stagger_damage;
}

} // namespace dc::combat
