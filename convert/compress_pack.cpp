#include "compress_pack.hpp"

#include <bc7enc/bc7enc.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <atomic>
#include <climits>
#include <cmath>
#include <format>
#include <fstream>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>

#include "surface_detail.hpp"

// stb_image, kept to this file (its functions static here): the pack's PNGs.
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#include <stb/stb_image.h>

namespace noktus::convert {

namespace {

// Levels packed with Zstandard at this level: BC blocks pack little, so a quick one loses next to nothing.
constexpr int kZstdLevel = 9;

std::uint8_t Byte(float value) { return static_cast<std::uint8_t>(std::clamp(std::lround(value), 0L, 255L)); }

// The level below `above` as Noktus's mips.comp makes a colour texture's: each texel the four it covers, their colours weighted by their
// alpha (a clear texel's colour never darkens a cutout's edge), their plain average where all four are clear; the edge texel taken again
// where a size doesn't halve evenly.
Rgba8 HalveColour(const Rgba8 &above) {
    Rgba8 below{std::max(above.width / 2, 1u), std::max(above.height / 2, 1u), {}};
    below.rgba.resize(std::size_t(below.width) * below.height * 4);
    for (std::uint32_t y = 0; y < below.height; y++) {
        for (std::uint32_t x = 0; x < below.width; x++) {
            float weighted[3] = {};
            float plain[3] = {};
            float alpha = 0.0f;
            for (std::uint32_t d = 0; d < 4; d++) {
                const std::uint32_t  sx = std::min(x * 2 + d % 2, above.width - 1);
                const std::uint32_t  sy = std::min(y * 2 + d / 2, above.height - 1);
                const unsigned char *texel = &above.rgba[(std::size_t(sy) * above.width + sx) * 4];
                const float          a = texel[3] / 255.0f;
                for (int c = 0; c < 3; c++) {
                    weighted[c] += texel[c] / 255.0f * a;
                    plain[c] += texel[c] / 255.0f;
                }
                alpha += a;
            }
            unsigned char *out = &below.rgba[(std::size_t(y) * below.width + x) * 4];
            for (int c = 0; c < 3; c++) {
                out[c] = Byte((alpha > 0.0f ? weighted[c] / alpha : plain[c] / 4.0f) * 255.0f);
            }
            out[3] = Byte(alpha / 4.0f * 255.0f);
        }
    }
    return below;
}

// The level below as the game's host makes a surface map's (noktus_host.cpp HalveMap): each texel the mean of the four it covers; a normal
// map's made unit again, its alpha whole.
Rgba8 HalveMap(const Rgba8 &above, bool normal) {
    Rgba8 below{std::max(above.width / 2, 1u), std::max(above.height / 2, 1u), {}};
    below.rgba.resize(std::size_t(below.width) * below.height * 4);
    for (std::uint32_t y = 0; y < below.height; y++) {
        for (std::uint32_t x = 0; x < below.width; x++) {
            float sum[4] = {};
            for (std::uint32_t d = 0; d < 4; d++) {
                const std::uint32_t sx = std::min(x * 2 + d % 2, above.width - 1);
                const std::uint32_t sy = std::min(y * 2 + d / 2, above.height - 1);
                for (int c = 0; c < 4; c++) {
                    sum[c] += above.rgba[(std::size_t(sy) * above.width + sx) * 4 + c] / 4.0f;
                }
            }
            unsigned char *texel = &below.rgba[(std::size_t(y) * below.width + x) * 4];
            if (normal) {
                float v[3];
                for (int c = 0; c < 3; c++) {
                    v[c] = sum[c] / 127.5f - 1.0f;
                }
                const float length = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
                for (int c = 0; c < 3; c++) {
                    texel[c] = Byte(((length > 1e-6f ? v[c] / length : (c == 2 ? 1.0f : 0.0f)) + 1.0f) * 127.5f);
                }
                texel[3] = 255;
            } else {
                for (int c = 0; c < 4; c++) {
                    texel[c] = Byte(sum[c]);
                }
            }
        }
    }
    return below;
}

// The four by four texels of a block, the edge's taken again past a level's edge, as RGBA.
void BlockTexels(const Rgba8 &level, std::uint32_t bx, std::uint32_t by, unsigned char out[64]) {
    for (std::uint32_t i = 0; i < 16; i++) {
        const std::uint32_t x = std::min(bx * 4 + i % 4, level.width - 1);
        const std::uint32_t y = std::min(by * 4 + i / 4, level.height - 1);
        std::copy_n(&level.rgba[(std::size_t(y) * level.width + x) * 4], 4, out + i * 4);
    }
}

// Every row of blocks of a level done by `encode`, shared among the machine's threads.
template <typename Encode>
void EachBlockRow(std::uint32_t rows, Encode &&encode) {
    const unsigned             workers = std::max(1u, std::min(std::thread::hardware_concurrency(), rows));
    std::atomic<std::uint32_t> next{0};
    std::vector<std::thread>   threads;
    for (unsigned t = 0; t < workers; t++) {
        threads.emplace_back([&] {
            for (std::uint32_t row = next++; row < rows; row = next++) {
                encode(row);
            }
        });
    }
    for (std::thread &thread : threads) {
        thread.join();
    }
}

// An opaque block bc7enc wrote in mode 6 made whole again: mode 6 keeps alpha as two 7-bit endpoints with a low bit each, shared with the
// colour, and where bc7enc picks a low bit of 0 for the colour the alpha reads 254, which the renderer takes for a see-through picture (no
// shadow, blended). Both alpha endpoints set to 127 and both low bits to 1 give 255 to every texel; the colour endpoints those low bits
// end move by one level at most.
void KeepOpaque(unsigned char *block) {
    if ((block[0] & 0x7F) != 0x40) {
        return; // not mode 6 (bits 0 to 5 clear, bit 6 set): mode 1 has no alpha, always whole
    }
    const auto set = [&](unsigned bit) { block[bit / 8] = static_cast<unsigned char>(block[bit / 8] | (1u << (bit % 8))); };
    for (unsigned bit = 49; bit <= 64; bit++) { // alpha's endpoints (49 to 62), then the two low bits (63, 64)
        set(bit);
    }
}

Bytes EncodeBc7(const Rgba8 &level, bool perceptual) {
    static std::once_flag ready;
    std::call_once(ready, [] { bc7enc_compress_block_init(); });
    bc7enc_compress_block_params params;
    bc7enc_compress_block_params_init(&params);
    if (!perceptual) {
        bc7enc_compress_block_params_init_linear_weights(&params);
    }
    params.m_uber_level = BC7ENC_MAX_UBER_LEVEL;
    params.m_max_partitions = BC7ENC_MAX_PARTITIONS;
    const std::uint32_t across = (level.width + 3) / 4;
    const std::uint32_t down = (level.height + 3) / 4;
    Bytes               out(std::size_t(across) * down * 16);
    // A block whose alpha is only clear and whole (a cutout's edge) in mode 5, whose alpha has endpoints and indices of its own: kept exactly
    // clear and whole, as the game classes a cutout's draws by it, where the modes sharing indices with the colour would leave it between.
    bc7enc_compress_block_params cutout = params;
    cutout.m_mode_mask = 1u << 5;
    EachBlockRow(down, [&](std::uint32_t by) {
        unsigned char texels[64];
        for (std::uint32_t bx = 0; bx < across; bx++) {
            BlockTexels(level, bx, by, texels);
            bool clear = false;
            bool between = false;
            for (int i = 0; i < 16; i++) {
                clear = clear || texels[i * 4 + 3] == 0;
                between = between || (texels[i * 4 + 3] != 0 && texels[i * 4 + 3] != 255);
            }
            unsigned char *block = &out[(std::size_t(by) * across + bx) * 16];
            if (!bc7enc_compress_block(block, texels, clear && !between ? &cutout : &params)) {
                KeepOpaque(block); // false: every texel whole, compressed as an opaque block
            }
        }
    });
    return out;
}

// A picture's pixels from the PNG the glTF names. None (with why) where it can't be read, or the pack holds only the KTX2 of its name: that's
// left as it is, as the KTX2 written would be that very file (its only full picture, lost to the compression).
std::optional<Rgba8> ReadPicture(const std::filesystem::path &png, std::string &why) {
    Bytes         bytes;
    std::ifstream stream(png, std::ios::binary);
    if (stream) {
        bytes.assign(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
    }
    if (bytes.empty()) {
        std::filesystem::path ktx2 = png;
        ktx2.replace_extension(".ktx2");
        std::error_code error;
        why = std::filesystem::exists(ktx2, error) ? "it's held only as a KTX2; keep its PNG beside it to compress it from"
                                                   : "its file isn't there";
        return std::nullopt;
    }
    int            width = 0;
    int            height = 0;
    int            channels = 0;
    unsigned char *pixels = bytes.size() <= static_cast<std::size_t>(INT_MAX)
                                ? stbi_load_from_memory(bytes.data(), static_cast<int>(bytes.size()), &width, &height, &channels, 4)
                                : nullptr;
    if (pixels == nullptr || width <= 0 || height <= 0) {
        stbi_image_free(pixels);
        why = "its PNG can't be read";
        return std::nullopt;
    }
    Rgba8 picture{static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height), Bytes(pixels, pixels + std::size_t(width) * height * 4)};
    stbi_image_free(pixels);
    return picture;
}

// A glTF image's path from the pack's folder: its uri, %-escapes undone; none for one within the file (a buffer, or data:).
std::optional<std::filesystem::path> ImagePath(const std::filesystem::path &gltf, const nlohmann::json &image) {
    if (!image.contains("uri") || !image["uri"].is_string()) {
        return std::nullopt;
    }
    const std::string uri = image["uri"].get<std::string>();
    if (uri.starts_with("data:")) {
        return std::nullopt;
    }
    const auto  hex = [](char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10
                                                                       : c >= 'A' && c <= 'F'   ? c - 'A' + 10
                                                                                                : -1; };
    std::string path;
    for (std::size_t i = 0; i < uri.size(); i++) {
        if (uri[i] == '%' && i + 2 < uri.size() && hex(uri[i + 1]) >= 0 && hex(uri[i + 2]) >= 0) {
            path.push_back(static_cast<char>(hex(uri[i + 1]) * 16 + hex(uri[i + 2])));
            i += 2;
        } else {
            path.push_back(uri[i]);
        }
    }
    return (gltf.parent_path() / std::filesystem::path(std::u8string(path.begin(), path.end()))).lexically_normal();
}

// A picture left as it is: a compressed KTX2 of its name from a run before (this command's) taken away, as the game would draw that in its
// place.
void ForgetCompressed(const std::filesystem::path &png, const std::string &name, const Report &report) {
    std::error_code error;
    if (!std::filesystem::is_regular_file(png, error)) {
        return; // the KTX2 may be the pack's only copy of it
    }
    std::filesystem::path ktx2 = png;
    ktx2.replace_extension(".ktx2");
    std::ifstream stream(ktx2, std::ios::binary);
    if (!stream) {
        return;
    }
    unsigned char header[16] = {};
    stream.read(reinterpret_cast<char *>(header), sizeof header);
    const std::uint32_t format = header[12] | header[13] << 8 | header[14] << 16 | static_cast<std::uint32_t>(header[15]) << 24;
    const bool          whole = stream.gcount() == sizeof header;
    stream.close();
    if (whole && (format == 145 || format == 141)) { // BC7, BC5: written compressed
        std::filesystem::remove(ktx2, error);
        report.say(std::format("{}: its compressed KTX2 from before taken away", name));
    }
}

} // namespace

std::vector<Rgba8> PictureLevels(const Rgba8 &picture, PictureKind kind) {
    std::vector<Rgba8> levels = {picture};
    while (levels.back().width > 1 || levels.back().height > 1) {
        levels.push_back(kind == PictureKind::Colour ? HalveColour(levels.back())
                                                     : HalveMap(levels.back(), kind == PictureKind::Normal || kind == PictureKind::NormalDown));
    }
    return levels;
}

Bytes CompressLevel(const Rgba8 &level, PictureKind kind) {
    if (kind == PictureKind::Normal) {
        Rgba8 down = level;
        for (std::size_t i = 1; i < down.rgba.size(); i += 4) {
            down.rgba[i] = static_cast<unsigned char>(255 - down.rgba[i]); // glTF's green up the picture, turned down it as the game draws
        }
        return EncodeBc5(down);
    }
    if (kind == PictureKind::NormalDown) {
        return EncodeBc5(level); // a game texture's normal map, its green down the picture already (docs/SURFACE_DETAIL.md)
    }
    return EncodeBc7(level, kind == PictureKind::Colour || kind == PictureKind::Glow);
}

Bytes CompressPicture(const Rgba8 &picture, PictureKind kind) {
    const std::vector<Rgba8> levels = PictureLevels(picture, kind);
    std::vector<Bytes>       blocks;
    blocks.reserve(levels.size());
    for (const Rgba8 &level : levels) {
        blocks.push_back(CompressLevel(level, kind));
    }
    const bool normal = kind == PictureKind::Normal || kind == PictureKind::NormalDown;
    return Ktx2BlockLevels(picture.width, picture.height, normal ? BlockFormat::Bc5 : BlockFormat::Bc7, blocks, kZstdLevel);
}

std::optional<PictureKind> GameTextureKind(std::string_view relative) {
    const auto lower = [](std::string_view text) {
        std::string out(text);
        std::ranges::transform(out, out.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; });
        return out;
    };
    const std::string path = lower(relative);
    if (!path.starts_with("textures/") || !path.ends_with(".png")) {
        return std::nullopt;
    }
    std::string_view stem(path);
    stem.remove_prefix(stem.rfind('/') + 1);
    stem.remove_suffix(4);
    PictureKind kind = PictureKind::Colour;
    if (stem.ends_with("_n") || stem.ends_with("_o")) {
        kind = stem.back() == 'n' ? PictureKind::NormalDown : PictureKind::Data;
        stem.remove_suffix(2);
    }
    // <name>_img-<hex>_<n>: the picture's number after the document's name.
    const std::size_t number = stem.rfind('_');
    if (number == std::string_view::npos || number + 1 == stem.size() ||
        !std::ranges::all_of(stem.substr(number + 1), [](char c) { return c >= '0' && c <= '9'; })) {
        return std::nullopt;
    }
    const std::string_view document = stem.substr(0, number);
    const std::size_t      img = document.rfind("_img-");
    if (img == std::string_view::npos || img == 0 || img + 5 == document.size() ||
        !std::ranges::all_of(document.substr(img + 5), [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); })) {
        return std::nullopt;
    }
    return kind;
}

