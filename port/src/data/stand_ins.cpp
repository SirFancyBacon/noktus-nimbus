// nlohmann/json before the game headers, whose one-letter macros it cannot stand.
#include "data/stand_ins.hpp"

#include <algorithm>
#include <array>
#include <format>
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

// What each kind's document claims: where it was read from, its pack's place in the load order, its rules, which of them it keeps, and
// what to call when that changes after its claim.
struct Claimed {
    std::string       kind;
    std::string       source;
    std::size_t       priority = 0;
    std::vector<Rule> rules;
    std::vector<bool> kept;
    Changed           changed;
};

std::mutex           g_lock;
std::vector<Claimed> g_claims; // in the order their claims were taken, a kind claiming again moved last

// Whether a's rule keeps a region b's overlaps: the later pack's, else (one pack's own documents, or the data's) the claim taken first.
bool Wins(const Claimed &a, const Claimed &b) {
    if (a.priority != b.priority) {
        return a.priority > b.priority;
    }
    return &a < &b; // g_claims holds the claims in the order they were taken
}

// What own's rule i loses to: the strongest claim stronger than own's with a kept rule overlapping it, and that rule's place; null if none.
std::pair<const Claimed *, std::size_t> Beaten(const Claimed &own, std::size_t i) {
    std::pair<const Claimed *, std::size_t> by{nullptr, 0};
    for (const Claimed &other : g_claims) {
        if (&other == &own || !Wins(other, own) || (by.first != nullptr && !Wins(other, *by.first))) {
            continue;
        }
        for (std::size_t j = 0; j < other.rules.size(); j++) {
            if (other.kept[j] && Overlap(other.rules[j], own.rules[i])) {
                by = {&other, j};
                break;
            }
        }
    }
    return by;
}

// Each kind's rules kept, the strongest claim first: a rule loses only to a rule kept by a stronger claim, so one left out itself takes
// nothing from a weaker one.
void Settle() {
    std::vector<Claimed *> order;
    for (Claimed &claim : g_claims) {
        claim.kept.assign(claim.rules.size(), false);
        order.push_back(&claim);
    }
    std::ranges::sort(order, [](const Claimed *a, const Claimed *b) { return Wins(*a, *b); });
    for (Claimed *own : order) {
        for (std::size_t i = 0; i < own->rules.size(); i++) {
            own->kept[i] = Beaten(*own, i).first == nullptr; // only claims before it in the order have kept anything yet
        }
    }
}

// Says each rule the claim just taken left out, once: every rule kept before it (its own counted as kept) and left out now, whichever claim
// beats it, so a rule left out by another one given back is said too. A rule given back stays said: claims are taken once, at start-up.
void Report(std::span<const std::vector<bool>> before) {
    for (std::size_t c = 0; c < g_claims.size(); c++) {
        const Claimed &loser = g_claims[c];
        for (std::size_t i = 0; i < loser.rules.size(); i++) {
            if (loser.kept[i] || (c < before.size() && i < before[c].size() && !before[c][i])) {
                continue;
            }
            const auto [keeper_claim, at] = Beaten(loser, i);
            if (keeper_claim == nullptr) {
                continue;
            }
            const Claimed              &keeper = *keeper_claim;
            const Rule                 &winning = keeper.rules[at];
            const Rule                 &lost = loser.rules[i];
            const std::array<float, 4> &r = lost.region;
            const std::string           part = std::format("{} region {}, {}, {}, {}", lost.picture, r[0], r[1], r[2], r[3]);
            const std::string           keeper_pack = platform::datapacks::PackOf(keeper.source);
            const std::string           loser_pack = platform::datapacks::PackOf(loser.source);
            if (!keeper_pack.empty() && !loser_pack.empty() && keeper_pack != loser_pack) {
                // Two packs: a conflict in the mod report, named by the document kept (the later pack's) as other conflicts are; each
                // one's model, the one kept last.
                const std::string message = std::format("{}: stands in for it, so {} ({}) has its rule left out", part, loser.source, loser.kind);
                std::println(stderr, "config: {}: {}", keeper.source, message);
                platform::mod_report::AddConflict(part, {.source = loser.source, .value = Json(lost.model).dump()},
                                                  {.source = keeper.source, .value = Json(winning.model).dump()}, message);
            } else if (!keeper_pack.empty() && loser_pack.empty()) {
                // A pack over the data's own: the pack's, as a pack's file is read in place of the data's. Said in the log only.
                std::println(stderr, "config: {}: {}: stands in for it in place of {} ({})", keeper.source, part, loser.source, loser.kind);
            } else {
                // One pack's own documents, or the data's: a problem, said on the document whose rule is left out.
                native_config::Report(loser.source, std::format("{}: left out, as {} ({}) stands in for it", part, keeper.source, keeper.kind));
            }
        }
    }
}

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

std::vector<bool> Claim(std::string_view kind, std::string_view source, std::span<const Rule> rules, Changed changed) {
    std::vector<std::pair<Changed, std::vector<bool>>> tell;
    std::vector<bool>                                  kept;
    {
        const std::scoped_lock guard(g_lock);
        // The others' rules kept before, to tell those that change; this kind's claim taken anew, so it goes after every claim standing.
        std::vector<std::pair<std::string, std::vector<bool>>> before;
        std::erase_if(g_claims, [&](const Claimed &claim) { return claim.kind == kind; });
        for (const Claimed &claim : g_claims) {
            before.emplace_back(claim.kind, claim.kept);
        }
        Claimed &own = g_claims.emplace_back(Claimed{.kind = std::string(kind),
                                                     .source = std::string(source),
                                                     .priority = source.empty() ? 0 : platform::datapacks::PriorityOf(source),
                                                     .rules = {rules.begin(), rules.end()},
                                                     .changed = std::move(changed)});
        Settle();
        // The new claim's rules counted as kept before: each it loses is said.
        std::vector<std::vector<bool>> was;
        for (const auto &[other, kept_before] : before) {
            was.push_back(kept_before);
        }
        was.emplace_back(own.rules.size(), true);
        Report(was);
        for (std::size_t i = 0; i < before.size(); i++) {
            if (g_claims[i].kept != before[i].second && g_claims[i].changed) {
                tell.emplace_back(g_claims[i].changed, g_claims[i].kept);
            }
        }
        kept = own.kept;
    }
    // Told outside the lock, so a kind may claim again from its callback.
    for (const auto &[call, now] : tell) {
        call(now);
    }
    return kept;
}

void ForgetClaims() {
    const std::scoped_lock guard(g_lock);
    g_claims.clear();
}

} // namespace dc::data::stand_ins
