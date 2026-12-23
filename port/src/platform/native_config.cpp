#include "platform/native_config.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <limits>
#include <optional>
#include <print>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "data/data_read.hpp"
#include "platform/datapacks.hpp"
#include "platform/mod_report.hpp"
#include "platform/pack_settings.hpp"
#include "platform/paths.hpp"

namespace dc::platform::native_config {

namespace {

thread_local Parsing *parsing = nullptr;
// Each time a document is handed to its reader: a reading that failed (with a pack's settings written in) and was done again leaves
// nothing it noted (Changes) behind.
thread_local std::uint64_t attempt = 0;

// Checks a document is of the kind, and brings it up to the kind's version.
void Prepare(Json &document, const Kind &kind) {
    if (!document.is_object()) {
        throw std::runtime_error("document is not an object");
    }
    const auto found = document.find("kind");
    if (found == document.end() || !found->is_string() || found->get_ref<const std::string &>() != kind.name) {
        throw std::runtime_error(std::format("document is not a {} document", kind.name));
    }
    const auto stated = document.find("schema_version");
    if (stated == document.end() || !stated->is_number_integer()) {
        throw std::runtime_error("schema_version is missing");
    }
    const bool fits = stated->is_number_unsigned() ? std::cmp_less_equal(stated->get<std::uint64_t>(), std::numeric_limits<int>::max())
                                                   : std::in_range<int>(stated->get<std::int64_t>());
    if (!fits) {
        throw std::runtime_error(std::format("schema_version {} is no version", stated->dump()));
    }
    const int version = stated->get<int>();
    if (version > kind.version) {
        throw std::runtime_error(std::format("schema_version {} is for a later version of the game (this one reads {} to {})",
                                             version, kind.Oldest(), kind.version));
    }
    if (version < kind.Oldest()) {
        throw std::runtime_error(std::format("schema_version {} is older than this version reads ({} to {})", version,
                                             kind.Oldest(), kind.version));
    }
    for (int at = version; at < kind.version; at++) {
        kind.upgrades[static_cast<std::size_t>(at - kind.Oldest())](document);
    }
    document["schema_version"] = kind.version;
}

// A document's own when (docs/DOCUMENTS.md, "Conditions"): what can be known as the documents are read at start-up, which
// packs are loaded, and all, any and not of that. Throws std::runtime_error for anything else.
bool Holds(const Json &when, const std::string &where) {
    if (!when.is_object() || when.size() != 1) {
        throw std::runtime_error(std::format("{} is a condition: an object with one member", where));
    }
    const std::string &name = when.begin().key();
    const Json        &arg = when.begin().value();
    const std::string  at = std::format("{}.{}", where, name);
    if (name == "pack_loaded") {
        if (!arg.is_string() || arg.get_ref<const std::string &>().empty()) {
            throw std::runtime_error(std::format("{} names a pack by its ID", at));
        }
        return datapacks::Loaded(arg.get_ref<const std::string &>());
    }
    if (name == "all" || name == "any") {
        if (!arg.is_array()) {
            throw std::runtime_error(std::format("{} is a list of conditions", at));
        }
        // Each one checked, so a mistake anywhere in it is said, not only in the part that decides.
        bool all = true;
        bool any = false;
        for (std::size_t i = 0; i < arg.size(); i++) {
            const bool holds = Holds(arg[i], std::format("{}[{}]", at, i));
            all = all && holds;
            any = any || holds;
        }
        return name == "all" ? all : any;
    }
    if (name == "not") {
        return !Holds(arg, at);
    }
    throw std::runtime_error(std::format("{}: a document's when is checked as it's read, so it takes pack_loaded, all, any and not, not {}", where, name));
}

// Hands one document to parse, reporting why when it cannot be used, and otherwise the fields it holds that its reader
// does not read. One whose when isn't met is left out, and said in the log alone.
bool Use(std::string_view display, bool read, const std::vector<std::uint8_t> &bytes, const Kind &kind,
         const std::function<void(const Json &)> &parse) {
    Json    document = read ? Json::parse(bytes, nullptr, false) : Json(Json::value_t::discarded);
    Parsing current(display);
    try {
        if (document.is_discarded()) {
            throw std::runtime_error("document is not JSON");
        }
        Prepare(document, kind);
        if (const auto when = document.find("when"); when != document.end()) {
            const bool holds = Holds(*when, "when");
            document.erase(when);
            if (!holds) {
                std::println(stderr, "config: {}: not used: its when isn't met", display);
                return false;
            }
        }
        // The pack's settings as the player chose them, at their fields (docs/DOCUMENTS.md, "Pack settings"). A field the document
        // lacks, or values its reader refuses, are said, and the document is read as the pack wrote it.
        std::optional<Json> written;
        for (const datapacks::SettingField &field : datapacks::SettingsFor(display)) {
            const Json::json_pointer pointer(field.field);
            if (!document.contains(pointer)) {
                Report(display, std::format("setting {}: the document has no {}; that setting left out", field.setting, field.field));
                continue;
            }
            if (!written) {
                written = document;
            }
            (*written)[pointer] = field.value;
        }
        if (written) {
            try {
                attempt++;
                parse(*written);
                current.Finish();
                return true;
            } catch (const std::exception &exception) {
                Report(display, std::format("with its settings: {}; read as the pack wrote it", exception.what()));
            }
        }
        attempt++;
        parse(document);
    } catch (const std::exception &exception) {
        Report(display, exception.what());
        return false;
    }
    current.Finish();
    return true;
}

// The data's own document, which the setup writes from the documents tracked in port/gameplay. Only read
// once the data is indexed, since indexing stops the program when there is no data.
bool UseData(const std::string &path, const Kind &kind, const std::function<void(const Json &)> &parse) {
    std::vector<std::uint8_t> bytes;
    return data::DataReadIndexed() && data::DataReadReadFile(path, bytes) && Use(path, true, bytes, kind, parse);
}

} // namespace

bool Read(std::string_view relative, const Kind &kind, const std::function<void(const Json &)> &parse) {
    const std::string path = std::format("gameplay/{}", relative);
    for (const vfs::Ref &file : datapacks::Find(path)) {
        std::vector<std::uint8_t> bytes;
        const bool                read = vfs::Read(file, bytes);
        if (Use(file.Display(), read, bytes, kind, parse)) {
            return true;
        }
    }
    return UseData(path, kind, parse);
}

bool ReadOwn(std::string_view relative, const Kind &kind, const std::function<void(const Json &)> &parse, std::string_view refused) {
    const std::string path = std::format("gameplay/{}", relative);
    for (const vfs::Ref &file : datapacks::Find(path)) {
        Report(file.Display(), refused);
    }
    const std::filesystem::path shipped = PathsExecutable().parent_path() / "assets" / path;
    std::error_code             error;
    if (std::filesystem::is_regular_file(shipped, error)) {
        std::ifstream             file(shipped, std::ios::binary);
        std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
        if (Use(PathsDisplay(shipped), file.is_open() && !file.bad(), bytes, kind, parse)) {
            return true;
        }
    }
    return UseData(path, kind, parse);
}

int ReadEach(std::string_view relative, const Kind &kind, const std::function<void(const Json &)> &parse) {
    return ReadEach(relative, kind, [&parse](const Json &document, std::string_view) { parse(document); });
}

int ReadEach(std::string_view relative, const Kind &kind, const std::function<void(const Json &, std::string_view)> &parse) {
    const std::string path = std::format("gameplay/{}", relative);
    int               used = UseData(path, kind, [&](const Json &document) { parse(document, path); }) ? 1 : 0;
    const auto        files = datapacks::Find(path);
    for (auto file = files.rbegin(); file != files.rend(); ++file) {
        std::vector<std::uint8_t> bytes;
        const bool                read = vfs::Read(*file, bytes);
        const std::string         display = file->Display();
        if (Use(display, read, bytes, kind, [&](const Json &document) { parse(document, display); })) {
            used++;
        }
    }
    return used;
}

Parsing::Parsing(std::string_view source) : source_(source), outer_(parsing) {
    parsing = this;
}

Parsing::~Parsing() {
    if (open_) {
        parsing = outer_;
    }
}

void Parsing::Finish() {
    if (!open_) {
        return;
    }
    open_ = false;
    parsing = outer_;
    if (!unknown_.empty()) {
        std::string names;
        for (const std::string &name : unknown_) {
            names += names.empty() ? name : ", " + name;
        }
        Report(source_, "fields this version does not read: " + names);
    }
}

std::string_view Current() {
    return parsing != nullptr ? parsing->Source() : std::string_view{};
}

void NoteUnknown(const Json &object, std::initializer_list<std::string_view> known, std::string_view prefix) {
    NoteUnknown(object, [known](std::string_view name) { return std::ranges::find(known, name) != known.end(); }, prefix);
}

void NoteUnknown(const Json &object, const std::function<bool(std::string_view)> &known, std::string_view prefix) {
    if (parsing == nullptr || !object.is_object()) {
        return;
    }
    for (const auto &[key, value] : object.items()) {
        if (!known(key)) {
            parsing->Note(std::format("{}{}", prefix, key));
        }
    }
}

void NoteUnknown(std::string_view name) {
    if (parsing != nullptr) {
        parsing->Note(std::string(name));
    }
}

void Changes::Set(std::string part, const Json &value) {
    pending_.push_back({
        .part = std::move(part), .change = {.source = std::string(Current()), .value = value, .edit = false},
             .replaces = true, .attempt = attempt
    });
}

void Changes::Edit(std::string part) {
    pending_.push_back({
        .part = std::move(part), .change = {.source = std::string(Current()), .value = {}, .edit = true},
             .replaces = false, .attempt = attempt
    });
}

void Changes::Commit() {
    // Only the patch being read: what a patch refused before it noted is dropped.
    const std::string_view source = Current();
    for (Pending &pending : pending_) {
        if (pending.change.source != source || pending.attempt != attempt) {
            continue;
        }
        if (pending.replaces) {
            // The part itself, a part within it, or one around it (a whole list of lists another pack replaced).
            for (const auto &[part, change] : changed_) {
                const bool within = part.starts_with(pending.part + " ");
                const bool around = pending.part.starts_with(part + " ");
                // Another pack's (one pack's files are its own changes), and otherwise: a value it set differs, or a part
                // within or around it.
                const bool        same_value = !change.edit && change.value == pending.change.value;
                const std::string earlier = datapacks::PackOf(change.source);
                // A change to the data's own (no pack) is never a conflict: only one pack's against another's.
                if ((part == pending.part || within || around) && !earlier.empty() && earlier != datapacks::PackOf(pending.change.source) &&
                    (part != pending.part || !same_value)) {
                    const std::string message = std::format("{}: replaces what {} set", pending.part, change.source);
                    std::println(stderr, "config: {}: {}", pending.change.source, message);
                    mod_report::AddConflict(pending.part, {.source = change.source, .value = change.edit ? std::string() : change.value.dump()},
                                            {.source = pending.change.source, .value = pending.change.value.dump()}, message);
                    break;
                }
            }
            std::erase_if(changed_, [&pending](const auto &entry) { return entry.first.starts_with(pending.part + " "); });
        }
        changed_[pending.part] = std::move(pending.change);
    }
    pending_.clear();
}

void Report(std::string_view path, std::string_view message) {
    std::println(stderr, "config: {}: {}", path, message);
    mod_report::Add(mod_report::Kind::Problem, path, message);
}

void ReportConflict(std::string_view path, std::string_view message) {
    std::println(stderr, "config: {}: {}", path, message);
    mod_report::Add(mod_report::Kind::Conflict, path, message);
}

const Json &At(const Json &object, const char *key) {
    if (!object.is_object()) {
        throw std::runtime_error(std::format("expected an object holding {}", key));
    }
    const auto found = object.find(key);
    if (found == object.end()) {
        throw std::runtime_error(std::format("missing {}", key));
    }
    return *found;
}

int Int(const Json &object, const char *key) {
    const Json &value = At(object, key);
    if (!value.is_number_integer()) {
        throw std::runtime_error(std::format("{} is not an integer", key));
    }
    const bool fits = value.is_number_unsigned()
                          ? std::cmp_less_equal(value.get<std::uint64_t>(), std::numeric_limits<int>::max())
                          : std::in_range<int>(value.get<std::int64_t>());
    if (!fits) {
        throw std::runtime_error(std::format("{} is out of range", key));
    }
    return value.get<int>();
}

float Float(const Json &value) {
    if (!value.is_number()) {
        throw std::runtime_error("expected a number");
    }
    const auto number = static_cast<float>(value.get<double>());
    if (!std::isfinite(number)) {
        throw std::runtime_error("non-finite number");
    }
    return number;
}

const Json &Array(const Json &object, const char *key) {
    const Json &value = At(object, key);
    if (!value.is_array()) {
        throw std::runtime_error(std::format("{} is not an array", key));
    }
    return value;
}

} // namespace dc::platform::native_config