CompressSummary CompressPack(const std::filesystem::path &pack, const Report &report) {
    CompressSummary summary;
    // Every picture the pack's glTF files use, by its path, with what each use asks of it.
    std::map<std::filesystem::path, std::vector<PictureKind>> uses;
    for (const auto &entry : std::filesystem::recursive_directory_iterator(pack)) {
        if (!entry.is_regular_file()) {
            continue;
        }
        const std::filesystem::path &file = entry.path();
        // A picture at a game texture's path: what its name says it is.
        if (const std::optional<PictureKind> kind = GameTextureKind(file.lexically_relative(pack).generic_string())) {
            uses[file.lexically_normal()].push_back(*kind);
            continue;
        }
        if (file.extension() == ".glb") {
            report.say(std::format("{}: a .glb's pictures are within it and stay as they are; export it as .gltf with its pictures beside it to compress them",
                                   file.lexically_relative(pack).generic_string()));
            continue;
        }
        if (file.extension() != ".gltf") {
            continue;
        }
        std::ifstream  stream(file);
        nlohmann::json gltf = nlohmann::json::parse(stream, nullptr, false);
        if (gltf.is_discarded() || !gltf.is_object()) {
            report.say(std::format("{}: not a glTF that can be read; left as it is", file.lexically_relative(pack).generic_string()));
            continue;
        }
        summary.models++;
        const auto           list = [&](const char *key) { return gltf.contains(key) && gltf[key].is_array() ? gltf[key] : nlohmann::json::array(); };
        const nlohmann::json images = list("images");
        const nlohmann::json textures = list("textures");
        const auto           use = [&](const nlohmann::json &info, PictureKind kind) {
            if (!info.is_object() || !info.contains("index") || !info["index"].is_number_unsigned()) {
                return;
            }
            const std::size_t texture = info["index"].get<std::size_t>();
            if (texture >= textures.size() || !textures[texture].is_object() || !textures[texture].contains("source") ||
                !textures[texture]["source"].is_number_unsigned()) {
                return;
            }
            const std::size_t image = textures[texture]["source"].get<std::size_t>();
            if (image >= images.size() || !images[image].is_object()) {
                return;
            }
            const std::optional<std::filesystem::path> path = ImagePath(file, images[image]);
            if (!path) {
                return;
            }
            // Only the pack's own pictures: a path leading out of its folder is left alone.
            const std::filesystem::path inside = path->lexically_relative(std::filesystem::path(pack).lexically_normal());
            if (inside.empty() || *inside.begin() == "..") {
                report.say(std::format("{}: a picture outside the pack ({}) is left as it is", file.lexically_relative(pack).generic_string(),
                                       path->generic_string()));
                return;
            }
            uses[*path].push_back(kind);
        };
        const auto member = [](const nlohmann::json &object, const char *key) {
            return object.is_object() && object.contains(key) ? object[key] : nlohmann::json();
        };
        // The image a texture info names, or none.
        const auto image_of = [&](const nlohmann::json &info) -> std::optional<std::size_t> {
            if (!info.is_object() || !info.contains("index") || !info["index"].is_number_unsigned()) {
                return std::nullopt;
            }
            const std::size_t texture = info["index"].get<std::size_t>();
            if (texture >= textures.size() || !textures[texture].is_object() || !textures[texture].contains("source") ||
                !textures[texture]["source"].is_number_unsigned()) {
                return std::nullopt;
            }
            return textures[texture]["source"].get<std::size_t>();
        };
        for (const nlohmann::json &material : list("materials")) {
            const nlohmann::json pbr = member(material, "pbrMetallicRoughness");
            use(member(pbr, "baseColorTexture"), PictureKind::Colour);
            use(member(pbr, "metallicRoughnessTexture"), PictureKind::Data);
            use(member(material, "occlusionTexture"), PictureKind::Data);
            use(member(material, "normalTexture"), PictureKind::Normal);
            // A light whose glow is its own colour picture: the game draws it from that picture alone, made no map of its own.
            const std::optional<std::size_t> glow = image_of(member(material, "emissiveTexture"));
            if (!glow || glow != image_of(member(pbr, "baseColorTexture"))) {
                use(member(material, "emissiveTexture"), PictureKind::Glow);
            }
        }
    }
    for (auto &[path, kinds] : uses) {
        const std::string name = path.lexically_relative(pack).generic_string();
        std::ranges::sort(kinds);
        kinds.erase(std::ranges::unique(kinds).begin(), kinds.end());
        if (kinds.size() > 1) {
            report.say(std::format("{}: used as more than one kind of picture; left as it is", name));
            summary.kept++;
            ForgetCompressed(path, name, report);
            continue;
        }
        std::string                why;
        const std::optional<Rgba8> picture = ReadPicture(path, why);
        if (!picture) {
            report.say(std::format("{}: {}; left as it is", name, why));
            summary.kept++;
            continue;
        }
        std::filesystem::path out = path;
        out.replace_extension(".ktx2");
        Bytes file;
        try {
            file = CompressPicture(*picture, kinds.front());
        } catch (const std::exception &error) {
            report.say(std::format("{}: {}; left as it is", name, error.what()));
            summary.kept++;
            continue;
        }
        std::ofstream stream(out, std::ios::binary | std::ios::trunc);
        stream.write(reinterpret_cast<const char *>(file.data()), static_cast<std::streamsize>(file.size()));
        if (!stream) {
            Fail("couldn't write {}", out.generic_string());
        }
        const char *what = kinds.front() == PictureKind::Normal || kinds.front() == PictureKind::NormalDown ? "BC5 normal map"
                           : kinds.front() == PictureKind::Data ? "BC7 occlusion, roughness and metal"
                           : kinds.front() == PictureKind::Glow ? "BC7 light of its own"
                                                                : "BC7 colour";
        report.say(std::format("{}: {} by {}, {}, {} KB", name, picture->width, picture->height, what, file.size() / 1024));
        summary.pictures++;
    }
    if (summary.pictures > 0) {
        report.say("the game draws each KTX2 in place of its PNG: run this again after changing a PNG, or delete its KTX2");
    }
    return summary;
}

} // namespace noktus::convert
