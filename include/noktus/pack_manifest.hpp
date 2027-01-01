#pragma once

// A datapack's manifest, modpack.json (docs/DOCUMENTS.md, "Packs"): who the pack is, the mod API and game it was made
// for, the packs it depends on, goes after or can't run with. The game and the launcher read and check it with the same
// code, so what the launcher shows before starting is what the game does: a pack whose dependencies fail isn't loaded,
// and anything else wrong is said while the pack loads as ordered.

#include <nlohmann/json.hpp>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <format>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace noktus::packs {

/**
 * The mod API this build serves: a pack made for a later one may use what this build lacks. Raised when packs gain
 * something an older game can't read; what older packs used stays (docs/DOCUMENTS.md, "Versions").
 */
inline constexpr int kModApi = 1;

/**
 * The newest manifest version this build reads; version 1 (name, version, author, description) still reads.
 */
inline constexpr int kManifestVersion = 2;

/**
 * One pack a pack depends on, may use, or can't run with.
 */
struct Dependency {
    std::string id;
    std::string version;              /**< A range, as ">=0.1.0 <2.0.0"; empty for any. */
    bool        optional = false;     /**< Used when it's on, and fine without it. */
    bool        incompatible = false; /**< Can't run with it. */
    bool        unreadable = false;   /**< Its id or range couldn't be read: a required one refuses the pack, as it can't be met. */
};

/**
 * A setting a pack offers the player (docs/DOCUMENTS.md, "Pack settings"): a switch, a choice or a number, and the fields of the pack's own
 * documents its value is written at as they're read.
 */
struct Setting {
    enum class Type { Switch, Choice, Number };

    struct Choice {
        std::string    id;
        nlohmann::json value; /**< What the documents' fields are set to. */
    };

    struct Target {
        std::string document; /**< A document of the pack's, from its folder: gameplay/qol/features.json. */
        std::string field;    /**< A JSON pointer into it: /party_pool_restoration. */
    };

    std::string         id;
    Type                type = Type::Switch;
    nlohmann::json      fallback; /**< Its default, as the player's choice is kept: a switch's true or false, a choice's id, a number. */
    std::vector<Choice> choices;  /**< A choice's. */
    double              least = 0.0; /**< A number's. */
    double              most = 0.0;
    double              step = 1.0;
    std::vector<Target> sets;
    /**
     * Applies at once (`"live": true`): written into no documents, its value read where the game asks it (a pack scene's `replaces.setting`,
     * docs/UI_FRAMEWORK.md, "Packs standing in for the game's screens"), so it sets no fields.
     */
    bool live = false;
    /**
     * Each character's own (`"character": true`): chosen in the New Game window, kept with the character's saves and laid over the player's
     * choice while it's played (the game's save/character_settings.hpp). One that sets fields sets only documents the game reads again as a
     * character is loaded (gameplay/qol/features.json and the item tables' patches); one that sets any other isn't a character's.
     */
    bool character = false;
};

/** Whether value is one the setting can take, as the player's choice is kept (a switch's true or false, a choice's id, a number). */
inline bool SettingAccepts(const Setting &setting, const nlohmann::json &value) {
    switch (setting.type) {
        case Setting::Type::Switch:
            return value.is_boolean();
        case Setting::Type::Choice:
            return value.is_string() &&
                   std::ranges::any_of(setting.choices, [&](const Setting::Choice &choice) { return choice.id == value.get_ref<const std::string &>(); });
        case Setting::Type::Number: {
            if (!value.is_number()) {
                return false;
            }
            const double number = value.get<double>();
            const double steps = (number - setting.least) / setting.step;
            return number >= setting.least && number <= setting.most && std::abs(steps - std::round(steps)) < 1e-6;
        }
    }
    return false;
}

/** What the setting writes at its fields for the player's choice: that choice where the setting takes it, else its default. */
inline nlohmann::json SettingValue(const Setting &setting, const nlohmann::json &chosen) {
    const nlohmann::json &kept = SettingAccepts(setting, chosen) ? chosen : setting.fallback;
    if (setting.type == Setting::Type::Choice) {
        const auto found = std::ranges::find(setting.choices, kept.get<std::string>(), &Setting::Choice::id);
        return found != setting.choices.end() ? found->value : nlohmann::json();
    }
    if (setting.type == Setting::Type::Number && std::round(setting.least) == setting.least && std::round(setting.step) == setting.step) {
        return static_cast<long long>(std::llround(kept.get<double>()));
    }
    return kept;
}

