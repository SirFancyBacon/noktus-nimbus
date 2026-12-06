#include "data/motion_records.hpp"

#include <cstring>
#include <format>

namespace dc::data::motion_records {

namespace {

std::uint32_t WordAt(const void *bytes, std::size_t at) {
    std::uint32_t value = 0;
    std::memcpy(&value, static_cast<const std::uint8_t *>(bytes) + at, 4);
    return value;
}

} // namespace

std::string Differ(const Records &records, const void *bytes, std::size_t size) {
    if (records.bind) {
        if (records.matrices.size() * 4 != size || std::memcmp(records.matrices.data(), bytes, size) != 0) {
            return "bind matrices";
        }
        return {};
    }
    // As CreateAnimeDataEX walks the file: a 32-byte header (frame, target, type, a spare, key count, more), then the keys.
    std::size_t at = 0;
    std::size_t key = 0;
    for (std::size_t c = 0; c < records.channels.size(); c++) {
        if (at + 32 > size) {
            return std::format("channel {} past the file", c);
        }
        const std::array<std::uint32_t, 4> &channel = records.channels[c];
        if (WordAt(bytes, at) != channel[0] || WordAt(bytes, at + 4) != channel[1] || WordAt(bytes, at + 8) != channel[2] || WordAt(bytes, at + 16) != channel[3]) {
            return std::format("channel {}'s header", c);
        }
        const std::size_t count = channel[3];
        if (at + 32 + count * 32 > size || key + count > records.keys.size() ||
            (count > 0 && std::memcmp(static_cast<const std::uint8_t *>(bytes) + at + 32, records.keys[key].data(), count * 32) != 0)) {
            return std::format("channel {}'s keys", c);
        }
        const bool more = WordAt(bytes, at + 20) != 0;
        at += 32 + count * 32;
        key += count;
        if (more != (c + 1 < records.channels.size())) {
            return std::format("the file's channels end otherwise than at {}", c + 1);
        }
    }
    return {};
}

} // namespace dc::data::motion_records
