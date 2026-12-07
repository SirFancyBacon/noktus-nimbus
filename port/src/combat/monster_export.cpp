#include "combat/monsters.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <format>
#include <fstream>
#include <print>
#include <string>
#include <vector>

#include "combat/actions.hpp"
#include "data/data_read.hpp"
#include "model_scripts.hpp"

namespace dc::combat::monsters {

using Json = nlohmann::json;

namespace {

struct Key {
    std::string name;
    float       first = 0.0f;
    float       second = 0.0f;
};

// A model's key table from its converted configuration (dun/monstor/<model>.game.json): each action's name, first and last frames.
std::vector<Key> KeyTable(const std::string &model) {
    std::vector<std::uint8_t> bytes;
    std::vector<Key>          keys;
    if (!data::DataReadReadFile(std::format("dun/monstor/{}.game.json", model), bytes)) {
        return keys;
    }
    const Json document = Json::parse(bytes.begin(), bytes.end(), nullptr, false);
    if (document.is_discarded()) {
        return keys;
    }
    // The profile the game reads (SetupBaseModel: info.cfg); a model's pack may hold others.
    const Json &profiles = document.value("profiles", Json::object());
    if (!profiles.is_object() || !profiles.contains("info")) {
        return keys;
    }
    for (const Json &command : profiles["info"].value("commands", Json::array())) {
        if (command.value("command", "") == "KEY" && command.contains("args") && command["args"].size() >= 3) {
            const float start = command["args"][1].value("value", 0.0f);
            const float end = command["args"][2].value("value", 0.0f);
            if (start == -1.0f && end == -1.0f) {
                break;
            }
            keys.push_back({command["args"][0].value("value", std::string()), start, end});
        }
    }
    return keys;
}

// The action a window of the timeline lies in: the narrowest that holds it, the first of those; else the last starting at or before it.
int ActionOf(const std::vector<Key> &keys, float start, float end) {
    int   best = -1;
    float width = 0.0f;
    for (std::size_t i = 0; i < keys.size(); i++) {
        if (keys[i].first <= start && end <= keys[i].second && (best < 0 || keys[i].second - keys[i].first < width)) {
            best = static_cast<int>(i);
            width = keys[i].second - keys[i].first;
        }
    }
    if (best >= 0) {
        return best;
    }
    for (std::size_t i = 0; i < keys.size(); i++) {
        if (keys[i].first <= start && (best < 0 || keys[i].first > keys[static_cast<std::size_t>(best)].first)) {
            best = static_cast<int>(i);
        }
    }
    return std::max(best, 0);
}

// A frame from an action's first, as short as it can be written and still be placed back on the same float.
double Relative(float frame, float start) {
    for (int digits = 1; digits <= 17; digits++) {
        std::array<char, 64> text{};
        std::snprintf(text.data(), text.size(), "%.*g", digits, static_cast<double>(frame) - static_cast<double>(start));
        const double value = std::strtod(text.data(), nullptr);
        if (combat::Placed(start, value) == frame) {
            return value;
        }
    }
    return static_cast<double>(frame) - static_cast<double>(start);
}

float AsFloat(const noktus::convert::ScriptConstant &value) {
    return value.kind == noktus::convert::ScriptConstant::Kind::Integer ? static_cast<float>(value.integer) : value.number;
}

int AsInt(const noktus::convert::ScriptConstant &value) {
    return value.kind == noktus::convert::ScriptConstant::Kind::Float ? static_cast<int>(value.number) : value.integer;
}

constexpr std::int32_t kBodyCol = 130, kDmgCol = 131, kDmgPara = 132, kBodyColPara = 134, kMovCol = 136, kGuardFrame = 244;

} // namespace

bool Export(std::span<const SpeciesFiles> species_files, const std::filesystem::path &file) {
    using noktus::convert::ScriptConstant;
    Json all = Json::object();
    for (const SpeciesFiles &files : species_files) {
        const std::string        &id = files.id;
        std::vector<std::uint8_t> script;
        if (!data::DataReadReadFile(std::format("dun/monstor/{}.stb", files.script), script)) {
            std::println(stderr, "export: {}: no script dun/monstor/{}.stb", id, files.script);
            continue;
        }
        noktus::convert::ExtensionCalls calls;
        try {
            calls = noktus::convert::ProgramExtensionCalls(script, {kBodyCol, kDmgCol, kDmgPara, kBodyColPara, kMovCol, kGuardFrame});
        } catch (const std::exception &error) {
            std::println(stderr, "export: {}: its script can't be read: {}", id, error.what());
            continue;
        }
        if (calls.branched.contains(1)) {
            std::println(stderr, "export: {}: its start branches; check its spheres with DC_MONSTER_COMBAT_CHECK=1", id);
        }
        const auto keys = KeyTable(files.model);
        const auto action = [&](float start, float end) { return ActionOf(keys, start, end); };
        const auto name = [&](int number) { return keys.empty() ? std::string() : keys[static_cast<std::size_t>(number)].name; };
        Species species{.attacks = std::vector<Attack>{}, .body = std::vector<Body>{},
                                  .guard = std::vector<Guard>{}, .move = std::vector<Move>{}};
        Attack *last_attack = nullptr;
        Body   *last_body = nullptr;
        // The start's calls first, then the others' (retail: two of c17a's AI's body spheres), once each.
        for (const bool start_only : {true, false}) {
            for (const auto &call : calls.calls) {
                if ((call.program == 1) != start_only) {
                    continue;
                }
                const auto known = [&](std::size_t from) {
                    for (std::size_t i = from; i < call.args.size(); i++) {
                        if (call.args[i].kind == ScriptConstant::Kind::Unknown) {
                            return false;
                        }
                    }
                    return true;
                };
                if (!known(0)) {
                    std::println(stderr, "export: {}: program {} calls {} with an argument worked out as it runs: left out", id, call.program, call.extension);
                    continue;
                }
                const auto &a = call.args;
                if (!start_only) {
                    std::println(stderr, "export: {}: program {} sets spheres as it runs ({}); written as if its start did", id, call.program, call.extension);
                }
                if (call.extension == kDmgCol && a.size() == 4 && a[0].kind == ScriptConstant::Kind::String) {
                    if (species.attacks->size() == kMostAttacks) {
                        continue; // no free slot: the next parameters change the last, as the game's do
                    }
                    const float start = AsFloat(a[2]);
                    const float end = AsFloat(a[3]);
                    const int   number = action(start, end);
                    const float first = keys.empty() ? 0.0f : keys[static_cast<std::size_t>(number)].first;
                    species.attacks->push_back({.action = number, .name = name(number), .after = Relative(start, first), .until = Relative(end, first),
                                                .point = a[0].text, .radius = AsFloat(a[1])});
                    last_attack = &species.attacks->back();
                } else if (call.extension == kDmgPara && (a.size() == 3 || a.size() == 4) && last_attack != nullptr) {
                    last_attack->damage = AsInt(a[0]);
                    last_attack->flags = AsInt(a[1]);
                    last_attack->kind = AsInt(a[2]);
                    last_attack->angle = last_attack->kind == 3 && a.size() == 4 ? AsFloat(a[3]) : 0.0f;
                } else if (call.extension == kBodyCol && a.size() >= 2 && a[0].kind == ScriptConstant::Kind::String) {
                    if (species.body->size() == kMostBody) {
                        continue; // as above
                    }
                    Body body{.point = a[0].text, .radius = AsFloat(a[1])};
                    const float start = a.size() == 4 ? AsFloat(a[2]) : 0.0f;
                    const float end = a.size() == 4 ? AsFloat(a[3]) : 0.0f;
                    // A window from 0 is the game's "always".
                    if (start != 0.0f) {
                        const int number = action(start, end);
                        const float first = keys.empty() ? 0.0f : keys[static_cast<std::size_t>(number)].first;
                        body.action = number;
                        body.name = name(number);
                        body.after = Relative(start, first);
                        body.to = Relative(end, first);
                    }
                    species.body->push_back(std::move(body));
                    last_body = &species.body->back();
                } else if (call.extension == kBodyColPara && a.size() == 2 && last_body != nullptr) {
                    const int parameter = AsInt(a[0]);
                    if (parameter >= 10 && parameter < 16) {
                        last_body->damage_taken[static_cast<std::size_t>(parameter - 10)] = AsInt(a[1]);
                    } else {
                        std::println(stderr, "export: {}: body parameter {} isn't one the game reads: left out", id, parameter);
                    }
                } else if (call.extension == kGuardFrame && a.size() == 2 && species.guard->size() < kMostGuards) {
                    const int start = static_cast<int>(AsFloat(a[0]));
                    const int end = static_cast<int>(AsFloat(a[1]));
                    const int number = action(static_cast<float>(start), static_cast<float>(end));
                    const int first = keys.empty() ? 0 : static_cast<int>(keys[static_cast<std::size_t>(number)].first);
                    species.guard->push_back({.action = number, .name = name(number), .from = start - first, .to = end - first});
                } else if (call.extension == kMovCol && a.size() == 2 && a[0].kind == ScriptConstant::Kind::String &&
                           species.move->size() < kMostMoves) {
                    species.move->push_back({a[0].text, AsFloat(a[1])});
                }
            }
        }
        // Windows count from the model's actions: without its key table they can't be placed.
        if (keys.empty() && (!species.attacks->empty() || !species.guard->empty() ||
                             std::ranges::any_of(*species.body, [](const Body &body) { return body.action.has_value(); }))) {
            std::println(stderr, "export: {}: its model {} has no key table to count its spheres' frames from: left out", id, files.model);
            continue;
        }
        Json entry = ToJson(species);
        // What the game would refuse (a number past what a document may hold) is said and left out, not the whole document refused.
        const Json one = {{"schema_version", 2}, {"kind", "combat_monsters"}, {"monsters", {{id, entry}}}};
        if (std::string why; !LoadMonstersText(one.dump(), &why)) {
            std::println(stderr, "export: {}: {}: left out", id, why);
            continue;
        }
        all[id] = std::move(entry);
    }
    const Json document = {{"schema_version", 2}, {"kind", "combat_monsters"}, {"monsters", std::move(all)}};
    std::ofstream out(file, std::ios::binary);
    out << document.dump(2) << '\n';
    if (!out) {
        std::println(stderr, "export: can't write {}", file.string());
        return false;
    }
    std::println(stderr, "export: {} species' spheres written to {}", document["monsters"].size(), file.string());
    return true;
}

} // namespace dc::combat::monsters
