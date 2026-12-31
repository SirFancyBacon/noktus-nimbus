#include "combat/hits.hpp"

#include <array>
#include <format>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace dc::combat::hits {

namespace {

constexpr std::array<std::string_view, 10> kMoveNames = {"", "combo", "finisher", "charged", "special", "shot", "thrown", "blast", "trap", "attack"};

std::array<Hit, kSlots>                          g_hits;
std::optional<Hit>                               g_firing;
std::map<std::pair<const void *, int>, Hit>      g_carried;

} // namespace

std::string_view MoveName(Move move) {
    return kMoveNames[static_cast<std::size_t>(move)];
}

std::optional<Move> MoveNamed(std::string_view name) {
    for (std::size_t i = 1; i < kMoveNames.size(); i++) {
        if (kMoveNames[i] == name) {
            return static_cast<Move>(i);
        }
    }
    return std::nullopt;
}

MoveStep RetailMove(Character character, int action, bool aimed) {
    switch (character) {
        case Character::Toan:
            if (action >= 36 && action <= 39) {
                return {Move::Combo, action - 35};
            }
            if (action == 40) {
                return {Move::Finisher, 5};
            }
            if (action == 3) {
                return {Move::Charged, 1};
            }
            if (action == 24) {
                return {Move::Charged, 2};
            }
            break;
        case Character::Xiao:
            if (action == 13) {
                return {Move::Shot, 0};
            }
            break;
        case Character::Goro:
            if (action == 36) {
                return {Move::Combo, 1};
            }
            if (action == 14) {
                return {Move::Charged, 1};
            }
            break;
        case Character::Ruby:
            if (action == 11) {
                return {Move::Shot, 0};
            }
            if (action == 16) {
                return {Move::Charged, 1};
            }
            break;
        case Character::Ungaga:
            if (action == 37 || action == 38) {
                return {Move::Combo, action - 36};
            }
            if (action == 39) {
                return {Move::Finisher, 3};
            }
            if (action == 14) {
                return {Move::Charged, 1};
            }
            break;
        case Character::Osmond:
            break;
    }
    (void)aimed;
    return {};
}

Hit FromEvent(Character character, bool aimed, const Event &event, std::string_view point) {
    const MoveStep retail = RetailMove(character, event.action, aimed);
    const std::vector<Event> &track = Events(character, aimed);
    const auto place = !track.empty() && &event >= track.data() && &event < track.data() + track.size() ? static_cast<int>(&event - track.data()) : -1;
    return {.attacker = Attacker::Character,
            .who = static_cast<int>(character),
            .move = event.move.empty() ? retail.move : MoveNamed(event.move).value_or(Move::Unknown),
            .step = event.step.value_or(event.move.empty() ? retail.step : 0),
            .action = event.action,
            .aimed = aimed,
            .event = place,
            .point = std::string(point),
            .poise = event.poise,
            .stamina = event.stamina};
}

void Reset(int slot) {
    if (slot >= 0 && slot < kSlots) {
        g_hits[static_cast<std::size_t>(slot)] = {};
    }
}

void Describe(int slot, Hit hit) {
    if (slot >= 0 && slot < kSlots) {
        g_hits[static_cast<std::size_t>(slot)] = std::move(hit);
    }
}

const Hit *Find(int slot) {
    return slot >= 0 && slot < kSlots ? &g_hits[static_cast<std::size_t>(slot)] : nullptr;
}

void Clear() {
    g_hits.fill({});
    g_firing.reset();
    g_carried.clear();
}

void BeginFiring(const Hit &hit) {
    g_firing = hit;
}

void EndFiring() {
    g_firing.reset();
}

void Load(const void *shooter, int slot) {
    if (g_firing) {
        g_carried[{shooter, slot}] = *g_firing;
    } else {
        g_carried.erase({shooter, slot});
    }
}

const Hit *Carried(const void *shooter, int slot) {
    const auto found = g_carried.find({shooter, slot});
    return found != g_carried.end() ? &found->second : nullptr;
}

std::string_view CharacterTitle(int character) {
    static constexpr std::array<std::string_view, 6> kTitles = {"Toan", "Xiao", "Goro", "Ruby", "Ungaga", "Osmond"};
    return character >= 0 && character < 6 ? kTitles[static_cast<std::size_t>(character)] : std::string_view("someone");
}

std::string Name(const Hit &hit) {
    std::string name;
    switch (hit.attacker) {
        case Attacker::None:
            return "an undescribed hit";
        case Attacker::Character:
            name = std::string(CharacterTitle(hit.who));
            break;
        case Attacker::Monster:
            name = std::format("monster {}", hit.who);
            break;
        case Attacker::Item:
            name = "item";
            break;
        case Attacker::Bomb:
            name = "bomb";
            break;
        case Attacker::Floor:
            name = "floor";
            break;
    }
    if (hit.move != Move::Unknown) {
        name += std::format(" {}", MoveName(hit.move));
    }
    if (hit.step > 0) {
        name += std::format(" {}", hit.step);
    }
    if (hit.action >= 0) {
        name += std::format(" (action {}{}{})", hit.action, hit.aimed ? " aimed" : "", hit.point.empty() ? "" : ", " + hit.point);
    }
    if (hit.poise != 0.0f || hit.stamina != 0.0f) {
        name += std::format(", poise {:g}, stamina {:g}", hit.poise, hit.stamina);
    }
    return name;
}

} // namespace dc::combat::hits
