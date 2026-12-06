#include "platform/mod_report.hpp"

#include <nlohmann/json.hpp>

#include <fstream>
#include <mutex>
#include <system_error>
#include <utility>

namespace dc::platform::mod_report {

namespace {

// Packs are read on the main thread at start-up; the lock keeps a report from a loader thread safe all the same.
std::mutex               mutex;
std::vector<Entry>       entries;
std::vector<std::string> pack_order;

} // namespace

void Add(Kind kind, std::string_view source, std::string_view message) {
    const std::lock_guard lock(mutex);
    entries.push_back({.kind = kind, .source = std::string(source), .message = std::string(message)});
}

void AddConflict(std::string_view part, Value earlier, Value winner, std::string_view message) {
    const std::lock_guard lock(mutex);
    Entry                 entry{.kind = Kind::Conflict, .source = winner.source, .message = std::string(message), .part = std::string(part)};
    entry.values = {std::move(earlier), std::move(winner)};
    entries.push_back(std::move(entry));
}

void SetOrder(std::vector<std::string> order) {
    const std::lock_guard lock(mutex);
    pack_order = std::move(order);
}

void Clear() {
    const std::lock_guard lock(mutex);
    entries.clear();
    pack_order.clear();
}

const std::vector<Entry> &Entries() {
    return entries;
}

bool Write(const std::filesystem::path &file) {
    nlohmann::json list = nlohmann::json::array();
    nlohmann::json order = nlohmann::json::array();
    {
        const std::lock_guard lock(mutex);
        order = pack_order;
        for (const Entry &entry : entries) {
            nlohmann::json item = {
                {"kind",    entry.kind == Kind::Conflict ? "conflict" : entry.kind == Kind::Refused ? "refused"
                                                                                                 : "problem"},
                {"source",  entry.source                                                                                            },
                {"message", entry.message                                                                                           },
            };
            if (entry.kind == Kind::Conflict) {
                item["part"] = entry.part;
                nlohmann::json values = nlohmann::json::array();
                for (const Value &value : entry.values) {
                    // A value as it was set, or nothing where a pack added to or took from a list.
                    values.push_back({
                        {"source", value.source},
                        {"value", value.value.empty() ? nlohmann::json() : nlohmann::json::parse(value.value, nullptr, false)},
                    });
                }
                item["values"] = std::move(values);
            }
            list.push_back(std::move(item));
        }
    }
    const nlohmann::json document = {
        {"schema_version", 1           },
        {"kind",           "mod_report"},
        {"order",          order       },
        {"entries",        list        },
    };
    std::error_code error;
    std::filesystem::create_directories(file.parent_path(), error);
    // Written beside and moved over, so the launcher never reads half of one.
    std::filesystem::path temporary = file;
    temporary += ".tmp";
    {
        std::ofstream stream(temporary, std::ios::binary | std::ios::trunc);
        stream << document.dump(2) << '\n';
        if (!stream) {
            return false;
        }
    }
    std::filesystem::rename(temporary, file, error);
    return !error;
}

} // namespace dc::platform::mod_report
