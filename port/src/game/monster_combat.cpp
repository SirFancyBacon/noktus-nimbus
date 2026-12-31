#include "monster_combat.hpp"

#include <libvu0.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <format>
#include <fstream>
#include <map>
#include <optional>
#include <print>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include "action_events.hpp"
#include "character.hpp"
#include "combat/hits.hpp"
#include "combat/monsters.hpp"
#include "combat/trace.hpp"
#include "enemies/custom.hpp"
#include "enemies/species.hpp"
#include "frame.hpp"
#include "monstorunit.hpp"

namespace dc::game {

namespace monsters = combat::monsters;
using Json = nlohmann::json;

namespace {

// The monster table's entry of each of the floor's kinds, and of each monster which lists a document replaces.
std::array<int, 9>                 g_kind_entry = {-1, -1, -1, -1, -1, -1, -1, -1, -1};
std::array<std::array<bool, 4>, 16> g_replaced{};
std::array<int, 16>                g_entry{};
// The floor's own kinds, which spawns are drawn among; -1 for every kind (BtLoadMonstor sets it as the floor loads).
int g_drawn_kinds = -1;
std::array<std::array<std::uint32_t, 4>, 16> g_before{};

// Capsules' other ends by monster and slot (docs/COMBAT_ACTIONS.md, "Capsules"), the slots' own frames being their first: set only where
// a document's list fills the slot, which its script then leaves alone, and dropped as each monster starts and as it's released. An
// end is placed as the slot's own point is, as the monster is drawn; until then the slot tests as the sphere at its point, never as a
// capsule to an end not yet placed.
struct Ends {
    std::array<CFrame *, 16>      frame{};
    std::array<bool, 16>          placed{};
    std::array<sceVu0FVECTOR, 16> position{};
};
std::array<Ends, 16> g_attack_ends, g_body_ends;

// What a document's attack gives the slot it fills (combat/hits.hpp): its action, poise and stamina; dropped as each monster starts and
// as it's released, as the ends are. A slot its script filled has none.
struct AttackFrom {
    int   action = -1;
    float poise = 0.0f;
    float stamina = 0.0f;
};
std::array<std::array<AttackFrom, 16>, 16> g_attack_from{};

bool Checking() {
    static const bool on = [] {
        const char *value = std::getenv("DC_MONSTER_COMBAT_CHECK");
        return value != nullptr && std::string_view(value) == "1";
    }();
    return on;
}

// What the document puts in a monster's slots: its frames found, its windows placed on the model's timeline.
struct Placed {
    struct Attack {
        CFrame *frame;
        CFrame *capsule_end; // none for a sphere
        float   radius, start, end, angle;
        int     damage, flags, kind;
        int     action;
        float   poise, stamina;
    };
    struct Body {
        CFrame            *frame;
        CFrame            *capsule_end;
        float              radius, start, end;
        std::array<int, 6> taken;
    };
    struct Guard {
        float start, end;
    };
    struct Move {
        CFrame *frame;
        float   radius;
    };
    std::vector<Attack> attacks;
    std::vector<Body>   body;
    std::vector<Guard>  guard;
    std::vector<Move>   move;
};

std::array<Placed, 16> g_placed;

void Say(int entry, const std::string &line) {
    static std::set<std::string> said;
    const std::string            text = std::format("monster combat: {}: {}", enemies::SpeciesId(entry), line);
    if (said.insert(text).second) {
        std::println(stderr, "{}", text);
    }
}

CFrame *Frame(CCharacter &chara, const std::string &point, int entry) {
    std::string name = point;
    CFrame     *frame = chara.frame == nullptr ? nullptr : chara.frame->SearchFrame(name.data());
    if (frame == nullptr) {
        Say(entry, std::format("its model hasn't the point {}: no sphere", point));
    }
    return frame;
}

// A shape's frames: its point's, and a capsule's other end's (none for a sphere). A capsule whose model has only one of its ends is a
// sphere there, as a player's weapon's is; false where it has neither.
bool Frames(CCharacter &chara, const std::string &point, const std::string &end, int entry, CFrame *&frame, CFrame *&capsule_end) {
    frame = Frame(chara, point, entry);
    capsule_end = end.empty() ? nullptr : Frame(chara, end, entry);
    if (frame == nullptr) {
        std::swap(frame, capsule_end);
    }
    return frame != nullptr;
}

std::optional<float> Start(CCharacter &chara, int action, int entry) {
    const std::optional<float> start = ActionStart(chara, action);
    if (!start) {
        Say(entry, std::format("its model hasn't action {}: no sphere", action));
    }
    return start;
}

Placed Place(const monsters::Species &species, CCharacter &chara, int entry) {
    Placed out;
    if (species.attacks) {
        for (const monsters::Attack &attack : *species.attacks) {
            CFrame    *frame = nullptr;
            CFrame    *capsule_end = nullptr;
            const bool found = Frames(chara, attack.point, attack.end, entry, frame, capsule_end);
            const auto start = Start(chara, attack.action, entry);
            if (found && start) {
                out.attacks.push_back({frame, capsule_end, attack.radius, combat::Placed(*start, attack.after), combat::Placed(*start, attack.until),
                                       attack.angle, attack.damage, attack.flags, attack.kind, attack.action, attack.poise, attack.stamina});
            }
        }
    }
    if (species.body) {
        for (const monsters::Body &body : *species.body) {
            CFrame *frame = nullptr;
            CFrame *capsule_end = nullptr;
            if (!Frames(chara, body.point, body.end, entry, frame, capsule_end)) {
                continue;
            }
            if (!body.action) {
                out.body.push_back({frame, capsule_end, body.radius, 0.0f, 0.0f, body.damage_taken});
            } else if (const auto start = Start(chara, *body.action, entry)) {
                out.body.push_back({frame, capsule_end, body.radius, combat::Placed(*start, body.after), combat::Placed(*start, body.to), body.damage_taken});
            }
        }
    }
    if (species.guard) {
        for (const monsters::Guard &guard : *species.guard) {
            // Whole frames, as the game keeps a guard's window.
            if (const auto start = Start(chara, guard.action, entry)) {
                out.guard.push_back({static_cast<float>(static_cast<int>(*start) + guard.from), static_cast<float>(static_cast<int>(*start) + guard.to)});
            }
        }
    }
    if (species.move) {
        for (const monsters::Move &move : *species.move) {
            if (CFrame *frame = Frame(chara, move.point, entry)) {
                out.move.push_back({frame, move.radius});
            }
        }
    }
    return out;
}

// The action of the model's key table a window lies in: the narrowest holding it, the first of those; else the last starting at or before
// it (as the export places a script's windows); -1 for a model without a table.
int WindowAction(const CCharacter &chara, float start, float end) {
    const MOTION_INFO *keys = chara.motion_type.motion_info;
    if (keys == nullptr) {
        return -1;
    }
    int best = -1;
    int width = 0;
    int latest = -1;
    for (int i = 0; i < 256 && !(keys[i].start == -1 && keys[i].end == -1); i++) {
        if (static_cast<float>(keys[i].start) <= start && end <= static_cast<float>(keys[i].end) && (best < 0 || keys[i].end - keys[i].start < width)) {
            best = i;
            width = keys[i].end - keys[i].start;
        }
        if (static_cast<float>(keys[i].start) <= start && (latest < 0 || keys[i].start > keys[latest].start)) {
            latest = i;
        }
    }
    return best >= 0 ? best : latest;
}

// The slots in use of each list, as bits: to tell the slots a monster's start fills from those an earlier monster of its index left.
std::array<std::uint32_t, 4> InUse(const CMonstorUnit &unit, int m) {
    std::array<std::uint32_t, 4> out{};
    for (int i = 0; i < 16; i++) {
        out[0] |= unit.effect2[m].active[i] != 0 ? 1u << i : 0u;
        out[1] |= unit.effect[m].timer[i] != 0 ? 1u << i : 0u;
    }
    for (int i = 0; i < 3; i++) {
        out[2] |= unit.guard[m].active[i] != 0 ? 1u << i : 0u;
    }
    for (int i = 0; i < 12; i++) {
        out[3] |= unit.effect3[m].timer[i] != 0 ? 1u << i : 0u;
    }
    return out;
}

// The document's lists put in as the script's calls would have: each in the first free slot, none where none is free; what an earlier
// monster of the index left stays, as it does for a script.
void Install(CMonstorUnit &unit, int m, const std::array<bool, 4> &replaced, const Placed &placed) {
    if (replaced[0]) {
        MONSTOR_EFFECT_STATE2 &state = unit.effect2[m];
        for (const Placed::Attack &attack : placed.attacks) {
            const auto *free = std::ranges::find(state.active, 0);
            if (free == std::end(state.active)) {
                break;
            }
            const auto i = static_cast<std::size_t>(free - std::begin(state.active));
            state.active[i] = 1;
            state.frame[i] = attack.frame;
            g_attack_ends[static_cast<std::size_t>(m)].frame[i] = attack.capsule_end;
            g_attack_ends[static_cast<std::size_t>(m)].placed[i] = false;
            state.radius[i] = attack.radius;
            state.motion_start[i] = attack.start;
            state.motion_end[i] = attack.end;
            state.damage[i] = attack.damage;
            state.flags[i] = attack.flags;
            state.kind[i] = attack.kind;
            state.angle[i] = attack.angle;
            state.last_slot = static_cast<s32>(i);
            g_attack_from[static_cast<std::size_t>(m)][i] = {attack.action, attack.poise, attack.stamina};
        }
    }
    if (replaced[1]) {
        MONSTOR_EFFECT_STATE &state = unit.effect[m];
        for (const Placed::Body &body : placed.body) {
            const auto *free = std::ranges::find(state.timer, 0);
            if (free == std::end(state.timer)) {
                break;
            }
            const auto i = static_cast<std::size_t>(free - std::begin(state.timer));
            state.timer[i] = 1;
            state.frame[i] = body.frame;
            g_body_ends[static_cast<std::size_t>(m)].frame[i] = body.capsule_end;
            g_body_ends[static_cast<std::size_t>(m)].placed[i] = false;
            state.radius[i] = body.radius;
            state.motion_start[i] = body.start;
            state.motion_end[i] = body.end;
            for (int j = 0; j < 5; j++) {
                state.body_parameter[i][j] = 100;
            }
            for (int j = 0; j < 6; j++) {
                state.parameter[i][j] = body.taken[static_cast<std::size_t>(j)];
            }
        }
    }
    if (replaced[2]) {
        MONSTOR_GUARD_WINDOW &state = unit.guard[m];
        for (const Placed::Guard &guard : placed.guard) {
            const auto *free = std::ranges::find(state.active, 0);
            if (free == std::end(state.active)) {
                break;
            }
            const auto i = static_cast<std::size_t>(free - std::begin(state.active));
            state.active[i] = 1;
            state.motion_start[i] = guard.start;
            state.motion_end[i] = guard.end;
        }
    }
    if (replaced[3]) {
        MONSTOR_EFFECT_STATE3 &state = unit.effect3[m];
        for (const Placed::Move &move : placed.move) {
            const auto *free = std::ranges::find(state.timer, 0);
            if (free == std::end(state.timer)) {
                break;
            }
            const auto i = static_cast<std::size_t>(free - std::begin(state.timer));
            state.timer[i] = 1;
            state.frame[i] = move.frame;
            state.radius[i] = move.radius;
            state.count++;
        }
    }
}

// What the script's start set (the slots it filled, not those left from before) against what the document would, in order.
void Compare(CMonstorUnit &unit, int m, int entry, const monsters::Species &species, const Placed &placed, const std::array<std::uint32_t, 4> &before) {
    std::vector<std::string> differences;
    const auto               filled = [&](int list, int count) {
        std::vector<int> slots;
        const std::uint32_t now = InUse(unit, m)[static_cast<std::size_t>(list)];
        for (int i = 0; i < count; i++) {
            if ((now & ~before[static_cast<std::size_t>(list)]) & (1u << i)) {
                slots.push_back(i);
            }
        }
        return slots;
    };
    // What Install would fit: the document's list cut to the slots free before the start ran.
    const auto fits = [&](int list, int count, std::size_t placed_count) {
        const auto taken = static_cast<std::size_t>(std::popcount(before[static_cast<std::size_t>(list)]));
        return std::min(placed_count, static_cast<std::size_t>(count) - std::min(taken, static_cast<std::size_t>(count)));
    };
    const auto report = [&](const char *list, std::size_t script, std::size_t document, bool same) {
        if (!same) {
            differences.push_back(std::format("{} ({} by its script, {} by the document)", list, script, document));
        }
    };
    if (species.attacks) {
        const std::vector<int>       slots = filled(0, 16);
        const MONSTOR_EFFECT_STATE2 &state = unit.effect2[m];
        bool                         same = slots.size() == fits(0, 16, placed.attacks.size());
        for (std::size_t i = 0; same && i < slots.size(); i++) {
            const int             s = slots[i];
            const Placed::Attack &a = placed.attacks[i];
            same = a.capsule_end == nullptr && state.frame[s] == a.frame && state.radius[s] == a.radius && state.motion_start[s] == a.start && state.motion_end[s] == a.end &&
                   state.damage[s] == a.damage && state.flags[s] == a.flags && state.kind[s] == a.kind && state.angle[s] == a.angle;
        }
        report("attacks", slots.size(), placed.attacks.size(), same);
    }
    if (species.body) {
        const std::vector<int>      slots = filled(1, 16);
        const MONSTOR_EFFECT_STATE &state = unit.effect[m];
        bool                        same = slots.size() == fits(1, 16, placed.body.size());
        for (std::size_t i = 0; same && i < slots.size(); i++) {
            const int           s = slots[i];
            const Placed::Body &b = placed.body[i];
            same = b.capsule_end == nullptr && state.frame[s] == b.frame && state.radius[s] == b.radius && state.motion_start[s] == b.start && state.motion_end[s] == b.end;
            for (int j = 0; same && j < 6; j++) {
                same = state.parameter[s][j] == b.taken[static_cast<std::size_t>(j)];
            }
        }
        report("body", slots.size(), placed.body.size(), same);
    }
    if (species.guard) {
        const std::vector<int> slots = filled(2, 3);
        bool                   same = slots.size() == fits(2, 3, placed.guard.size());
        for (std::size_t i = 0; same && i < slots.size(); i++) {
            same = unit.guard[m].motion_start[slots[i]] == placed.guard[i].start && unit.guard[m].motion_end[slots[i]] == placed.guard[i].end;
        }
        report("guard", slots.size(), placed.guard.size(), same);
    }
    if (species.move) {
        const std::vector<int> slots = filled(3, 12);
        bool                   same = slots.size() == fits(3, 12, placed.move.size());
        for (std::size_t i = 0; same && i < slots.size(); i++) {
            same = unit.effect3[m].frame[slots[i]] == placed.move[i].frame && unit.effect3[m].radius[slots[i]] == placed.move[i].radius;
        }
        report("move", slots.size(), placed.move.size(), same);
    }
    std::string line = differences.empty() ? "the same as its script's" : "differs from its script's:";
    for (const std::string &difference : differences) {
        line += " " + difference;
    }
    std::println(stderr, "monster combat: {} (monster {}): {}", enemies::SpeciesId(entry), m, line);
}

// DC_COMBAT_TRACE: a monster's spheres as it starts, slot by slot, whoever set them: to compare a document's with its script's.
void Trace(CMonstorUnit &unit, int m, int entry) {
    std::string line = std::format("monster {} {} spheres:", m, enemies::SpeciesId(entry));
    const auto  name = [](const CFrame *frame) { return frame == nullptr ? std::string("-") : std::string(frame->name, strnlen(frame->name, sizeof frame->name)); };
    // A capsule's other end; nothing for a sphere, so a trace of spheres reads as before.
    const auto to = [&](const CFrame *frame) { return frame == nullptr ? std::string() : " to " + name(frame); };
    const MONSTOR_EFFECT_STATE2 &attacks = unit.effect2[m];
    for (int i = 0; i < 16; i++) {
        if (attacks.active[i] != 0) {
            line += std::format(" attack {} {}{} r {:.9g} ({:.9g} {:.9g}) damage {} flags {} kind {} angle {:.9g};", i, name(attacks.frame[i]),
                                to(g_attack_ends[static_cast<std::size_t>(m)].frame[i]), attacks.radius[i], attacks.motion_start[i],
                                attacks.motion_end[i], attacks.damage[i], attacks.flags[i], attacks.kind[i], attacks.angle[i]);
        }
    }
    const MONSTOR_EFFECT_STATE &body = unit.effect[m];
    for (int i = 0; i < 16; i++) {
        if (body.timer[i] != 0) {
            line += std::format(" body {} {}{} r {:.9g} ({:.9g} {:.9g}) taken {} {} {} {} {} {};", i, name(body.frame[i]),
                                to(g_body_ends[static_cast<std::size_t>(m)].frame[i]), body.radius[i], body.motion_start[i], body.motion_end[i],
                                body.parameter[i][0], body.parameter[i][1], body.parameter[i][2], body.parameter[i][3], body.parameter[i][4],
                                body.parameter[i][5]);
        }
    }
    for (int i = 0; i < 3; i++) {
        if (unit.guard[m].active[i] != 0) {
            line += std::format(" guard {} ({:.9g} {:.9g});", i, unit.guard[m].motion_start[i], unit.guard[m].motion_end[i]);
        }
    }
    for (int i = 0; i < 12; i++) {
        if (unit.effect3[m].timer[i] != 0) {
            line += std::format(" move {} {} r {:.9g};", i, name(unit.effect3[m].frame[i]), unit.effect3[m].radius[i]);
        }
    }
    line += std::format(" moves {}", unit.effect3[m].count);
    combat::trace::Say(line);
}

} // namespace

int MonsterCombatSpecies(int monster) {
    return monster >= 0 && monster < 16 ? g_entry[static_cast<std::size_t>(monster)] : -1;
}

int MonsterCombatKindSpecies(int slot) {
    return slot >= 0 && slot < 9 ? g_kind_entry[static_cast<std::size_t>(slot)] : -1;
}

void MonsterCombatSetDrawnKinds(int count) {
    g_drawn_kinds = count;
}

int MonsterCombatDrawnKinds(int loaded) {
    return g_drawn_kinds > 0 && g_drawn_kinds < loaded ? g_drawn_kinds : loaded;
}

int MonsterCombatEliteKind(int kind, int loaded) {
    const int species = MonsterCombatKindSpecies(kind);
    if (species < 0) {
        return kind;
    }
    // Its elites the floor loaded, each with its kind.
    std::vector<std::pair<int, int>> loaded_elites;
    for (const enemies::Elite &elite : enemies::ElitesOf(species)) {
        for (int other = 0; other < std::min(loaded, 9); other++) {
            if (other != kind && MonsterCombatKindSpecies(other) == elite.entry) {
                loaded_elites.emplace_back(other, elite.chance);
                break;
            }
        }
    }
    if (loaded_elites.empty()) {
        return kind;
    }
    // One roll from 0 to 99 against their chances in turn, as the game rolls its percentages.
    const int roll = static_cast<int>(100.0f * static_cast<float>(rand()) / 2147483648.0f);
    int       reach = 0;
    for (const auto &[elite_kind, chance] : loaded_elites) {
        reach += chance;
        if (roll < reach) {
            return elite_kind;
        }
    }
    return kind;
}

void MonsterCombatNoteKind(int slot, int entry) {
    if (slot >= 0 && slot < 9) {
        g_kind_entry[static_cast<std::size_t>(slot)] = entry;
    }
}

void MonsterCombatBeforeSetup(CMonstorUnit &unit, int monster, int slot) {
    if (monster < 0 || monster >= 16) {
        return;
    }
    const auto index = static_cast<std::size_t>(monster);
    const int  entry = slot >= 0 && slot < 9 ? g_kind_entry[static_cast<std::size_t>(slot)] : -1;
    g_entry[index] = entry;
    g_before[index] = InUse(unit, monster);
    g_replaced[index] = {};
    g_attack_ends[index] = {};
    g_body_ends[index] = {};
    g_attack_from[index] = {};
    const monsters::Species *species = monsters::Find(entry);
    if (species == nullptr) {
        return;
    }
    // Placed now, the model in place: a list none of whose entries places (a point or action its model hasn't) leaves the script's, so a
    // typo doesn't leave a monster that can't be hit or can't hit.
    g_placed[index] = Place(*species, unit.chara[monster][0], entry);
    const Placed &placed = g_placed[index];
    const auto    keep = [&](const auto &list, std::size_t count, const char *name) {
        if (!list) {
            return false;
        }
        if (!list->empty() && count == 0) {
            Say(entry, std::format("none of its {} places on its model: its script's kept", name));
            return false;
        }
        return true;
    };
    // Checking lets the script set them all, to compare with.
    if (!Checking()) {
        g_replaced[index] = {keep(species->attacks, placed.attacks.size(), "attacks"), keep(species->body, placed.body.size(), "body spheres"),
                             keep(species->guard, placed.guard.size(), "guard windows"), keep(species->move, placed.move.size(), "move spheres")};
    }
}

void MonsterCombatAfterSetup(CMonstorUnit &unit, int monster) {
    if (monster < 0 || monster >= 16) {
        return;
    }
    const auto               index = static_cast<std::size_t>(monster);
    const int                entry = g_entry[index];
    const monsters::Species *species = monsters::Find(entry);
    if (species != nullptr) {
        if (Checking()) {
            Compare(unit, monster, entry, *species, g_placed[index], g_before[index]);
        } else {
            Install(unit, monster, g_replaced[index], g_placed[index]);
        }
    }
    if (combat::trace::On()) {
        Trace(unit, monster, entry);
    }
}

void MonsterCombatPlaceEnds(CMonstorUnit &unit, int monster) {
    if (monster < 0 || monster >= 16) {
        return;
    }
    const auto    index = static_cast<std::size_t>(monster);
    sceVu0FVECTOR origin = {0.0f, 0.0f, 0.0f, 1.0f};
    for (std::size_t i = 0; i < 16; i++) {
        if (CFrame *end = g_body_ends[index].frame[i]; end != nullptr && unit.effect[monster].timer[i] != 0) {
            end->GetWorldPosition(g_body_ends[index].position[i], origin);
            g_body_ends[index].placed[i] = true;
        }
        if (CFrame *end = g_attack_ends[index].frame[i]; end != nullptr && unit.effect2[monster].active[i] != 0) {
            end->GetWorldPosition(g_attack_ends[index].position[i], origin);
            g_attack_ends[index].placed[i] = true;
        }
    }
}

const float *MonsterCombatBodyEnd(int monster, int slot) {
    if (monster < 0 || monster >= 16 || slot < 0 || slot >= 16) {
        return nullptr;
    }
    const Ends &ends = g_body_ends[static_cast<std::size_t>(monster)];
    return ends.frame[static_cast<std::size_t>(slot)] != nullptr && ends.placed[static_cast<std::size_t>(slot)] ? ends.position[static_cast<std::size_t>(slot)]
                                                                                                                 : nullptr;
}

const float *MonsterCombatAttackEnd(int monster, int slot) {
    if (monster < 0 || monster >= 16 || slot < 0 || slot >= 16) {
        return nullptr;
    }
    const Ends &ends = g_attack_ends[static_cast<std::size_t>(monster)];
    return ends.frame[static_cast<std::size_t>(slot)] != nullptr && ends.placed[static_cast<std::size_t>(slot)] ? ends.position[static_cast<std::size_t>(slot)]
                                                                                                                   : nullptr;
}

void MonsterCombatReleased(int monster) {
    if (monster >= 0 && monster < 16) {
        g_attack_ends[static_cast<std::size_t>(monster)] = {};
        g_body_ends[static_cast<std::size_t>(monster)] = {};
        g_attack_from[static_cast<std::size_t>(monster)] = {};
    }
}

void MonsterCombatDescribeAttack(CMonstorUnit &unit, int monster, int sphere, int record) {
    if (monster < 0 || monster >= 16 || sphere < 0 || sphere >= 16 || record < 0) {
        return;
    }
    const MONSTOR_EFFECT_STATE2 &state = unit.effect2[monster];
    const AttackFrom            &from = g_attack_from[static_cast<std::size_t>(monster)][static_cast<std::size_t>(sphere)];
    std::string                  point;
    if (const CFrame *frame = state.frame[sphere]; frame != nullptr) {
        // The frame's name without the flags after its "__".
        const std::string_view name(frame->name, strnlen(frame->name, sizeof(frame->name)));
        point = std::string(name.substr(0, name.find("__")));
    }
    int action = from.action;
    if (action < 0) {
        action = WindowAction(unit.chara[monster][0], state.motion_start[sphere], state.motion_end[sphere]);
    }
    combat::hits::Describe(record, {.attacker = combat::hits::Attacker::Monster,
                                    .who = monster,
                                    .move = combat::hits::Move::Attack,
                                    .action = action,
                                    .species = g_entry[static_cast<std::size_t>(monster)],
                                    .sphere = sphere,
                                    .point = std::move(point),
                                    .poise = from.poise,
                                    .stamina = from.stamina});
}

void MonsterCombatDescribeShot(int monster, int record) {
    if (monster < 0 || monster >= 16) {
        return;
    }
    combat::hits::Describe(record, {.attacker = combat::hits::Attacker::Monster,
                                    .who = monster,
                                    .move = combat::hits::Move::Shot,
                                    .species = g_entry[static_cast<std::size_t>(monster)]});
}

bool MonsterCombatReplaced(int monster, MonsterList list) {
    return monster >= 0 && monster < 16 && g_replaced[static_cast<std::size_t>(monster)][static_cast<std::size_t>(list)];
}

bool ExportMonsterCombat(const std::filesystem::path &file) {
    std::vector<monsters::SpeciesFiles> species;
    for (int entry = 0; entry < static_cast<int>(std::size(MonstorTable)); entry++) {
        species.push_back({enemies::SpeciesId(entry), MonstorTable[entry].model_name[0], MonstorTable[entry].script_name});
    }
    return monsters::Export(species, file);
}

} // namespace dc::game