struct Manifest {
    std::string              folder;  /**< The pack's folder, which datapacks.json names it by. */
    std::string              id;      /**< Its own, or its folder's when it states none. */
    std::string              name;    /**< Its own, or its folder's. */
    std::string              version; /**< As "1.2.0"; empty when it states none. */
    std::string              author;
    std::string              description;
    int                      api = 0; /**< The mod API it was made for; 0 when it states none (made before there was one). */
    std::string              game;    /**< The game versions it was made for, a range: shown, and said when this one is outside it. */
    std::vector<Dependency>  dependencies;
    std::vector<std::string> load_after; /**< Packs it goes after when they're on, without needing them. */
    std::vector<Setting>     settings;   /**< What it lets the player choose; one that can't be read is left out, said. */
    /**
     * Settings it holds while it's on, by config key ("game.element_quick_select", "packs.<pack>.<setting>"): a switch's true or false, a
     * choice's id or a number. Only a character's settings may be held, which the game checks as it reads the packs; an entry that isn't
     * a dotted key with such a value is left out, said.
     */
    nlohmann::json holds = nlohmann::json::object();
    /**
     * The mod API whose meanings its scripts' names have, where it isn't this game's: "moonfactory" for a pack written for MoonFactory,
     * whose events of the same name mean something else in three cases (the game's script host routes them; docs/SCRIPTING.md,
     * "Packs written for MoonFactory"). Empty for this game's own.
     */
    std::string compat;
    std::vector<std::string> problems;   /**< What in the manifest itself couldn't be read. */
};

/**
 * Whether an ID is one a pack can take: lower-case letters, digits and underscores, as an item ID's namespace.
 */
