#include "journal/bestiary.hpp"

#include <algorithm>
#include <array>
#include <limits>
#include <map>
#include <print>
#include <string>
#include <type_traits>

#include "dun/gameloop.hpp"
#include "enemies/custom.hpp"
#include "enemies/species.hpp"
#include "monstorunit.hpp"

namespace dc::journal::bestiary {

namespace {

constexpr std::uint32_t kVersion = 1;
constexpr int           kEntries = static_cast<int>(std::size(game::MonstorTable));
constexpr int           kSlots = static_cast<int>(std::extent_v<decltype(game::CMonstorUnit::model)>);
constexpr int           kDungeons = 7;
// Each entry's record in the chunk: seen, the dungeons, then the defeated count, little-endian.
constexpr std::size_t kRecordBytes = 4;

std::array<Record, kEntries> g_records{};
// The custom species' records by ID (enemies/custom.hpp): their entries depend on the packs loaded, so they're kept by ID, and one whose
// pack is off keeps its record for when it's back.
std::map<std::string, Record, std::less<>> g_custom;
// The longest ID a custom species' record is saved under (an ID's length is one byte in the chunk).
constexpr std::size_t kMostIdBytes = 255;
// The table entry each of the floor's kinds was set up from, -1 for none yet.
std::array<int, kSlots> g_floor_kinds = [] {
    std::array<int, kSlots> kinds{};
    kinds.fill(-1);
    return kinds;
}();

Record *RecordOfSlot(int slot) {
    if (slot < 0 || slot >= kSlots || g_floor_kinds[slot] < 0) {
        return nullptr;
    }
    const int entry = g_floor_kinds[slot];
    if (entry < kEntries) {
        return &g_records[entry];
    }
    const std::string id = enemies::SpeciesId(entry);
    return id.empty() || id.size() > kMostIdBytes ? nullptr : &g_custom[id];
}

void Put(std::vector<std::uint8_t> &payload, const Record &record) {
    const auto defeated = static_cast<std::uint16_t>(record.defeated);
    payload.push_back(record.seen ? 1 : 0);
    payload.push_back(record.dungeons);
    payload.push_back(static_cast<std::uint8_t>(defeated & 0xFF));
    payload.push_back(static_cast<std::uint8_t>(defeated >> 8));
}

Record Took(const std::uint8_t *bytes) {
    return {.seen = bytes[0] != 0, .defeated = bytes[2] | (bytes[3] << 8), .dungeons = static_cast<std::uint8_t>(bytes[1] & ((1U << kDungeons) - 1))};
}

void See(Record &record) {
    record.seen = true;
    if (game::selectMapNo >= 0 && game::selectMapNo < kDungeons) {
        record.dungeons |= static_cast<std::uint8_t>(1U << game::selectMapNo);
    }
}

} // namespace

void NoteFloorKind(int slot, int entry) {
    if (slot >= 0 && slot < kSlots) {
        g_floor_kinds[slot] = entry >= 0 && entry < enemies::SpeciesCount() ? entry : -1;
    }
}

void NoteSeen(int slot) {
    if (Record *record = RecordOfSlot(slot); record != nullptr) {
        See(*record);
    }
}

void NoteDefeated(int slot) {
    if (Record *record = RecordOfSlot(slot); record != nullptr) {
        See(*record);
        record->defeated = std::min(record->defeated + 1, static_cast<int>(std::numeric_limits<std::uint16_t>::max()));
    }
}

Record Of(int entry) {
    if (entry >= 0 && entry < kEntries) {
        return g_records[entry];
    }
    const std::string id = enemies::SpeciesId(entry);
    const auto        found = id.empty() ? g_custom.end() : g_custom.find(id);
    return found != g_custom.end() ? found->second : Record{};
}

std::optional<save::ExtensionChunk> SaveChunk() {
    if (std::ranges::none_of(g_records, [](const Record &record) { return record.seen; })) {
        return std::nullopt;
    }
    save::ExtensionChunk chunk{
        .tag = {'B', 'S', 'T', 'Y'},
          .version = kVersion
    };
    for (const Record &record : g_records) {
        Put(chunk.payload, record);
    }
    return chunk;
}

std::optional<save::ExtensionChunk> CustomSaveChunk() {
    if (std::ranges::none_of(g_custom, [](const auto &entry) { return entry.second.seen; })) {
        return std::nullopt;
    }
    save::ExtensionChunk chunk{
        .tag = {'B', 'S', 'T', 'C'},
          .version = kVersion
    };
    // Each met species: its ID's length, its ID, its record.
    for (const auto &[id, record] : g_custom) {
        if (!record.seen) {
            continue;
        }
        chunk.payload.push_back(static_cast<std::uint8_t>(id.size()));
        chunk.payload.insert(chunk.payload.end(), id.begin(), id.end());
        Put(chunk.payload, record);
    }
    return chunk;
}

void LoadCustomChunk(const save::ExtensionChunk *chunk) {
    g_custom.clear();
    if (chunk == nullptr) {
        return;
    }
    if (chunk->version != kVersion) {
        std::println(stderr, "bestiary: the save's custom monsters met cannot be read (version {}); none are met", chunk->version);
        return;
    }
    std::map<std::string, Record, std::less<>> read;
    for (std::size_t at = 0; at < chunk->payload.size();) {
        const std::size_t length = chunk->payload[at];
        if (length == 0 || at + 1 + length + kRecordBytes > chunk->payload.size()) {
            std::println(stderr, "bestiary: the save's custom monsters met are cut short; none are met");
            return;
        }
        std::string id(reinterpret_cast<const char *>(&chunk->payload[at + 1]), length);
        read[std::move(id)] = Took(&chunk->payload[at + 1 + length]);
        at += 1 + length + kRecordBytes;
    }
    g_custom = std::move(read);
}

void LoadChunk(const save::ExtensionChunk *chunk) {
    g_records = {};
    if (chunk == nullptr) {
        return;
    }
    if (chunk->version != kVersion || chunk->payload.size() % kRecordBytes != 0) {
        std::println(stderr, "bestiary: the save's monsters met cannot be read (version {}); none are met", chunk->version);
        return;
    }
    // A table that grew leaves its new entries unmet; one that shrank drops what it no longer has.
    const std::size_t count = std::min(chunk->payload.size() / kRecordBytes, g_records.size());
    for (std::size_t entry = 0; entry < count; entry++) {
        g_records[entry] = Took(&chunk->payload[entry * kRecordBytes]);
    }
}

void RegisterSaveChunk() {
    save::ExtensionRegister("BSTY", [](game::CSaveData &) { return SaveChunk(); }, LoadChunk);
    save::ExtensionRegister("BSTC", [](game::CSaveData &) { return CustomSaveChunk(); }, LoadCustomChunk);
}

} // namespace dc::journal::bestiary
