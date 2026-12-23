#include "platform/pack_zip.hpp"

#include <algorithm>
#include <cstring>
#include <exception>
#include <format>
#include <optional>
#include <span>
#include <string_view>
#include <system_error>
#include <unordered_map>
#include <vector>

#include "platform/data_archive.hpp"
#include "platform/paths.hpp"

namespace dc::platform {

namespace {

class PackZip final : public vfs::Mount {
public:
    PackZip(const std::filesystem::path &path, std::unique_ptr<DataArchive> archive) : display_(PathsDisplay(path)), archive_(std::move(archive)) {
        std::error_code error;
        const auto      written = std::filesystem::last_write_time(path, error);
        written_ = error ? 0 : static_cast<long long>(written.time_since_epoch().count());
        // An archive made of the pack's folder holds everything under that folder: it is the root, unless the pack's manifest lies at
        // the archive's own root. macOS's own __MACOSX/ beside it is no part of the pack.
        const auto  skipped = [](std::string_view name) { return vfs::FoldKey(name).starts_with("__macosx/"); };
        std::string prefix;
        std::string candidate;
        bool        one_folder = true;
        bool        root_manifest = false;
        for (std::size_t index = 0; index < archive_->Count(); index++) {
            const std::string &name = archive_->GetEntry(index).name;
            if (skipped(name)) {
                continue;
            }
            root_manifest = root_manifest || vfs::FoldKey(name) == "modpack.json";
            const std::size_t slash = name.find('/');
            if (slash == std::string::npos) {
                one_folder = false;
            } else if (candidate.empty()) {
                candidate = name.substr(0, slash + 1);
            } else if (!name.starts_with(candidate)) {
                one_folder = false;
            }
        }
        if (one_folder && !root_manifest) {
            prefix = candidate;
        }
        for (std::size_t index = 0; index < archive_->Count(); index++) {
            const std::string &name = archive_->GetEntry(index).name;
            if (name.ends_with('/') || skipped(name) || name.size() <= prefix.size() || !vfs::SafeRelative(std::string_view(name).substr(prefix.size()))) {
                continue; // a folder's own entry, or a name reaching outside the pack
            }
            const std::string relative = name.substr(prefix.size());
            if (indexes_.emplace(vfs::FoldKey(relative), entries_.size()).second) {
                entries_.push_back({.relative = relative, .archive_index = index});
            }
        }
    }

    std::size_t Count() const override { return entries_.size(); }

    std::string Name(std::size_t index) const override { return index < entries_.size() ? entries_[index].relative : std::string(); }

    std::string Display(std::size_t index) const override { return std::format("{}/{}", display_, Name(index)); }

    std::optional<std::size_t> Find(std::string_view relative) const override {
        if (!vfs::SafeRelative(relative)) {
            return std::nullopt;
        }
        const auto found = indexes_.find(vfs::FoldKey(relative));
        return found != indexes_.end() ? std::optional(found->second) : std::nullopt;
    }

    std::optional<std::uint64_t> Size(std::size_t index) const override {
        if (index >= entries_.size()) {
            return std::nullopt;
        }
        return archive_->GetEntry(entries_[index].archive_index).size;
    }

    bool Read(std::size_t index, std::vector<std::uint8_t> &bytes, std::uint64_t max_bytes) const override {
        const std::optional<std::uint64_t> size = Size(index);
        if (!size || *size > max_bytes) {
            return false;
        }
        bytes.resize(static_cast<std::size_t>(*size));
        return archive_->Read(entries_[index].archive_index, bytes);
    }

    bool ReadInto(std::size_t index, void *buffer, std::size_t size) const override {
        const std::optional<std::uint64_t> own = Size(index);
        return own && *own == size && archive_->Read(entries_[index].archive_index, std::span(static_cast<std::uint8_t *>(buffer), size));
    }

    // A file's name and size, and when its archive was written: an archive isn't changed while the game runs.
    std::string Stamp(std::size_t index) const override { return std::format("{}:{}:{}", Display(index), Size(index).value_or(0), written_); }

    // A header, without inflating more than it must (cheap for a stored entry).
    bool ReadPrefix(std::size_t index, std::span<std::uint8_t> out) const override {
        const std::optional<std::uint64_t> size = Size(index);
        return size && *size >= out.size() && archive_->ReadRange(entries_[index].archive_index, 0, out);
    }

    std::vector<vfs::Member> List(std::string_view directory) const override {
        std::string prefix(directory);
        if (!prefix.empty() && !prefix.ends_with('/')) {
            prefix += '/';
        }
        const std::string                     folded = vfs::FoldKey(prefix);
        std::vector<vfs::Member>              members;
        std::unordered_map<std::string, bool> seen;
        for (const Entry &entry : entries_) {
            if (!vfs::FoldKey(entry.relative).starts_with(folded)) {
                continue;
            }
            const std::string_view rest = std::string_view(entry.relative).substr(prefix.size());
            const std::size_t      slash = rest.find('/');
            const std::string      name(rest.substr(0, slash));
            if (!name.empty() && seen.emplace(vfs::FoldKey(name), true).second) {
                members.push_back({.name = name, .directory = slash != std::string_view::npos});
            }
        }
        return members;
    }

private:
    struct Entry {
        std::string relative;
        std::size_t archive_index = 0;
    };

    std::string                                  display_;
    long long                                    written_ = 0;
    std::unique_ptr<DataArchive>                 archive_;
    std::vector<Entry>                           entries_;
    std::unordered_map<std::string, std::size_t> indexes_;
};

} // namespace

std::shared_ptr<const vfs::Mount> OpenPackZip(const std::filesystem::path &archive, std::string &error) {
    try {
        return std::make_shared<PackZip>(archive, std::make_unique<DataArchive>(archive));
    } catch (const std::exception &exception) {
        // The archive reader names the file first; the caller says which.
        error = exception.what();
        if (const std::string named = archive.string() + ": "; error.starts_with(named)) {
            error.erase(0, named.size());
        }
        return nullptr;
    }
}

} // namespace dc::platform