inline bool ValidPackId(std::string_view id) {
    return !id.empty() && std::ranges::all_of(id, [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_'; });
}

/**
 * Whether an ID is the game's own namespace, which no pack may take: `vanilla` (the game's items, species, dungeons...) and `game` (its
 * screens' scenes). A pack of either ID isn't loaded (CheckPacks).
 */
inline bool ReservedPackId(std::string_view id) { return id == "vanilla" || id == "game"; }

namespace detail {

// The next part of a version, up to a dot, taken from text.
inline std::string_view TakePart(std::string_view &text) {
    const std::size_t      dot = text.find('.');
    const std::string_view part = text.substr(0, dot);
    text = dot == std::string_view::npos ? std::string_view{} : text.substr(dot + 1);
    return part;
}

inline std::optional<unsigned long long> Number(std::string_view part) {
    unsigned long long value = 0;
    const auto [end, error] = std::from_chars(part.data(), part.data() + part.size(), value);
    return !part.empty() && error == std::errc() && end == part.data() + part.size() ? std::optional(value) : std::nullopt;
}

} // namespace detail

/**
 * Compares two versions as semantic versions read: the numbers before a "-" one by one (a missing one as 0), then a
 * version with a pre-release ("1.0.0-rc.4") before the same without, pre-releases part by part (numbers as numbers,
 * below text). "+" and what follows is ignored. Negative, zero or positive as a is older, the same or newer.
 */
inline int CompareVersions(std::string_view a, std::string_view b) {
    a = a.substr(0, a.find('+'));
    b = b.substr(0, b.find('+'));
    const std::size_t      a_dash = a.find('-');
    const std::size_t      b_dash = b.find('-');
    std::string_view       a_core = a.substr(0, a_dash);
    std::string_view       b_core = b.substr(0, b_dash);
    const std::string_view a_pre = a_dash == std::string_view::npos ? std::string_view{} : a.substr(a_dash + 1);
    const std::string_view b_pre = b_dash == std::string_view::npos ? std::string_view{} : b.substr(b_dash + 1);
    while (!a_core.empty() || !b_core.empty()) {
        const unsigned long long x = detail::Number(detail::TakePart(a_core)).value_or(0);
        const unsigned long long y = detail::Number(detail::TakePart(b_core)).value_or(0);
        if (x != y) {
            return x < y ? -1 : 1;
        }
    }
    if (a_pre.empty() != b_pre.empty()) {
        return a_pre.empty() ? 1 : -1;
    }
    std::string_view a_rest = a_pre;
    std::string_view b_rest = b_pre;
    while (!a_rest.empty() || !b_rest.empty()) {
        if (a_rest.empty() != b_rest.empty()) {
            return a_rest.empty() ? -1 : 1;
        }
        const std::string_view x = detail::TakePart(a_rest);
        const std::string_view y = detail::TakePart(b_rest);
        const auto             nx = detail::Number(x);
        const auto             ny = detail::Number(y);
        if (nx && ny) {
            if (*nx != *ny) {
                return *nx < *ny ? -1 : 1;
            }
        } else if (nx.has_value() != ny.has_value()) {
            return nx ? -1 : 1;
        } else if (const int text = x.compare(y); text != 0) {
            return text < 0 ? -1 : 1;
        }
    }
    return 0;
}

/**
 * Whether a version is in a range: comparisons separated by spaces, each ">=", ">", "<=", "<" or "=" before a version,
 * all of which it must meet; a version alone means that version or later; an empty range is any. Nothing when the range
 * can't be read.
 */
inline std::optional<bool> InRange(std::string_view version, std::string_view range) {
    bool met = true;
    while (!range.empty()) {
        const std::size_t start = range.find_first_not_of(' ');
        if (start == std::string_view::npos) {
            break;
        }
        range = range.substr(start);
        const std::size_t end = range.find(' ');
        std::string_view  term = range.substr(0, end);
        range = end == std::string_view::npos ? std::string_view{} : range.substr(end);
        std::string_view op = ">=";
        for (const std::string_view known : {">=", "<=", ">", "<", "="}) {
            if (term.starts_with(known)) {
                op = known;
                term.remove_prefix(known.size());
                break;
            }
        }
        // A version is letters, digits, dots, + and -; anything else (two comparisons run together, a tab) can't be read.
        const bool version_only = std::ranges::all_of(term, [](char c) {
            return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '.' || c == '+' || c == '-';
        });
        if (!version_only || !detail::Number(term.substr(0, term.find_first_of(".-+")))) {
            return std::nullopt;
        }
        const int order = CompareVersions(version, term);
        met = met && (op == ">=" ? order >= 0 : op == ">" ? order > 0
                                            : op == "<="  ? order <= 0
                                            : op == "<"   ? order < 0
                                                          : order == 0);
    }
    return met;
}

namespace detail {

// A setting's declaration, or nothing with why.
inline std::optional<Setting> ReadSetting(const nlohmann::json &entry, std::string &why) {
    if (!entry.is_object()) {
        why = std::format("{} is not an object", entry.dump());
        return std::nullopt;
    }
    Setting setting;
    const auto id = entry.find("id");
    if (id == entry.end() || !id->is_string() || !ValidPackId(id->get_ref<const std::string &>())) {
        why = std::format("{} needs an id of lower-case letters, digits and underscores", entry.dump().substr(0, 60));
        return std::nullopt;
    }
    setting.id = id->get<std::string>();
    const auto fail = [&](std::string message) {
        why = std::format("{}: {}", setting.id, message);
        return std::nullopt;
    };
    const auto type = entry.find("type");
    if (type == entry.end() || !type->is_string()) {
        return fail("type must be switch, choice or number");
    }
    if (*type == "switch") {
        setting.type = Setting::Type::Switch;
    } else if (*type == "choice") {
        setting.type = Setting::Type::Choice;
        const auto choices = entry.find("choices");
        if (choices == entry.end() || !choices->is_array() || choices->empty()) {
            return fail("a choice needs choices, each an id and a value");
        }
        for (const nlohmann::json &choice : *choices) {
            if (!choice.is_object() || !choice.contains("id") || !choice["id"].is_string() || !ValidPackId(choice["id"].get_ref<const std::string &>()) ||
                !choice.contains("value")) {
                return fail(std::format("choice {} needs an id (lower-case letters, digits and underscores) and a value", choice.dump().substr(0, 60)));
            }
            if (std::ranges::contains(setting.choices, choice["id"].get<std::string>(), &Setting::Choice::id)) {
                return fail(std::format("choice {} is given twice", choice["id"].get<std::string>()));
            }
            setting.choices.push_back({.id = choice["id"].get<std::string>(), .value = choice["value"]});
        }
    } else if (*type == "number") {
        setting.type = Setting::Type::Number;
        for (const auto &[key, out] : {std::pair{"least", &setting.least}, std::pair{"most", &setting.most}, std::pair{"step", &setting.step}}) {
            const auto found = entry.find(key);
            if (found != entry.end() && found->is_number()) {
                *out = found->get<double>();
            } else if (found != entry.end() || std::string_view(key) != "step") {
                return fail(std::format("a number needs least and most{}", std::string_view(key) == "step" ? ", and a step above 0" : ""));
            }
        }
        if (!(setting.least <= setting.most) || !(setting.step > 0.0)) {
            return fail("a number's least can't be above its most, and its step must be above 0");
        }
        if ((setting.most - setting.least) / setting.step > 999.0 + 1e-6) {
            return fail("a number takes at most 1000 steps from its least to its most");
        }
    } else {
        return fail("type must be switch, choice or number");
    }
    const auto fallback = entry.find("default");
    if (fallback == entry.end()) {
        return fail("it needs a default");
    }
    setting.fallback = *fallback;
    if (!SettingAccepts(setting, setting.fallback)) {
        return fail(std::format("its default {} isn't one it can take", fallback->dump()));
    }
    if (const auto live = entry.find("live"); live != entry.end()) {
        if (!live->is_boolean()) {
            return fail("live must be true or false");
        }
        setting.live = live->get<bool>();
    }
    if (const auto character = entry.find("character"); character != entry.end()) {
        if (!character->is_boolean()) {
            return fail("character must be true or false");
        }
        setting.character = character->get<bool>();
    }
    const auto sets = entry.find("sets");
    if (setting.live) {
        if (sets != entry.end()) {
            return fail("a live setting sets no fields: the game reads it where it's asked");
        }
    } else if (sets == entry.end() || !sets->is_array() || sets->empty()) {
        return fail("sets must list the fields it sets, each a document and a field");
    }
    for (const nlohmann::json &target : sets != entry.end() ? *sets : nlohmann::json::array()) {
        const bool ok = target.is_object() && target.contains("document") && target["document"].is_string() && target.contains("field") &&
                        target["field"].is_string();
        const std::string document = ok ? target["document"].get<std::string>() : std::string();
        const std::string field = ok ? target["field"].get<std::string>() : std::string();
        // The pack's own documents only, by a path from its folder, and a field as a JSON pointer.
        if (!ok || !document.starts_with("gameplay/") || !document.ends_with(".json") || document.contains("..") || document.contains('\\') ||
            !field.starts_with('/')) {
            return fail(std::format("sets holds {}: a document of the pack's, gameplay/....json, and a field as a JSON pointer (/name)",
                                    target.dump().substr(0, 80)));
        }
        try {
            static_cast<void>(nlohmann::json::json_pointer(field));
        } catch (const nlohmann::json::exception &) {
            return fail(std::format("{} is not a JSON pointer", field));
        }
        setting.sets.push_back({.document = document, .field = field});
    }
    // Kept, with its fields this version does not read said (why, beside a setting returned).
    for (const auto &[key, value] : entry.items()) {
        static constexpr std::string_view kKnown[] = {"id", "type", "default", "choices", "least", "most", "step", "sets", "live", "character"};
        if (std::ranges::find(kKnown, key) == std::end(kKnown)) {
            why += why.empty() ? std::format("{}: fields this version does not read: {}", setting.id, key) : ", " + key;
        }
    }
    return setting;
}

} // namespace detail

/**
 * A pack's manifest from modpack.json as parsed: null for a pack without one, which reads as its folder; a discarded
 * value (a file that isn't JSON) reads as its folder too, saying so.
 */
inline Manifest ReadManifest(const nlohmann::json &document, std::string_view folder) {
    Manifest manifest{.folder = std::string(folder), .id = std::string(folder), .name = std::string(folder)};
    if (document.is_null()) {
        return manifest;
    }
    if (document.is_discarded()) {
        manifest.problems.emplace_back("modpack.json is not JSON; the pack is read as its folder");
        return manifest;
    }
    if (!document.is_object()) {
        manifest.problems.emplace_back("modpack.json is not an object");
        return manifest;
    }
    const auto text = [&](const nlohmann::json &object, const char *key, std::string &out) {
        const auto found = object.find(key);
        if (found == object.end()) {
            return;
        }
        if (found->is_string()) {
            out = found->get<std::string>();
        } else {
            manifest.problems.push_back(std::format("{} is not a text", key));
        }
    };
    const auto version = document.find("schema_version");
    if (version == document.end() || !version->is_number_integer() || version->get<long long>() < 1) {
        manifest.problems.emplace_back("schema_version is missing");
    } else if (version->get<long long>() > kManifestVersion) {
        manifest.problems.push_back(std::format("schema_version {} is for a later version of the game (this one reads 1 to {})", version->dump(),
                                                kManifestVersion));
    }
    if (const auto kind = document.find("kind"); kind == document.end() || *kind != "datapack") {
        manifest.problems.emplace_back("kind is not \"datapack\"");
    }
    std::string id;
    text(document, "id", id);
    if (!id.empty()) {
        if (ValidPackId(id)) {
            manifest.id = id;
        } else {
            manifest.problems.push_back(std::format("id {} is not lower-case letters, digits and underscores; the folder's is used", id));
        }
    }
    text(document, "name", manifest.name);
    if (manifest.name.empty()) {
        manifest.name = manifest.folder;
    }
    text(document, "version", manifest.version);
    if (!manifest.version.empty() && !detail::Number(manifest.version.substr(0, manifest.version.find_first_of(".-+")))) {
        manifest.problems.push_back(std::format("version {} is not a version (as 1.2.0); the pack is read as unversioned", manifest.version));
        manifest.version.clear();
    }
    text(document, "author", manifest.author);
    text(document, "description", manifest.description);
    if (const auto api = document.find("api"); api != document.end()) {
        if (api->is_number_integer() && api->get<long long>() >= 1 && api->get<long long>() <= 1'000'000) {
            manifest.api = api->get<int>();
        } else {
            manifest.problems.push_back(std::format("api {} is not a mod API version", api->dump()));
        }
    }
    text(document, "game", manifest.game);
    if (!manifest.game.empty() && !InRange("0", manifest.game)) {
        manifest.problems.push_back(std::format("game {} is not a version range", manifest.game));
        manifest.game.clear();
    }
    if (const auto dependencies = document.find("dependencies"); dependencies != document.end()) {
        if (!dependencies->is_array()) {
            manifest.problems.emplace_back("dependencies is not a list");
        } else {
            for (const nlohmann::json &entry : *dependencies) {
                if (!entry.is_object()) {
                    manifest.problems.push_back(std::format("dependencies holds {}, which is not an object", entry.dump()));
                    continue;
                }
                Dependency dependency;
                text(entry, "id", dependency.id);
                text(entry, "version", dependency.version);
                for (const auto &[key, flag] : {
                         std::pair{"optional",     &dependency.optional    },
                         std::pair{"incompatible", &dependency.incompatible}
                }) {
                    if (const auto found = entry.find(key); found != entry.end()) {
                        if (found->is_boolean()) {
                            *flag = found->get<bool>();
                        } else {
                            manifest.problems.push_back(std::format("dependencies: {} is not true or false", key));
                        }
                    }
                }
                if (dependency.id == manifest.id) {
                    manifest.problems.push_back(std::format("dependencies names the pack itself, {}; left out", dependency.id));
                    continue;
                }
                if (dependency.optional && dependency.incompatible) {
                    manifest.problems.push_back(std::format("dependencies: {} is both optional and incompatible", dependency.id));
                    continue;
                }
                // One that can't be read is kept when it is required, so that the pack, which can't be shown to have it, isn't
                // loaded; an optional or incompatible one is left out, said.
                if (!ValidPackId(dependency.id)) {
                    manifest.problems.push_back(std::format("dependencies holds {}, whose id is not a pack ID", entry.dump()));
                    dependency.unreadable = true;
                } else if (!dependency.version.empty() && !InRange("0", dependency.version)) {
                    manifest.problems.push_back(std::format("dependencies: {}'s version {} is not a version range", dependency.id, dependency.version));
                    dependency.unreadable = true;
                }
                if (dependency.unreadable) {
                    if (!dependency.optional && !dependency.incompatible) {
                        manifest.dependencies.push_back(std::move(dependency));
                    }
                    continue;
                }
                for (const auto &[key, value] : entry.items()) {
                    if (key != "id" && key != "version" && key != "optional" && key != "incompatible") {
                        manifest.problems.push_back(std::format("dependencies: {}: fields this version does not read: {}", dependency.id, key));
                    }
                }
                manifest.dependencies.push_back(std::move(dependency));
            }
        }
    }
    if (const auto after = document.find("load_after"); after != document.end()) {
        if (!after->is_array()) {
            manifest.problems.emplace_back("load_after is not a list of pack IDs");
        } else {
            for (const nlohmann::json &entry : *after) {
                if (entry.is_string() && ValidPackId(entry.get_ref<const std::string &>())) {
                    manifest.load_after.push_back(entry.get<std::string>());
                } else {
                    manifest.problems.push_back(std::format("load_after holds {}, which is not a pack ID", entry.dump()));
                }
            }
        }
    }
    if (const auto settings = document.find("settings"); settings != document.end()) {
        if (!settings->is_array()) {
            manifest.problems.emplace_back("settings is not a list");
        } else {
            for (const nlohmann::json &entry : *settings) {
                std::string why;
                std::optional<Setting> setting = detail::ReadSetting(entry, why);
                if (!setting) {
                    manifest.problems.push_back(std::format("settings: {}; left out", why));
                    continue;
                }
                if (!why.empty()) {
                    manifest.problems.push_back("settings: " + why);
                }
                if (std::ranges::contains(manifest.settings, setting->id, &Setting::id)) {
                    manifest.problems.push_back(std::format("settings: {} is given twice; the second left out", setting->id));
                } else {
                    manifest.settings.push_back(std::move(*setting));
                }
            }
        }
    }
    if (const auto compat = document.find("compat"); compat != document.end()) {
        if (compat->is_string() && compat->get_ref<const std::string &>() == "moonfactory") {
            manifest.compat = compat->get<std::string>();
        } else {
            manifest.problems.push_back(std::format("compat {} is not an API this version knows (moonfactory); its names are read as this game's", compat->dump()));
        }
    }
    if (const auto holds = document.find("holds"); holds != document.end()) {
        if (!holds->is_object()) {
            manifest.problems.emplace_back("holds is not an object of settings by key");
        } else {
            for (const auto &[key, value] : holds->items()) {
                const bool dotted = key.find('.') != std::string::npos && !key.starts_with('.') && !key.ends_with('.') && key.find("..") == std::string::npos;
                if (!dotted) {
                    manifest.problems.push_back(std::format("holds: {} is not a setting's key (as game.element_quick_select); left out", key));
                } else if (!value.is_boolean() && !value.is_number() && !value.is_string()) {
                    manifest.problems.push_back(std::format("holds: {} holds {}, which is not true, false, a number or a text; left out", key, value.dump()));
                } else {
                    manifest.holds[key] = value;
                }
            }
        }
    }
    std::vector<std::string> unread;
    for (const auto &[key, value] : document.items()) {
        static constexpr std::string_view kKnown[] = {"schema_version", "kind", "id", "name", "version", "author", "description",
                                                      "api", "game", "dependencies", "load_after", "settings", "holds", "compat"};
        if (std::ranges::find(kKnown, key) == std::end(kKnown)) {
            unread.push_back(key);
        }
    }
    if (!unread.empty()) {
        std::string names;
        for (const std::string &name : unread) {
            names += names.empty() ? name : ", " + name;
        }
        manifest.problems.push_back("fields this version does not read: " + names);
    }
    return manifest;
}

struct Finding {
    std::string folder; /**< The pack it is about. */
    std::string message;
    bool        refused = false; /**< The pack isn't loaded for it. */
};

struct Check {
    std::vector<Finding>  findings;
    std::set<std::string> refused; /**< The folders of the packs not loaded. */
};

/**
 * Checks the packs switched on, in datapacks.json's order (a later pack wins over an earlier one), against each other.
 * A pack is refused when its ID is the game's own (ReservedPackId), when a dependency isn't on (or is refused itself), is outside the version range it asks, or is one
 * it can't run with. Said, the pack still loading: a dependency or a load_after pack that comes after it, an optional
 * one outside its range, a manifest problem, a later mod API, a game version outside its range (game_version empty:
 * not checked), and two packs with one ID.
 */
inline Check CheckPacks(const std::vector<Manifest> &on, std::string_view game_version = {}) {
    Check      check;
    const auto loaded = [&](std::string_view id) {
        return std::ranges::find_if(on, [&](const Manifest &pack) { return pack.id == id && !check.refused.contains(pack.folder); });
    };
    const auto refuse = [&](const Manifest &pack, std::string why) {
        check.refused.insert(pack.folder);
        check.findings.push_back({.folder = pack.folder, .message = "not loaded: " + std::move(why), .refused = true});
    };
    // A pack taking the game's own namespace would pass its things off as the game's.
    for (const Manifest &pack : on) {
        if (ReservedPackId(pack.id)) {
            refuse(pack, std::format("its ID {} is the game's own; give modpack.json an id of the pack's own", pack.id));
        }
    }
    // Packs whose required dependencies fail, and then those needing them, until no more; then, of two packs that can't run
    // together, both still loading, the earlier in the load order (the later wins, as it does everywhere); and again, as
    // that may leave a pack without one it needs. Packs are only ever added to the refused, so it ends.
    for (bool changed = true; changed;) {
        changed = false;
        for (bool needs_changed = true; needs_changed;) {
            needs_changed = false;
            for (const Manifest &pack : on) {
                if (check.refused.contains(pack.folder)) {
                    continue;
                }
                for (const Dependency &dependency : pack.dependencies) {
                    if (dependency.optional || dependency.incompatible) {
                        continue;
                    }
                    const auto  found = dependency.unreadable ? on.end() : loaded(dependency.id);
                    std::string why;
                    if (dependency.unreadable) {
                        why = "one of its dependencies can't be read (see modpack.json's problems)";
                    } else if (found == on.end()) {
                        const bool listed = std::ranges::any_of(on, [&](const Manifest &other) { return other.id == dependency.id; });
                        why = std::format("it needs {}, which {}", dependency.id, listed ? "isn't loaded" : "isn't switched on");
                    } else if (!InRange(found->version, dependency.version).value_or(true)) {
                        why = std::format("it needs {} {}; {} is on", found->name, dependency.version,
                                          found->version.empty() ? "an unversioned copy" : found->version);
                    }
                    if (!why.empty()) {
                        refuse(pack, std::move(why));
                        needs_changed = changed = true;
                        break;
                    }
                }
            }
        }
        for (auto pack = on.begin(); pack != on.end() && !changed; ++pack) {
            if (check.refused.contains(pack->folder)) {
                continue;
            }
            for (const Dependency &dependency : pack->dependencies) {
                const auto found = dependency.incompatible ? loaded(dependency.id) : on.end();
                if (found == on.end()) {
                    continue;
                }
                if (found < pack) {
                    refuse(*found, std::format("{} can't run with it, and comes after it", pack->name));
                } else {
                    refuse(*pack, std::format("it can't run with {}, which comes after it", found->name));
                }
                changed = true;
                break;
            }
        }
    }
    for (auto pack = on.begin(); pack != on.end(); ++pack) {
        const auto say = [&](std::string message) { check.findings.push_back({.folder = pack->folder, .message = std::move(message)}); };
        for (const std::string &problem : pack->problems) {
            say("modpack.json: " + problem);
        }
        if (check.refused.contains(pack->folder)) {
            continue;
        }
        if (pack->api > kModApi) {
            say(std::format("made for a later version of the game (mod API {}; this one serves {}): some of it may not work", pack->api, kModApi));
        }
        if (!pack->game.empty() && !game_version.empty() && !InRange(game_version, pack->game).value_or(true)) {
            say(std::format("made for game versions {}; this is {}", pack->game, game_version));
        }
        if (const auto other = loaded(pack->id); other != on.end() && other != pack) {
            say(std::format("has the ID {}, as {} has", pack->id, other->folder));
        }
        for (const Dependency &dependency : pack->dependencies) {
            const auto found = loaded(dependency.id);
            if (dependency.incompatible || found == on.end()) {
                continue;
            }
            if (found > pack) {
                say(std::format("{} {}: move {} above it in the load order", dependency.optional ? "uses" : "needs", found->name, found->name));
            } else if (dependency.optional && !InRange(found->version, dependency.version).value_or(true)) {
                say(std::format("uses {} {}; {} is on", found->name, dependency.version, found->version.empty() ? "an unversioned copy" : found->version));
            }
        }
        for (const std::string &before : pack->load_after) {
            if (const auto found = loaded(before); found != on.end() && found > pack) {
                say(std::format("goes after {}: move {} above it in the load order", found->name, found->name));
            }
        }
    }
    return check;
}

} // namespace noktus::packs
