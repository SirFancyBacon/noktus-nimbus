// nlohmann/json before the game headers, whose one-letter macros it cannot stand.
#include "data/stand_ins.hpp"

#include <algorithm>
#include <format>
#include <iterator>
#include <mutex>
#include <print>
#include <stdexcept>
#include <utility>

#include "platform/datapacks.hpp"
#include "platform/mod_report.hpp"
#include "platform/native_config.hpp"

namespace dc::data::stand_ins {

using Json = nlohmann::json;
namespace native_config = platform::native_config;

namespace {

std::string Text(const Json &row, const char *key) {
    const Json &value = native_config::At(row, key);
    if (!value.is_string() || value.get<std::string>().empty()) {
        throw std::runtime_error(std::format("{} must be a name", key));
    }
    return value.get<std::string>();
}

bool Switch(const Json &row, const char *key, const std::string &picture) {
    if (!row.contains(key)) {
        return false;
    }
    const Json &value = native_config::At(row, key);
    if (!value.is_boolean()) {
        throw std::runtime_error(std::format("{}: {} must be true or false", picture, key));
    }
    return value.get<bool>();
}

// What each kind's document claims: where it was read from, and its rules' regions as used.
struct Claimed {
    std::string       source;
    std::vector<Rule> rules;
};

std::mutex                                   g_lock;
std::vector<std::pair<std::string, Claimed>> g_claims; // by kind, in the order the kinds first claimed

} // namespace

bool IsField(std::string_view name) {
    return std::ranges::find(kFields, name) != kFields.end();
}

Rule Read(const Json &row) {
    Rule rule;
    rule.picture = Text(row, "picture");
    rule.model = Text(row, "model");
    const Json &region = native_config::At(row, "region");
    if (!region.is_array() || region.size() != 4) {
        throw std::runtime_error(std::format("{}: region must be four numbers, u0, v0, u1, v1", rule.picture));
    }
    for (std::size_t i = 0; i < 4; i++) {
        rule.region[i] = native_config::Float(region[i]);
    }
    if (!(rule.region[0] >= 0.0f && rule.region[0] < rule.region[2] && rule.region[2] <= 1.0f && rule.region[1] >= 0.0f &&
          rule.region[1] < rule.region[3] && rule.region[3] <= 1.0f)) {
        throw std::runtime_error(std::format("{}: region must lie within the picture, its first corner before its second", rule.picture));
    }
    rule.only_joining = Switch(row, "only_joining", rule.picture);
    rule.by_corners = Switch(row, "by_corners", rule.picture);
    if (rule.by_corners && rule.only_joining) {
        throw std::runtime_error(std::format("{}: a rule is by_corners or only_joining, not both", rule.picture));
    }
    rule.each_card = Switch(row, "each_card", rule.picture);
    rule.poles = Switch(row, "poles", rule.picture);
    if (rule.poles && rule.each_card) {
        throw std::runtime_error(std::format("{}: a rule is each_card or poles, not both", rule.picture));
    }
    if (rule.by_corners && (rule.each_card || rule.poles)) {
        throw std::runtime_error(std::format("{}: by_corners groups cards a model is fitted to, not with each_card or poles", rule.picture));
    }
    return rule;
}

bool Overlap(const Rule &a, const Rule &b) {
    return a.picture == b.picture && a.region[0] < b.region[2] && b.region[0] < a.region[2] && a.region[1] < b.region[3] &&
           b.region[1] < a.region[3];
}

void CheckOverlaps(std::span<const Rule> rules) {
    for (std::size_t i = 0; i < rules.size(); i++) {
        for (std::size_t j = 0; j < i; j++) {
            if (Overlap(rules[i], rules[j])) {
                throw std::runtime_error(std::format("{}: two rules' regions overlap", rules[i].picture));
            }
        }
    }
}

std::vector<bool> Claim(std::string_view kind, std::string_view source, std::span<const Rule> rules) {
    const std::scoped_lock guard(g_lock);
    auto                   own = std::ranges::find(g_claims, kind, &std::pair<std::string, Claimed>::first);
    if (own == g_claims.end()) {
        g_claims.emplace_back(std::string(kind), Claimed{});
        own = std::prev(g_claims.end());
    }
    own->second = Claimed{.source = std::string(source)};
    std::vector<bool> kept(rules.size(), true);
    for (std::size_t i = 0; i < rules.size(); i++) {
        for (const auto &[other_kind, other] : g_claims) {
            if (other_kind == kind) {
                continue;
            }
            const auto taken = std::ranges::find_if(other.rules, [&](const Rule &earlier) { return Overlap(earlier, rules[i]); });
            if (taken != other.rules.end()) {
                const std::array<float, 4> &r = rules[i].region;
                const std::string           part = std::format("{} region {}, {}, {}, {}", rules[i].picture, r[0], r[1], r[2], r[3]);
                const std::string           earlier = platform::datapacks::PackOf(other.source);
                const std::string           later = platform::datapacks::PackOf(source);
                if (!earlier.empty() && !later.empty() && earlier != later) {
                    // Two packs: a conflict in the mod report, named by the document kept as other conflicts are; each one's model,
                    // the one kept last.
                    const std::string message = std::format("{}: stands in for it, so {} ({}) has its rule left out", part, source, kind);
                    std::println(stderr, "config: {}: {}", other.source, message);
                    platform::mod_report::AddConflict(part, {.source = std::string(source), .value = Json(rules[i].model).dump()},
                                                      {.source = other.source, .value = Json(taken->model).dump()}, message);
                } else {
                    // One pack's own documents, or the data's: a problem, said on the document whose rule is left out.
                    native_config::Report(source, std::format("{}: left out, as {} ({}) stands in for it", part, other.source, other_kind));
                }
                kept[i] = false;
                break;
            }
        }
        if (kept[i]) {
            own->second.rules.push_back(rules[i]);
        }
    }
    return kept;
}

void ForgetClaims() {
    const std::scoped_lock guard(g_lock);
    g_claims.clear();
}

} // namespace dc::data::stand_ins
