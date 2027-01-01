#include "script/attach.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <filesystem>
#include <format>
#include <stdexcept>
#include <string>

#include "dialog/hooks.hpp"
#include "enemies/species.hpp"
#include "fishing/framework.hpp"
#include "item/framework.hpp"
#include "platform/datapacks.hpp"
#include "platform/native_config.hpp"
#include "platform/vfs.hpp"
#include "tags/tags.hpp"
#include "world/ids.hpp"

namespace dc::script {

namespace {

namespace native_config = platform::native_config;
using Json = native_config::Json;

constexpr native_config::Kind kKind{.name = "script_attach"};
constexpr std::string_view    kFolder = "scripts";

constexpr std::array kHandlers = {
    AttachHandler{.of = Of::Item, .name = "on_picked_up", .event = Event::ItemPickedUp, .routed_by = "item"},
    AttachHandler{.of = Of::Item, .name = "on_used", .event = Event::ItemUsed, .routed_by = "item"},
    AttachHandler{.of = Of::Species, .name = "on_spawned", .event = Event::EnemySpawned, .routed_by = "species"},
    AttachHandler{.of = Of::Species, .name = "on_hit", .event = Event::EnemyHit, .routed_by = "species"},
    AttachHandler{.of = Of::Species, .name = "on_defeated", .event = Event::EnemyDefeated, .routed_by = "species"},
    AttachHandler{.of = Of::Dungeon, .name = "on_entered", .event = Event::SceneEntered, .routed_by = "dungeon"},
    AttachHandler{.of = Of::Dungeon, .name = "on_generated", .event = Event::DungeonGenerated, .routed_by = "dungeon"},
    AttachHandler{.of = Of::Dungeon, .name = "on_floor_entered", .event = Event::FloorEntered, .routed_by = "dungeon"},
    AttachHandler{.of = Of::Town, .name = "on_entered", .event = Event::SceneEntered, .routed_by = "town"},
    AttachHandler{.of = Of::Town, .name = "on_talk", .event = Event::NpcTalk, .routed_by = "town"},
    AttachHandler{.of = Of::Town, .name = "on_event_started", .event = Event::TownEventStarted, .routed_by = "town"},
    AttachHandler{.of = Of::Fish, .name = "on_caught", .event = Event::FishingCaught, .routed_by = "species"},
    AttachHandler{.of = Of::Fish, .name = "on_lost", .event = Event::FishingLost, .routed_by = "species"},
    AttachHandler{.of = Of::Villager, .name = "on_talk", .event = Event::NpcTalk, .routed_by = "town", .also_by = "villager"},
    AttachHandler{.of = Of::Villager, .name = "on_event_started", .event = Event::TownEventStarted, .routed_by = "town", .also_by = "villager"},
};

// Each decide_ handler is decide_ and the hook's name, routed by the hook's field naming the thing (its value as the decision reaches
// the pack: a handler before it may have changed an output that names one, a spawn's species).
constexpr std::array kDecisions = {
    AttachDecision{.of = Of::Item, .name = "decide_pickup", .hook = "vanilla:item.pickup", .routed_by = "item"},
    AttachDecision{.of = Of::Item, .name = "decide_use", .hook = "vanilla:item.use", .routed_by = "item"},
    AttachDecision{.of = Of::Item, .name = "decide_use_amount", .hook = "vanilla:item.use_amount", .routed_by = "item"},
    AttachDecision{.of = Of::Item, .name = "decide_price", .hook = "vanilla:shop.price", .routed_by = "item"},
    AttachDecision{.of = Of::Species, .name = "decide_spawn", .hook = "vanilla:enemy.spawn", .routed_by = "species"},
    AttachDecision{.of = Of::Species, .name = "decide_monster_damage", .hook = "vanilla:combat.monster_damage", .routed_by = "species"},
    AttachDecision{.of = Of::Species, .name = "decide_player_damage", .hook = "vanilla:combat.player_damage", .routed_by = "species"},
    AttachDecision{.of = Of::Species, .name = "decide_monster_killed", .hook = "vanilla:combat.monster_killed", .routed_by = "species"},
    AttachDecision{.of = Of::Species, .name = "decide_drops", .hook = "vanilla:enemy.drops", .routed_by = "species"},
    AttachDecision{.of = Of::Dungeon, .name = "decide_floor_generating", .hook = "vanilla:dungeon.floor_generating", .routed_by = "dungeon"},
    AttachDecision{.of = Of::Dungeon, .name = "decide_chest_fill", .hook = "vanilla:dungeon.chest_fill", .routed_by = "dungeon"},
    AttachDecision{.of = Of::Dungeon, .name = "decide_floor_limit", .hook = "vanilla:dungeon.floor_limit", .routed_by = "dungeon"},
    AttachDecision{.of = Of::Town, .name = "decide_talk", .hook = "vanilla:dialog.talk", .routed_by = "town"},
    AttachDecision{.of = Of::Town, .name = "decide_talk_line", .hook = "vanilla:dialog.talk_line", .routed_by = "town"},
    AttachDecision{.of = Of::Town, .name = "decide_event_start", .hook = "vanilla:town.event_start", .routed_by = "town"},
    AttachDecision{.of = Of::Town, .name = "decide_place", .hook = "vanilla:georama.place", .routed_by = "town"},
    AttachDecision{.of = Of::Town, .name = "decide_part_allowed", .hook = "vanilla:georama.part_allowed", .routed_by = "town"},
    AttachDecision{.of = Of::Fish, .name = "decide_catch", .hook = "vanilla:fishing.catch", .routed_by = "species"},
    AttachDecision{.of = Of::Villager, .name = "decide_talk", .hook = "vanilla:dialog.talk", .routed_by = "town", .also_by = "villager"},
    AttachDecision{.of = Of::Villager, .name = "decide_talk_line", .hook = "vanilla:dialog.talk_line", .routed_by = "town", .also_by = "villager"},
    AttachDecision{.of = Of::Villager, .name = "decide_event_start", .hook = "vanilla:town.event_start", .routed_by = "town", .also_by = "villager"},
};

constexpr std::array<std::string_view, 6> kOfWords = {"item", "species", "dungeon", "town", "fish", "villager"};

using dialog::kMostVillager;

Of OfFrom(const Json &value) {
    const std::string given = value.is_string() ? value.get<std::string>() : std::string();
    const std::string word = given == "monster" ? "species" : given; // monster, as tags name them too
    const auto        at = std::ranges::find(kOfWords, word);
    if (at == kOfWords.end()) {
        throw std::runtime_error(std::format("of {} is none of item, species, dungeon, town, fish, villager", value.dump()));
    }
    return static_cast<Of>(at - kOfWords.begin());
}

// The towns with villagers, whose events name them (Norune to Yellow Drops): the payloads' town is none for another map.
constexpr int kTownsWithEvents = 5;

// A thing's ID checked against its kind's (one the game or a pack has) and given as the payloads write it: a dungeon or a town by its
// full ID, as world:: reads a bare name too.
std::string Thing(Of of, const std::string &id) {
    bool known = false;
    switch (of) {
        case Of::Item:
            known = item::Find(id) != nullptr;
            break;
        case Of::Species:
            known = enemies::SpeciesEntry(id) >= 0;
            break;
        case Of::Fish:
            known = fishing::FindSpecies(id) != nullptr;
            break;
        case Of::Dungeon:
            return std::string(world::DungeonId(world::Dungeon(Json(id), "things")));
        case Of::Town:
            return std::string(world::TownId(world::Town(Json(id), "things", kTownsWithEvents)));
        case Of::Villager: {
            // "<town>/<number>": the town as any document gives it, the number the dialog framework's (docs/DIALOG_FRAMEWORK.md).
            const std::size_t slash = id.rfind('/');
            int               number = -1;
            // Digits, without a leading 0 but for 0 itself, as the schema has them.
            const std::string digits = slash != std::string::npos ? id.substr(slash + 1) : std::string();
            if (!digits.empty() && digits.size() <= 2 && (digits.size() == 1 || digits[0] != '0') &&
                std::ranges::all_of(digits, [](unsigned char c) { return std::isdigit(c) != 0; })) {
                number = std::stoi(digits);
            }
            if (number < 0 || number > kMostVillager) {
                throw std::runtime_error(std::format("things: {} is no villager: a town's ID, /, and their number from 0 to {} (vanilla:norune/3)", id, kMostVillager));
            }
            const std::string  town(world::TownId(world::Town(Json(id.substr(0, slash)), "things", kTownsWithEvents)));
            const std::int64_t whole = number;
            return RouteKey(town, &whole);
        }
    }
    if (!known) {
        throw std::runtime_error(std::format("things: no {} is {}", OfWord(of), id));
    }
    return id;
}

// The things, tags expanded where the kind has them (items, monsters, fish).
std::vector<std::string> Things(Of of, const Json &listed) {
    if (!listed.is_array() || listed.empty()) {
        throw std::runtime_error("things must be a list of IDs (or tags)");
    }
    Json expanded = listed;
    if (of == Of::Item || of == Of::Species || of == Of::Fish) {
        expanded = tags::Expand(listed, of == Of::Item ? tags::Of::Item : of == Of::Species ? tags::Of::Monster
                                                                                            : tags::Of::Fish,
                                "things");
    }
    std::vector<std::string> things;
    for (const Json &thing : expanded) {
        if (!thing.is_string()) {
            throw std::runtime_error(std::format("things: {} is not an ID", thing.dump()));
        }
        std::string id = Thing(of, thing.get<std::string>());
        if (!std::ranges::contains(things, id)) {
            things.push_back(std::move(id));
        }
    }
    if (things.empty()) {
        throw std::runtime_error("things name nothing: their tags hold no members");
    }
    return things;
}

std::vector<Field> Properties(const Json &document) {
    std::vector<Field> properties;
    const auto         found = document.find("properties");
    if (found == document.end()) {
        return properties;
    }
    if (!found->is_object()) {
        throw std::runtime_error("properties must be an object of names and values");
    }
    for (const auto &[name, value] : found->items()) {
        if (value.is_boolean()) {
            properties.push_back({.name = name, .value = value.get<bool>()});
        } else if (value.is_number()) {
            properties.push_back({.name = name, .value = value.get<double>()});
        } else if (value.is_string()) {
            properties.push_back({.name = name, .value = value.get<std::string>()});
        } else {
            throw std::runtime_error(std::format("properties.{}: {} is not a number, a string, true or false", name, value.dump()));
        }
    }
    return properties;
}

Attachment Parse(const Json &document, std::string_view source, const std::string &file) {
    Attachment attachment;
    attachment.source = std::string(source);
    attachment.pack = platform::datapacks::PackIdOf(source);
    const Json &id = native_config::At(document, "id");
    if (!id.is_string() || !item::ValidId(id.get_ref<const std::string &>())) {
        throw std::runtime_error(std::format("id {} must be namespace:name", id.dump()));
    }
    attachment.id = id.get<std::string>();
    if (attachment.id.starts_with("vanilla:")) {
        throw std::runtime_error(std::format("{}: vanilla: is the game's own; name the attachment in your pack's namespace", attachment.id));
    }
    std::string named = attachment.id;
    std::ranges::replace(named, ':', '.');
    std::string stem = std::filesystem::path(file).stem().string();
    std::ranges::transform(stem, stem.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (stem != named) {
        throw std::runtime_error(std::format("a script_attach's file must be named for its ID: {} is {}.json", attachment.id, named));
    }
    attachment.of = OfFrom(native_config::At(document, "of"));
    attachment.things = Things(attachment.of, native_config::At(document, "things"));
    const Json       &script = native_config::At(document, "script");
    const std::string path = script.is_string() ? script.get<std::string>() : std::string();
    if (!path.starts_with("scripts/") || !path.ends_with(".luau") || !vfs::SafeRelative(path)) {
        throw std::runtime_error(std::format("script {} must be a .luau file under the pack's scripts/", script.dump()));
    }
    if (vfs::FoldKey(path) == "scripts/main.luau") {
        throw std::runtime_error("script: scripts/main.luau is the pack's main script, which runs as the game starts; attach another");
    }
    attachment.script = path;
    attachment.properties = Properties(document);
    return attachment;
}

} // namespace

std::span<const AttachHandler> AttachHandlers() {
    return kHandlers;
}

std::span<const AttachDecision> AttachDecisions() {
    return kDecisions;
}

std::string RouteKey(std::string_view text, const std::int64_t *number) {
    return number != nullptr ? std::format("{}/{}", text, *number) : std::string(text);
}

std::string_view OfWord(Of of) {
    return kOfWords[static_cast<std::size_t>(of)];
}

std::vector<Attachment> ReadAttachments() {
    std::vector<Attachment> read;
    for (const std::string &file : platform::datapacks::Members(std::format("gameplay/{}", kFolder))) {
        if (!vfs::FoldKey(file).ends_with(".json")) {
            continue;
        }
        native_config::Read(std::format("{}/{}", kFolder, file), kKind,
                            [&](const Json &document) { read.push_back(Parse(document, native_config::Current(), file)); });
    }
    std::ranges::stable_sort(read, [](const Attachment &a, const Attachment &b) {
        const std::size_t first = platform::datapacks::PriorityOf(a.source);
        const std::size_t second = platform::datapacks::PriorityOf(b.source);
        return first != second ? first < second : a.id < b.id;
    });
    return read;
}

} // namespace dc::script
