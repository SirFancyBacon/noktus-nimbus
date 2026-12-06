#include "qol/features.hpp"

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

namespace dc::qol {

using Json = nlohmann::json;
namespace native_config = platform::native_config;

namespace {

constexpr const char *kPath = "qol/features.json";
constexpr native_config::Kind kKind{.name = "qol_features"};

Features g_features;

// The document's switches, each a member of Features by its name.
constexpr std::pair<const char *, bool Features::*> kSwitches[] = {
    {"party_pool_restoration", &Features::party_pool_restoration},
    {"inventory_auto_repair",  &Features::inventory_auto_repair },
    {"steady_favourite_food",  &Features::steady_favourite_food },
};

Features Parse(const Json &document) {
    Features features;
    for (const auto &[name, member] : kSwitches) {
        if (const auto found = document.find(name); found != document.end()) {
            if (!found->is_boolean()) {
                throw std::runtime_error(std::format("{} must be true or false", name));
            }
            features.*member = found->get<bool>();
        }
    }
    native_config::NoteUnknown(document, [](std::string_view key) {
        return key == "schema_version" || key == "kind" ||
               std::ranges::any_of(kSwitches, [key](const auto &entry) { return key == entry.first; });
    });
    return features;
}

} // namespace

void Load() {
    g_features = {};
    native_config::Read(kPath, kKind, [&](const Json &document) { g_features = Parse(document); });
}

const Features &Get() {
    return g_features;
}

bool Export(const std::filesystem::path &directory) {
    Json document = {
        {"schema_version", kKind.version},
        {"kind",           kKind.name   },
    };
    const Features off;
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

} // namespace dc::qol
