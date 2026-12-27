// nlohmann/json before the game headers, whose one-letter macros it cannot stand.
#include "hooks/hooks.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <format>
#include <fstream>
#include <map>
#include <print>
#include <stdexcept>
#include <system_error>

#include "item/framework.hpp"
#include "platform/datapacks.hpp"
#include "platform/mod_report.hpp"
#include "platform/native_config.hpp"
#include "platform/paths.hpp"
#include "platform/vfs.hpp"
#include "quest/documents.hpp"
#include "tags/tags.hpp"

namespace dc::hooks {

using Json = nlohmann::json;
namespace native_config = platform::native_config;

namespace {

constexpr native_config::Kind kRuleKind{.name = "hook_rule"};
constexpr native_config::Kind kDumpKind{.name = "hook_points"};
constexpr std::string_view    kFolder = "hooks";

std::vector<Hook *> &Registry() {
    static std::vector<Hook *> hooks;
    return hooks;
}

std::string_view KindName(Kind kind) {
    return kind == Kind::Value ? "value" : "event";
}

Json Fields(const std::vector<Field> &fields) {
    Json out = Json::object();
    for (const Field &field : fields) {
        out[field.name] = field.type;
    }
    return out;
}

// A rule's match values: IDs or words, and tags (#namespace:name) as their members where the field's values may be tags; whole
// numbers, written out, where the field is an ID-like number.
std::set<std::string> MatchValues(const Hook &hook, const std::string &field, const Json &given, const std::string &where) {
    const Json list = given.is_array() ? given : Json::array({given});
    if (list.empty()) {
        throw std::runtime_error(std::format("{} matches nothing", where));
    }
    const bool            whole = hook.TakesWholeNumbers(field);
    std::set<std::string> values;
    for (const Json &value : list) {
        if (whole && !value.is_number_integer()) {
            throw std::runtime_error(std::format("{} holds {}, which isn't a whole number", where, value.dump()));
        }
        if (!whole && !value.is_string()) {
            throw std::runtime_error(std::format("{} holds {}, which isn't a word, an ID or a #tag", where, value.dump()));
        }
        const std::string text = whole ? std::to_string(value.get<long long>()) : value.get<std::string>();
        if (!whole && tags::IsReference(value)) {
            const std::optional<tags::Of> of = hook.TagsOf(field);
            if (!of) {
                throw std::runtime_error(std::format("{}: {} takes no tags", where, field));
            }
            for (const Json &member : tags::Expand(Json::array({value}), *of, where)) {
                values.insert(member.get<std::string>());
            }
        } else if (const Fit fit = hook.CheckValue(field, text); fit == Fit::Wrong) {
            throw std::runtime_error(std::format("{}: {} is not a value {} holds", where, value.dump(), field));
        } else if (fit == Fit::Unknown) {
            native_config::Report(native_config::Current(), std::format("{}: nothing loaded is {}; left out", where, text));
        } else {
            values.insert(text);
        }
    }
    if (values.empty()) {
        throw std::runtime_error(std::format("{}: none of its values is loaded, so it matches nothing", where));
    }
    return values;
}

double Number(const Json &value, const std::string &where) {
    if (!value.is_number() || !std::isfinite(value.get<double>())) {
        throw std::runtime_error(std::format("{} must be a number", where));
    }
    return value.get<double>();
}

Rule ParseRule(const Json &document, std::string_view source, const std::string &file) {
    Rule rule;
    rule.source = std::string(source);
    const Json &id = native_config::At(document, "id");
    if (!id.is_string() || !item::ValidId(id.get_ref<const std::string &>())) {
        throw std::runtime_error(std::format("id {} must be namespace:name", id.dump()));
    }
    rule.id = id.get<std::string>();
    if (rule.id.starts_with("vanilla:")) {
        throw std::runtime_error(std::format("{}: vanilla: is the game's own; name the rule in your pack's namespace", rule.id));
    }
    std::string named = rule.id;
    std::ranges::replace(named, ':', '.');
    std::string stem = std::filesystem::path(file).stem().string();
    std::ranges::transform(stem, stem.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (stem != named) {
        throw std::runtime_error(std::format("a rule's file must be named for its ID: {} is {}.json", rule.id, named));
    }
    const Json &hook_id = native_config::At(document, "hook");
    if (!hook_id.is_string()) {
        throw std::runtime_error("hook must be a hook's ID");
    }
    rule.hook = hook_id.get<std::string>();
    const Hook *hook = Find(rule.hook);
    if (hook == nullptr) {
        throw std::runtime_error(std::format("no hook is {}", rule.hook));
    }
    if (!hook->TakesRules()) {
        hook->CheckRule(rule); // an event's refusal, or a value hook's a rule can change nothing of, before its fields are looked at
    }
    if (const auto priority = document.find("priority"); priority != document.end()) {
        if (!priority->is_number_integer() || priority->get<double>() < -1000.0 || priority->get<double>() > 1000.0) {
            throw std::runtime_error("priority must be a whole number from -1000 to 1000");
        }
        rule.priority = priority->get<int>();
    }
    if (const auto match = document.find("if"); match != document.end()) {
        if (!match->is_object()) {
            throw std::runtime_error("if must be an object of the hook's fields");
        }
        for (const auto &[field, given] : match->items()) {
            rule.match.emplace_back(field, MatchValues(*hook, field, given, "if." + field));
        }
    }
    // Checked each time the hook runs; a document's own when (packs loaded) is the reader's, at start-up.
    if (const auto condition = document.find("condition"); condition != document.end()) {
        rule.when = quest::ParseWorldCondition(*condition, "condition");
    }
    std::map<std::string, Rule::Change> changes;
    for (const char *op : {"set", "multiply", "add"}) {
        const auto found = document.find(op);
        if (found == document.end()) {
            continue;
        }
        if (!found->is_object() || found->empty()) {
            throw std::runtime_error(std::format("{} must name the fields it changes", op));
        }
        for (const auto &[field, value] : found->items()) {
            // An ID-like number is set to a whole number, as its match gives one (86.0 isn't one, though it's 86).
            if (std::string_view(op) == "set" && hook->TakesWholeNumbers(field) && !value.is_number_integer()) {
                throw std::runtime_error(std::format("set.{} must be a whole number", field));
            }
            Rule::Change &change = changes[field];
            change.field = field;
            // set may give an ID, for a field that takes one (the hook checks which).
            if (std::string_view(op) == "set" && value.is_string()) {
                change.set_id = value.get<std::string>();
                continue;
            }
            if (std::string_view(op) == "set" && !value.is_number()) {
                throw std::runtime_error(std::format("set.{} must be a number, or an ID where the field takes one", field));
            }
            const double number = Number(value, std::format("{}.{}", op, field));
            if (std::string_view(op) == "set") {
                change.set = number;
            } else if (std::string_view(op) == "multiply") {
                change.multiply = number;
            } else {
                change.add = number;
            }
        }
    }
    for (auto &[field, change] : changes) {
        rule.changes.push_back(std::move(change));
    }
    native_config::NoteUnknown(document, {"schema_version", "kind", "when", "id", "hook", "priority", "if", "condition", "set", "multiply", "add"});
    return rule;
}

} // namespace

Hook::Hook(Declaration declaration) : declaration_(std::move(declaration)) {
    // Two hooks of one ID is a mistake in the code: Find would see only the first.
    if (Find(declaration_.id) != nullptr) {
        std::println(stderr, "hooks: {} is declared twice", declaration_.id);
        std::abort();
    }
    Registry().push_back(this);
}

Hook::~Hook() {
    std::erase(Registry(), this);
}

const std::vector<Hook *> &All() {
    return Registry();
}

Hook *Find(std::string_view id) {
    const auto found = std::ranges::find(Registry(), id, [](const Hook *hook) { return std::string_view(hook->Declared().id); });
    return found != Registry().end() ? *found : nullptr;
}

void ReportFailure(std::string_view hook, std::string_view owner, std::string_view message) {
    const std::string text = std::format("{}: a handler from {} failed and is switched off for this session: {}", hook, owner, message);
    std::println(stderr, "hooks: {}", text);
    platform::mod_report::Add(platform::mod_report::Kind::Problem, owner, text);
}

namespace {

Json DumpDocument() {
    std::vector<const Hook *> hooks(Registry().begin(), Registry().end());
    std::ranges::sort(hooks, {}, [](const Hook *hook) { return hook->Declared().id; });
    Json list = Json::array();
    for (const Hook *hook : hooks) {
        const Declaration &declared = hook->Declared();
        // What a script's handler sees, in order: null for a hook that takes none.
        Json script = nullptr;
        if (hook->TakesScripts()) {
            script = Json::array();
            for (const ScriptField &field : hook->ScriptFields()) {
                script.push_back({
                    {"name", field.name             },
                    {"type", std::string(field.type)}
                });
            }
        }
        list.push_back({
            {"id",          declared.id            },
            {"kind",        KindName(declared.kind)},
            {"phase",       declared.phase         },
            {"input",       Fields(declared.input) },
            {"output",      Fields(declared.output)},
            {"cancellable", declared.cancellable   },
            {"rules",       hook->TakesRules()     },
            {"script",      std::move(script)      },
            {"since",       declared.since         },
            {"summary",     declared.summary       }
        });
    }
    return {
        {"schema_version", kDumpKind.version},
        {"kind",           kDumpKind.name   },
        {"hooks",          std::move(list)  }
    };
}

} // namespace

bool Dump(const std::filesystem::path &file) {
    std::error_code error;
    if (file.has_parent_path()) {
        std::filesystem::create_directories(file.parent_path(), error);
    }
    std::ofstream stream(file, std::ios::binary | std::ios::trunc);
    stream << DumpDocument().dump(2) << '\n';
    if (error || !stream) {
        std::println(stderr, "cannot write {}", PathsDisplay(file));
        return false;
    }
    return true;
}

void LoadRules() {
    for (Hook *hook : Registry()) {
        hook->ClearRules();
    }

    // One rule a file; the same rule in two packs is a conflict, the later pack's used (its file replaces the earlier's). Each is
    // checked as it's read, so a file that can't be used gives way to a lower pack's, and they're added in the packs' load order.
    struct Found {
        std::size_t pack = 0;
        std::string file;
        Rule        rule;
    };

    std::vector<Found> read;
    for (const std::string &file : platform::datapacks::Members(std::format("gameplay/{}", kFolder))) {
        if (!vfs::FoldKey(file).ends_with(".json")) {
            continue;
        }
        native_config::Read(std::format("{}/{}", kFolder, file), kRuleKind, [&](const Json &document) {
            Rule rule = ParseRule(document, native_config::Current(), file);
            Find(rule.hook)->CheckRule(rule);
            read.push_back({.pack = platform::datapacks::PriorityOf(rule.source), .file = file, .rule = std::move(rule)});
        });
    }
    std::ranges::stable_sort(read, [](const Found &a, const Found &b) { return a.pack != b.pack ? a.pack < b.pack : a.file < b.file; });
    for (const Found &one : read) {
        Find(one.rule.hook)->AddRule(one.rule);
    }
}

} // namespace dc::hooks
