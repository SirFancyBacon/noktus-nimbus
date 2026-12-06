#include "dungeon/rules.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <format>
#include <fstream>
#include <print>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

#include "platform/native_config.hpp"
#include "platform/paths.hpp"

namespace dc::dungeon {

using Json = nlohmann::json;
namespace native_config = platform::native_config;

namespace {

constexpr const char *kPath = "dungeon/rules.json";
constexpr native_config::Kind kKind{.name = "dungeon_rules"};

Rules g_rules;

// The document's switches, each a member of Rules by its name.
constexpr std::pair<const char *, bool Rules::*> kSwitches[] = {
    {"key_item_filter",        &Rules::key_item_filter       },
    {"auto_open_locked_doors", &Rules::auto_open_locked_doors},
};

Rules Parse(const Json &document) {
    Rules rules;
    for (const auto &[name, member] : kSwitches) {
        if (const auto found = document.find(name); found != document.end()) {
            if (!found->is_boolean()) {
                throw std::runtime_error(std::format("{} must be true or false", name));
            }
            rules.*member = found->get<bool>();
        }
    }
    native_config::NoteUnknown(document, [](std::string_view key) {
        return key == "schema_version" || key == "kind" ||
               std::ranges::any_of(kSwitches, [key](const auto &entry) { return key == entry.first; });
    });
    return rules;
}

} // namespace

void LoadRules() {
    g_rules = {};
    native_config::Read(kPath, kKind, [&](const Json &document) { g_rules = Parse(document); });
}

const Rules &GetRules() {
    return g_rules;
}

bool ExportRules(const std::filesystem::path &directory) {
    Json document = {
        {"schema_version", kKind.version},
        {"kind",           kKind.name   },
    };
    const Rules off;
    for (const auto &[name, member] : kSwitches) {
        document[name] = off.*member;
    }
    const std::filesystem::path file = directory / "gameplay" / kPath;
    std::error_code             error;
    std::filesystem::create_directories(file.parent_path(), error);
    std::ofstream stream(file, std::ios::binary | std::ios::trunc);
    stream << document.dump(2) << '\n';
    if (error || !stream) {
        std::println(stderr, "cannot write {}", PathsDisplay(file));
        return false;
    }
    return true;
}

} // namespace dc::dungeon
