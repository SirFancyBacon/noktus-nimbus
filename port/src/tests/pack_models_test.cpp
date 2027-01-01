// Models from datapacks (data/pack_models.hpp): a pack's glTF read and checked against the frames of the model it replaces, on a small
// skinned model made here.

#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <span>
#include <string>
#include <vector>

#include "compress_pack.hpp" // the converter's KTX2 writer, for compressed pictures
#include "data/pack_models.hpp"
#include "game/pack_model_draw.hpp"
#include "gfx/gfx.hpp"
#include "ktx2.hpp"
#include "platform/datapacks.hpp"
#include "tests/platform_fixture.hpp"

namespace {

using dc::data::pack_models::Read;

// A quad bound to two joints ("root" and "head", its codes after "__" as the game's frames have them), its buffer beside it.
struct Fixture {
    std::vector<std::uint8_t> bin;
    std::string               gltf;

    template <class T>
    std::size_t Put(const std::vector<T> &values) {
        while (bin.size() % 4 != 0) {
            bin.push_back(0);
        }
        const std::size_t at = bin.size();
        bin.resize(at + values.size() * sizeof(T));
        std::memcpy(bin.data() + at, values.data(), values.size() * sizeof(T));
        return at;
    }

    explicit Fixture(std::string_view joint = "head__x", std::string_view picture_extras = R"({"game_texture": "c01d03"})", int mode = 4) {
        const std::size_t positions = Put(std::vector<float>{0, 0, 0, 1, 0, 0, 1, 1, 0, 0, 1, 0});
        const std::size_t normals = Put(std::vector<float>{0, 0, 1, 0, 0, 1, 0, 0, 1, 0, 0, 1});
        const std::size_t joints = Put(std::vector<std::uint16_t>{0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0});
        const std::size_t weights = Put(std::vector<float>{1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0});
        const std::size_t indices = Put(std::vector<std::uint16_t>{0, 1, 2, 0, 2, 3});
        const std::size_t binds = Put(std::vector<float>{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, -1, 0, 1});
        gltf = std::format(R"({{
  "asset": {{"version": "2.0"}},
  "buffers": [{{"uri": "model.bin", "byteLength": {}}}],
  "bufferViews": [
    {{"buffer": 0, "byteOffset": {}, "byteLength": 48}}, {{"buffer": 0, "byteOffset": {}, "byteLength": 48}},
    {{"buffer": 0, "byteOffset": {}, "byteLength": 32}}, {{"buffer": 0, "byteOffset": {}, "byteLength": 64}},
    {{"buffer": 0, "byteOffset": {}, "byteLength": 12}}, {{"buffer": 0, "byteOffset": {}, "byteLength": 128}}],
  "accessors": [
    {{"bufferView": 0, "componentType": 5126, "count": 4, "type": "VEC3", "min": [0, 0, 0], "max": [1, 1, 0]}},
    {{"bufferView": 1, "componentType": 5126, "count": 4, "type": "VEC3"}},
    {{"bufferView": 2, "componentType": 5123, "count": 4, "type": "VEC4"}},
    {{"bufferView": 3, "componentType": 5126, "count": 4, "type": "VEC4"}},
    {{"bufferView": 4, "componentType": 5123, "count": 6, "type": "SCALAR"}},
    {{"bufferView": 5, "componentType": 5126, "count": 2, "type": "MAT4"}}],
  "images": [{{"uri": "missing.png", "extras": {}}}],
  "textures": [{{"source": 0}}],
  "materials": [{{"pbrMetallicRoughness": {{"baseColorTexture": {{"index": 0}}}}, "alphaMode": "MASK", "extras": {{"game_codes": "v"}}}}],
  "meshes": [{{"primitives": [{{"attributes": {{"POSITION": 0, "NORMAL": 1, "JOINTS_0": 2, "WEIGHTS_0": 3}}, "indices": 4, "material": 0, "mode": {}}}]}}],
  "skins": [{{"joints": [1, 2], "inverseBindMatrices": 5}}],
  "nodes": [{{"name": "body", "mesh": 0, "skin": 0}}, {{"name": "root", "children": [2]}}, {{"name": "{}", "translation": [0, 1, 0]}}],
  "scenes": [{{"nodes": [0, 1]}}], "scene": 0
}})",
                           bin.size(), positions, normals, joints, weights, indices, binds, picture_extras, mode, joint);
    }

    std::shared_ptr<const dc::data::pack_models::Model> Read(std::string &why) const {
        const std::array<std::string, 3> frames = {"root", "HEAD__v", "hat"};
        const auto neighbour = [&](std::string_view path, std::vector<std::uint8_t> &bytes) {
            if (path != "chara/c01d/model.bin") {
                return false;
            }
            bytes = bin;
            return true;
        };
        const std::span<const std::uint8_t> file(reinterpret_cast<const std::uint8_t *>(gltf.data()), gltf.size());
        return dc::data::pack_models::Read(file, "chara/c01d/c01d.gltf", frames, neighbour, why);
    }
};

// A model drawn on its own (generated vegetation): its pictures beside it, the leaves' normal and occlusion maps named by their paths, and its
// roughness map (packed with the occlusion, as glTF packs them) and factor.
TEST(PackModels, MaterialsKeepTheirNormalAndOcclusionMaps) {
    const std::filesystem::path png = std::filesystem::temp_directory_path() / std::format("dc_pack_models_{}.png", dc::test::ProcessId());
    const std::array<std::uint8_t, 4> pixel = {128, 128, 255, 255};
    ASSERT_TRUE(gfx::WritePng(png, pixel.data(), 1, 1));
    std::ifstream                   in(png, std::ios::binary);
    const std::vector<std::uint8_t> picture((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    in.close();
    std::filesystem::remove(png);

    std::vector<std::uint8_t> bin(96 + 6 * 2);
    const std::array<float, 12> positions = {0, 0, 0, 1, 0, 0, 1, 1, 0, 0, 1, 0};
    const std::array<float, 12> normals = {0, 0, 1, 0, 0, 1, 0, 0, 1, 0, 0, 1};
    const std::array<std::uint16_t, 6> indices = {0, 1, 2, 0, 2, 3};
    std::memcpy(bin.data(), positions.data(), 48);
    std::memcpy(bin.data() + 48, normals.data(), 48);
    std::memcpy(bin.data() + 96, indices.data(), 12);
    const std::string gltf = std::format(R"({{
  "asset": {{"version": "2.0"}},
  "buffers": [{{"uri": "crown.bin", "byteLength": {}}}],
  "bufferViews": [{{"buffer": 0, "byteOffset": 0, "byteLength": 48}}, {{"buffer": 0, "byteOffset": 48, "byteLength": 48}},
                  {{"buffer": 0, "byteOffset": 96, "byteLength": 12}}],
  "accessors": [{{"bufferView": 0, "componentType": 5126, "count": 4, "type": "VEC3", "min": [0, 0, 0], "max": [1, 1, 0]}},
                {{"bufferView": 1, "componentType": 5126, "count": 4, "type": "VEC3"}},
                {{"bufferView": 2, "componentType": 5123, "count": 6, "type": "SCALAR"}}],
  "images": [{{"uri": "leaves_color.png"}}, {{"uri": "leaves_normal.png"}}, {{"uri": "../shared/leaves_orm.png"}}],
  "textures": [{{"source": 0}}, {{"source": 1}}, {{"source": 2}}],
  "materials": [{{"pbrMetallicRoughness": {{"baseColorTexture": {{"index": 0}}, "metallicRoughnessTexture": {{"index": 2}}, "roughnessFactor": 0.8}},
                  "normalTexture": {{"index": 1, "scale": 0.7}}, "occlusionTexture": {{"index": 2}}}}],
  "meshes": [{{"primitives": [{{"attributes": {{"POSITION": 0, "NORMAL": 1}}, "indices": 2, "material": 0}}]}}],
  "nodes": [{{"name": "lod0", "mesh": 0}}],
  "scenes": [{{"nodes": [0]}}], "scene": 0
}})",
                                         bin.size());
    const auto neighbour = [&](std::string_view path, std::vector<std::uint8_t> &bytes) {
        if (path == "vegetation/tree/crown.bin") {
            bytes = bin;
            return true;
        }
        if (path == "vegetation/tree/leaves_color.png" || path == "vegetation/tree/leaves_normal.png" || path == "vegetation/shared/leaves_orm.png") {
            bytes = picture;
            return true;
        }
        return false;
    };
    std::string why;
    const auto  model = Read(std::span(reinterpret_cast<const std::uint8_t *>(gltf.data()), gltf.size()), "vegetation/tree/crown.gltf", {}, neighbour, why);
    ASSERT_NE(model, nullptr) << why;
    ASSERT_EQ(model->materials.size(), 1u);
    EXPECT_EQ(model->materials[0].picture, 0u);
    EXPECT_EQ(model->materials[0].normal, 1u);
    EXPECT_FLOAT_EQ(model->materials[0].normal_scale, 0.7f) << "drawn as its maker scaled it";
    EXPECT_EQ(model->materials[0].occlusion, 2u);
    EXPECT_EQ(model->materials[0].roughness, 2u) << "its roughness packed with its occlusion, glTF's way";
    EXPECT_FLOAT_EQ(model->materials[0].roughness_factor, 0.8f);
    EXPECT_FLOAT_EQ(model->materials[0].metal_factor, 1.0f) << "glTF's, left out";
    EXPECT_FALSE(model->materials[0].glows);

    // Light of its own: from a map with or without a base picture, or its colour over one; glowing with its own picture, or by its colour with
    // none, it's a light, as the game's are.
    const auto glow_of = [&](std::string_view material) {
        std::string       changed = gltf;
        const std::size_t from = changed.find(R"("materials": [)") + 14;
        changed.replace(from, changed.find(R"("meshes")") - from, std::string(material) + "],\n  ");
        const auto read = Read(std::span(reinterpret_cast<const std::uint8_t *>(changed.data()), changed.size()), "vegetation/tree/crown.gltf", {}, neighbour, why);
        EXPECT_NE(read, nullptr) << why;
        return read ? std::pair{read->materials.at(0).glows, read->materials.at(0).look.light} : std::pair{false, false};
    };
    const std::pair added{true, false};
    const std::pair light{false, true};
    EXPECT_EQ(glow_of(R"({"pbrMetallicRoughness": {"baseColorTexture": {"index": 0}}, "emissiveTexture": {"index": 1}, "emissiveFactor": [1, 1, 1]})"), added);
    EXPECT_EQ(glow_of(R"({"emissiveTexture": {"index": 1}, "emissiveFactor": [1, 1, 1]})"), added);
    EXPECT_EQ(glow_of(R"({"pbrMetallicRoughness": {"baseColorTexture": {"index": 0}}, "emissiveFactor": [1, 0, 0]})"), added);
    EXPECT_EQ(glow_of(R"({"pbrMetallicRoughness": {"baseColorTexture": {"index": 0}}, "emissiveTexture": {"index": 0}, "emissiveFactor": [1, 1, 1]})"), light);
    EXPECT_EQ(glow_of(R"({"emissiveFactor": [1, 1, 1]})"), light);
    ASSERT_EQ(model->pictures.size(), 3u);
    EXPECT_EQ(model->pictures[1].path, "vegetation/tree/leaves_normal.png");
    EXPECT_EQ(model->pictures[2].path, "vegetation/shared/leaves_orm.png") << "from the data's root";
    EXPECT_FALSE(model->nodes[0].frame.has_value()) << "read with no frames";
}

// A picture beside the model may be held as the KTX2 of the name its file gives as a PNG (as the data holds the game's own), or the other
// way round, and is read the same, the KTX2 where the pack has both; its path stays the name the file gives. One there in neither form is
// refused.
TEST(PackModels, APictureMayBeHeldAsItsKtx2) {
    const std::filesystem::path png_file = std::filesystem::temp_directory_path() / std::format("dc_pack_ktx2_{}.png", dc::test::ProcessId());
    const std::array<std::uint8_t, 4> red = {200, 30, 10, 255};
    const std::array<std::uint8_t, 4> blue = {10, 40, 220, 255};
    ASSERT_TRUE(gfx::WritePng(png_file, blue.data(), 1, 1));
    std::ifstream                   in(png_file, std::ios::binary);
    const std::vector<std::uint8_t> png((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    in.close();
    std::filesystem::remove(png_file);
    const std::vector<std::uint8_t> ktx2 = dcdata::ktx2::Encode(1, 1, red);
    ASSERT_FALSE(ktx2.empty());
    std::vector<std::uint8_t> base_ktx2 = ktx2; // thing_base.ktx2, changed below

    std::vector<std::uint8_t>          bin(72 + 6);
    const std::array<float, 9>         positions = {0, 0, 0, 1, 0, 0, 1, 1, 0};
    const std::array<float, 9>         normals = {0, 0, 1, 0, 0, 1, 0, 0, 1};
    const std::array<std::uint16_t, 3> indices = {0, 1, 2};
    std::memcpy(bin.data(), positions.data(), 36);
    std::memcpy(bin.data() + 36, normals.data(), 36);
    std::memcpy(bin.data() + 72, indices.data(), 6);
    const auto gltf_naming = [&](std::string_view first, std::string_view second) {
        return std::format(R"({{
  "asset": {{"version": "2.0"}},
  "buffers": [{{"uri": "thing.bin", "byteLength": {}}}],
  "bufferViews": [{{"buffer": 0, "byteOffset": 0, "byteLength": 36}}, {{"buffer": 0, "byteOffset": 36, "byteLength": 36}},
                  {{"buffer": 0, "byteOffset": 72, "byteLength": 6}}],
  "accessors": [{{"bufferView": 0, "componentType": 5126, "count": 3, "type": "VEC3", "min": [0, 0, 0], "max": [1, 1, 0]}},
                {{"bufferView": 1, "componentType": 5126, "count": 3, "type": "VEC3"}},
                {{"bufferView": 2, "componentType": 5123, "count": 3, "type": "SCALAR"}}],
  "images": [{{"uri": "{}"}}, {{"uri": "{}"}}],
  "textures": [{{"source": 0}}, {{"source": 1}}],
  "materials": [{{"pbrMetallicRoughness": {{"baseColorTexture": {{"index": 0}}}}, "emissiveTexture": {{"index": 1}}, "emissiveFactor": [1, 1, 1]}}],
  "meshes": [{{"primitives": [{{"attributes": {{"POSITION": 0, "NORMAL": 1}}, "indices": 2, "material": 0}}]}}],
  "nodes": [{{"name": "lod0", "mesh": 0}}],
  "scenes": [{{"nodes": [0]}}], "scene": 0
}})",
                           bin.size(), first, second);
    };
    // The pack holds thing_base.ktx2 and thing_glow.png.
    const auto neighbour = [&](std::string_view path, std::vector<std::uint8_t> &bytes) {
        if (path == "items/thing.bin") {
            bytes = bin;
            return true;
        }
        if (path == "items/thing_base.ktx2") {
            bytes = base_ktx2;
            return true;
        }
        if (path == "items/thing_glow.png" || path == "items/both.png") {
            bytes = png;
            return true;
        }
        if (path == "items/both.ktx2") {
            bytes = ktx2;
            return true;
        }
        return false;
    };
    const auto read = [&](std::string_view first, std::string_view second, std::string &why) {
        const std::string gltf = gltf_naming(first, second);
        return Read(std::span(reinterpret_cast<const std::uint8_t *>(gltf.data()), gltf.size()), "items/thing.gltf", {}, neighbour, why);
    };
    std::string why;
    for (const auto &[first, second] : {std::pair<std::string_view, std::string_view>{"thing_base.png", "thing_glow.png"},
                                        {"thing_base.ktx2", "thing_glow.ktx2"},
                                        {"thing_base.PNG", "thing_glow.KTX2"}}) {
        const auto model = read(first, second, why);
        ASSERT_NE(model, nullptr) << first << ": " << why;
        ASSERT_EQ(model->pictures.size(), 2u);
        EXPECT_EQ(model->pictures[0].rgba, std::vector<std::uint8_t>(red.begin(), red.end())) << first << ": its KTX2";
        EXPECT_EQ(model->pictures[1].rgba, std::vector<std::uint8_t>(blue.begin(), blue.end())) << second << ": its PNG";
        EXPECT_EQ(model->pictures[0].path, std::string("items/") + std::string(first)) << "the name its file gives";
    }
    const auto both = read("both.png", "thing_glow.png", why);
    ASSERT_NE(both, nullptr) << why;
    EXPECT_EQ(both->pictures[0].rgba, std::vector<std::uint8_t>(red.begin(), red.end())) << "the KTX2 where the pack has both, as its maps are found";
    EXPECT_EQ(read("thing_base.png", "thing_none.png", why), nullptr) << "a picture there in neither form";
    EXPECT_NE(why.find("picture 1"), std::string::npos) << why;
    EXPECT_EQ(read("thing_base.jpg", "thing_glow.png", why), nullptr) << "only a PNG's or a KTX2's name is held as the other";

    // Compressed for the GPU: held as its blocks. One broken, or of blocks a model's picture can't be, says so as the blocks' reader
    // finds it (docs/MODEL_FRAMEWORK.md, "Compressed pictures: the format"), not as the RGBA8 reader would.
    const std::vector<noktus::convert::Bytes> one_block = {noktus::convert::Bytes(16, 0x20)};
    base_ktx2 = noktus::convert::Ktx2BlockLevels(1, 1, noktus::convert::BlockFormat::Bc7, one_block, 9);
    const auto compressed = read("thing_base.png", "thing_glow.png", why);
    ASSERT_NE(compressed, nullptr) << why;
    ASSERT_NE(compressed->pictures[0].blocks, nullptr);
    EXPECT_EQ(compressed->pictures[0].blocks->format, dc::render::BlockPicture::Format::Bc7);
    base_ktx2.resize(base_ktx2.size() - 1);
    EXPECT_EQ(read("thing_base.png", "thing_glow.png", why), nullptr) << "its last level cut short";
    EXPECT_NE(why.find("picture 0 can't be read: KTX2 level lies past the file's end"), std::string::npos) << why;
    const std::vector<noktus::convert::Bytes> one_bc4 = {noktus::convert::Bytes(8, 0x20)};
    base_ktx2 = noktus::convert::Ktx2BlockLevels(1, 1, noktus::convert::BlockFormat::Bc4, one_bc4, 9);
    EXPECT_EQ(read("thing_base.png", "thing_glow.png", why), nullptr) << "BC4";
    EXPECT_NE(why.find("KTX2 of BC4 blocks"), std::string::npos) << why;
    base_ktx2 = noktus::convert::Ktx2BlockLevels(1, 1, noktus::convert::BlockFormat::Bc7, one_block, 9);
    base_ktx2[12] = 146; // VK_FORMAT_BC7_SRGB_BLOCK, as many tools write a base colour
    EXPECT_EQ(read("thing_base.png", "thing_glow.png", why), nullptr) << "BC7 sRGB";
    EXPECT_NE(why.find("KTX2 of BC7 sRGB blocks (a model's picture is BC7 or BC5, UNORM)"), std::string::npos) << why;
    const std::vector<noktus::convert::Bytes> one_bc5 = {noktus::convert::Bytes(16, 0x20)};
    base_ktx2 = noktus::convert::Ktx2BlockLevels(1, 1, noktus::convert::BlockFormat::Bc5, one_bc5, 9);
    const auto bc5 = read("thing_base.png", "thing_glow.png", why);
    ASSERT_NE(bc5, nullptr) << why;
    ASSERT_NE(bc5->pictures[0].blocks, nullptr);
    EXPECT_EQ(bc5->pictures[0].blocks->format, dc::render::BlockPicture::Format::Bc5);
    base_ktx2[40] = 5; // five levels for a picture of one texel
    EXPECT_EQ(read("thing_base.png", "thing_glow.png", why), nullptr) << "BC5, more levels than it halves to";
    EXPECT_NE(why.find("picture 0 can't be read: KTX2 file has more levels than its size halves to"), std::string::npos) << why;
}

// A material's light of its own moving (MapMotion): its map where KHR_texture_transform puts it, and an animation moving that and its strength
// through KHR_animation_pointer, repeating after the animation's last key, whatever else it moves. Pointers to anything else are left alone.
TEST(PackModels, AGlowsMapMovesAsItsAnimationsSay) {
    const std::filesystem::path png = std::filesystem::temp_directory_path() / std::format("dc_pack_glow_{}.png", dc::test::ProcessId());
    const std::array<std::uint8_t, 4> pixel = {255, 128, 0, 255};
    ASSERT_TRUE(gfx::WritePng(png, pixel.data(), 1, 1));
    std::ifstream                   in(png, std::ios::binary);
    const std::vector<std::uint8_t> picture((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    in.close();
    std::filesystem::remove(png);

    std::vector<std::uint8_t> bin;
    const auto put = [&](const auto &values) {
        const std::size_t at = bin.size();
        bin.resize(at + sizeof(values));
        std::memcpy(bin.data() + at, values.data(), sizeof(values));
        bin.resize((bin.size() + 3) / 4 * 4);
        return at;
    };
    const std::size_t positions = put(std::array<float, 9>{0, 0, 0, 1, 0, 0, 0, 1, 0});
    const std::size_t normals = put(std::array<float, 9>{0, 0, 1, 0, 0, 1, 0, 0, 1});
    const std::size_t uvs = put(std::array<float, 6>{0, 0, 1, 0, 0, 1});
    const std::size_t indices = put(std::array<std::uint16_t, 3>{0, 1, 2});
    const std::size_t offset_times = put(std::array<float, 2>{0, 4});
    const std::size_t offsets = put(std::array<float, 4>{0, 0, 1, 0});
    const std::size_t strength_times = put(std::array<float, 2>{0, 2});
    const std::size_t strengths = put(std::array<float, 2>{1, 3});
    const std::size_t move_times = put(std::array<float, 2>{0, 6});
    const std::size_t moves = put(std::array<float, 6>{0, 0, 0, 0, 1, 0});
    const std::string gltf = std::format(R"({{
  "asset": {{"version": "2.0"}},
  "extensionsUsed": ["KHR_texture_transform", "KHR_animation_pointer", "KHR_materials_emissive_strength"],
  "buffers": [{{"uri": "orb.bin", "byteLength": {}}}],
  "bufferViews": [{{"buffer": 0, "byteOffset": {}, "byteLength": 36}}, {{"buffer": 0, "byteOffset": {}, "byteLength": 36}},
                  {{"buffer": 0, "byteOffset": {}, "byteLength": 24}}, {{"buffer": 0, "byteOffset": {}, "byteLength": 6}},
                  {{"buffer": 0, "byteOffset": {}, "byteLength": 8}}, {{"buffer": 0, "byteOffset": {}, "byteLength": 16}},
                  {{"buffer": 0, "byteOffset": {}, "byteLength": 8}}, {{"buffer": 0, "byteOffset": {}, "byteLength": 8}},
                  {{"buffer": 0, "byteOffset": {}, "byteLength": 8}}, {{"buffer": 0, "byteOffset": {}, "byteLength": 24}}],
  "accessors": [{{"bufferView": 0, "componentType": 5126, "count": 3, "type": "VEC3", "min": [0, 0, 0], "max": [1, 1, 0]}},
                {{"bufferView": 1, "componentType": 5126, "count": 3, "type": "VEC3"}},
                {{"bufferView": 2, "componentType": 5126, "count": 3, "type": "VEC2"}},
                {{"bufferView": 3, "componentType": 5123, "count": 3, "type": "SCALAR"}},
                {{"bufferView": 4, "componentType": 5126, "count": 2, "type": "SCALAR", "min": [0], "max": [4]}},
                {{"bufferView": 5, "componentType": 5126, "count": 2, "type": "VEC2"}},
                {{"bufferView": 6, "componentType": 5126, "count": 2, "type": "SCALAR", "min": [0], "max": [2]}},
                {{"bufferView": 7, "componentType": 5126, "count": 2, "type": "SCALAR"}},
                {{"bufferView": 8, "componentType": 5126, "count": 2, "type": "SCALAR", "min": [0], "max": [6]}},
                {{"bufferView": 9, "componentType": 5126, "count": 2, "type": "VEC3"}}],
  "images": [{{"uri": "glow.png"}}],
  "textures": [{{"source": 0}}],
  "materials": [{{"emissiveTexture": {{"index": 0, "extensions": {{"KHR_texture_transform": {{"offset": [0.5, 0.25], "rotation": 0.3, "scale": [2, 2]}}}}}},
                  "emissiveFactor": [1, 0.5, 0.25], "extensions": {{"KHR_materials_emissive_strength": {{"emissiveStrength": 2}}}}}}],
  "meshes": [{{"primitives": [{{"attributes": {{"POSITION": 0, "NORMAL": 1, "TEXCOORD_0": 2}}, "indices": 3, "material": 0}}]}}],
  "nodes": [{{"name": "orb", "mesh": 0}}],
  "animations": [{{
    "samplers": [{{"input": 4, "output": 5}}, {{"input": 6, "output": 7, "interpolation": "STEP"}}, {{"input": 8, "output": 9}}],
    "channels": [
      {{"sampler": 0, "target": {{"path": "pointer", "extensions": {{"KHR_animation_pointer":
        {{"pointer": "/materials/0/emissiveTexture/extensions/KHR_texture_transform/offset"}}}}}}}},
      {{"sampler": 1, "target": {{"path": "pointer", "extensions": {{"KHR_animation_pointer":
        {{"pointer": "/materials/0/extensions/KHR_materials_emissive_strength/emissiveStrength"}}}}}}}},
      {{"sampler": 0, "target": {{"path": "pointer", "extensions": {{"KHR_animation_pointer":
        {{"pointer": "/materials/0/normalTexture/extensions/KHR_texture_transform/offset"}}}}}}}},
      {{"sampler": 0, "target": {{"path": "pointer", "extensions": {{"KHR_animation_pointer":
        {{"pointer": "/materials/7/emissiveTexture/extensions/KHR_texture_transform/offset"}}}}}}}},
      {{"sampler": 2, "target": {{"node": 0, "path": "translation"}}}}]}}],
  "scenes": [{{"nodes": [0]}}], "scene": 0
}})",
                                         bin.size(), positions, normals, uvs, indices, offset_times, offsets, strength_times, strengths, move_times, moves);
    const auto neighbour = [&](std::string_view path, std::vector<std::uint8_t> &bytes) {
        if (path == "item/orb.bin") {
            bytes = bin;
            return true;
        }
        if (path == "item/glow.png") {
            bytes = picture;
            return true;
        }
        return false;
    };
    const auto read = [&](const std::string &text) {
        std::string why;
        const auto  model = Read(std::span(reinterpret_cast<const std::uint8_t *>(text.data()), text.size()), "item/orb.gltf", {}, neighbour, why);
        EXPECT_NE(model, nullptr) << why;
        return model;
    };
    const auto model = read(gltf);
    ASSERT_NE(model, nullptr);
    const dc::data::pack_models::Material &material = model->materials.at(0);
    ASSERT_TRUE(material.glows);
    ASSERT_NE(material.emissive_motion, nullptr);
    const noktus::MapMotion &motion = *material.emissive_motion;
    EXPECT_FLOAT_EQ(motion.offset[0], 0.5f);
    EXPECT_FLOAT_EQ(motion.rotation, 0.3f);
    EXPECT_FLOAT_EQ(motion.scale[1], 2.0f);
    EXPECT_FLOAT_EQ(motion.colour[1], 0.5f);
    EXPECT_FLOAT_EQ(motion.strength, 2.0f);
    ASSERT_EQ(motion.tracks.size(), 2u) << "the normal map's and another material's pointers left alone";
    EXPECT_EQ(motion.tracks[0].moves, noktus::MapMotion::Moves::Offset);
    EXPECT_EQ(motion.tracks[1].moves, noktus::MapMotion::Moves::Strength);
    EXPECT_EQ(motion.tracks[1].between, noktus::MapMotion::Between::Step);
    EXPECT_FLOAT_EQ(motion.tracks[0].length, 6.0f) << "the animation's length, its node's track the longest";
    const noktus::MapMotion::Now now = motion.At(8.0); // 2 seconds in again
    EXPECT_NEAR(now.uv[2], 0.5f, 1e-5f) << "halfway along its offset's keys";
    EXPECT_NEAR(now.colour[0], 3.0f, 1e-5f) << "its strength stepped to 3";

    // What MapsOf gives the renderer carries it.
    const std::optional<dc::render::PortSurfaceMaps> maps = dc::game::pack_model_draw::MapsOf(*model, material);
    ASSERT_TRUE(maps);
    EXPECT_EQ(maps->emissive_motion, material.emissive_motion);

    // Blended, with a finish: glass. Opaque, or with no finish, not.
    {
        dc::data::pack_models::Material glass = material;
        glass.blended = true;
        glass.roughness_factor = 0.05f;
        EXPECT_TRUE(dc::game::pack_model_draw::MapsOf(*model, glass)->see_through);
        glass.blended = false;
        EXPECT_FALSE(dc::game::pack_model_draw::MapsOf(*model, glass)->see_through);
    }

    // A glow its animation lights from dark glows.
    std::string dark = gltf;
    dark.replace(dark.find(R"("emissiveFactor": [1, 0.5, 0.25])"), std::string_view(R"("emissiveFactor": [1, 0.5, 0.25])").size(), R"("emissiveFactor": [0, 0, 0])");
    const auto from_dark = read(dark);
    ASSERT_NE(from_dark, nullptr);
    EXPECT_TRUE(from_dark->materials.at(0).glows);
    ASSERT_NE(from_dark->materials.at(0).emissive_motion, nullptr);

    // Over the game's own texture, a glow an animation lights from dark is neither a glow nor a light: the game's texture keeps its look.
    std::string over_game = dark;
    over_game.replace(over_game.find(R"("images": [{"uri": "glow.png"}])"), std::string_view(R"("images": [{"uri": "glow.png"}])").size(),
                      R"("images": [{"uri": "glow.png", "extras": {"game_texture": "c01d03"}}])");
    // Its picture the base colour's, with no emissive texture: the game's lamps' rule (a glow of its own picture) doesn't come into it.
    const std::string_view emissive_texture =
        R"("emissiveTexture": {"index": 0, "extensions": {"KHR_texture_transform": {"offset": [0.5, 0.25], "rotation": 0.3, "scale": [2, 2]}}})";
    over_game.replace(over_game.find(emissive_texture), emissive_texture.size(), R"("pbrMetallicRoughness": {"baseColorTexture": {"index": 0}})");
    const auto game_texture = read(over_game);
    ASSERT_NE(game_texture, nullptr);
    EXPECT_FALSE(game_texture->materials.at(0).glows);
    EXPECT_FALSE(game_texture->materials.at(0).look.light) << "an animation never makes it one of the game's lights";

    // A file with a channel's path or a sampler's interpolation not a string: read, its glow still, as if it had no such animation.
    for (const auto &[from, to] : {std::pair<std::string_view, std::string_view>{R"("path": "pointer")", R"("path": 3)"},
                                   std::pair<std::string_view, std::string_view>{R"("interpolation": "STEP")", R"("interpolation": 7)"}}) {
        std::string odd = gltf;
        odd.replace(odd.find(from), from.size(), to);
        const auto read_odd = read(odd);
        ASSERT_NE(read_odd, nullptr);
        ASSERT_NE(read_odd->materials.at(0).emissive_motion, nullptr);
    }

    // A map with neither stays where its uvs are.
    std::string still = gltf;
    still.erase(still.find(R"(, "extensions": {"KHR_texture_transform")"), std::string_view(R"(, "extensions": {"KHR_texture_transform": {"offset": [0.5, 0.25], "rotation": 0.3, "scale": [2, 2]}})").size());
    still.erase(still.find(R"(,
  "animations")"), still.find(R"(,
  "scenes")") - still.find(R"(,
  "animations")"));
    const auto plain = read(still);
    ASSERT_NE(plain, nullptr);
    EXPECT_EQ(plain->materials.at(0).emissive_motion, nullptr);
}

// A material's maps as Noktus reads them, whichever way its maker's file has them: within the model or beside it, its occlusion, roughness and metal in
// one picture or two, its factors alone, its light of its own from a map or a colour.
TEST(PackModels, AMaterialsMapsAreWhateverWayItsFileHasThem) {
    using dc::data::pack_models::Material;
    using dc::data::pack_models::Model;
    using dc::data::pack_models::Picture;
    using dc::game::pack_model_draw::MapsOf;
    const auto picture = [](std::uint8_t r, std::uint8_t g, std::uint8_t b, std::uint32_t side, std::string path = {}) {
        Picture made;
        made.width = made.height = side;
        for (std::uint32_t i = 0; i < side * side; i++) {
            made.rgba.insert(made.rgba.end(), {r, g, b, 255});
        }
        made.path = std::move(path);
        return made;
    };
    Model model;
    model.file = "pack/sword.glb";
    model.pictures = {picture(10, 20, 30, 1), picture(128, 128, 255, 2), picture(77, 88, 99, 2), picture(200, 1, 2, 4), picture(9, 9, 9, 1, "sword/orm.png")};
    Material plain;
    plain.picture = 0;
    EXPECT_FALSE(MapsOf(model, plain)) << "matte, with no maps: lit as the game's models are";

    Material within = plain;
    within.normal = 1;
    within.occlusion = within.roughness = 2;
    within.metal_factor = 0.5f;
    within.roughness_factor = 0.75f;
    auto maps = MapsOf(model, within);
    ASSERT_TRUE(maps);
    EXPECT_EQ(maps->normal, std::vector<std::string>{"pack/sword.glb#1"}) << "named by its place in the model";
    ASSERT_TRUE(maps->normal_pixels && maps->occlusion_pixels) << "its pixels with it, as it's no file of its own";
    EXPECT_EQ(maps->occlusion_pixels->rgba[0], 77);
    EXPECT_TRUE(maps->roughness_in_occlusion && maps->reflects);
    EXPECT_FLOAT_EQ(maps->metal, 0.5f);
    EXPECT_FLOAT_EQ(maps->roughness, 0.75f);

    Material beside = plain;
    beside.occlusion = beside.roughness = 4;
    maps = MapsOf(model, beside);
    ASSERT_TRUE(maps);
    EXPECT_EQ(maps->occlusion, std::vector<std::string>{"sword/orm.png"}) << "a file, whose picture a higher pack may replace";
    EXPECT_FALSE(maps->occlusion_pixels);

    Material apart = plain;
    apart.occlusion = 3;
    apart.roughness = 2;
    maps = MapsOf(model, apart);
    ASSERT_TRUE(maps && maps->occlusion_pixels);
    EXPECT_EQ(maps->occlusion_pixels->width, 4u) << "at the larger one's size";
    EXPECT_EQ(maps->occlusion_pixels->rgba.size(), 64u);
    EXPECT_EQ(maps->occlusion_pixels->rgba[60], 200) << "its occlusion's red";
    EXPECT_EQ(maps->occlusion_pixels->rgba[61], 88) << "its roughness's green";
    EXPECT_EQ(maps->occlusion_pixels->rgba[62], 99) << "and blue, its metal";

    Material alone = plain;
    alone.roughness = 2;
    maps = MapsOf(model, alone);
    ASSERT_TRUE(maps && maps->occlusion_pixels);
    EXPECT_EQ(maps->occlusion_pixels->rgba[0], 255) << "a metallic-roughness picture's red means nothing: nothing closed in";

    Material factors;
    factors.metal_factor = 1.0f;
    factors.roughness_factor = 0.3f;
    maps = MapsOf(model, factors);
    ASSERT_TRUE(maps) << "a plain metal, its colour its factor's";
    EXPECT_TRUE(maps->reflects && maps->occlusion.empty() && !maps->roughness_in_occlusion);

    Material glowing = plain;
    glowing.glows = true;
    glowing.emissive = 3;
    glowing.emissive_colour = {2.0f, 1.0f, 0.5f};
    maps = MapsOf(model, glowing);
    ASSERT_TRUE(maps && maps->emissive_pixels);
    EXPECT_EQ(maps->emissive_pixels->rgba[0], 200);
    EXPECT_FLOAT_EQ(maps->emissive_colour[0], 2.0f);
    EXPECT_FALSE(maps->reflects);
    glowing.emissive.reset();
    maps = MapsOf(model, glowing);
    ASSERT_TRUE(maps && maps->emissive_pixels);
    EXPECT_EQ(maps->emissive_pixels->rgba[0], 255) << "its colour alone, all over";
}

// glTF's base colour factor is linear: a gold of (1, 0.77, 0.34) over white shows as (255, 227, 157).
TEST(PackModels, AColourFactorIsLinear) {
    std::vector<std::uint8_t> picture = {255, 255, 255, 200, 0, 128, 128, 255};
    dc::game::pack_model_draw::Colour(picture, {1.0f, 0.77f, 0.34f, 0.5f});
    EXPECT_EQ(picture[0], 255);
    EXPECT_NEAR(picture[1], 227, 1);
    EXPECT_NEAR(picture[2], 157, 1);
    EXPECT_EQ(picture[3], 100) << "its alpha as it is";
    EXPECT_EQ(picture[4], 0);
    EXPECT_LT(picture[5], 128);
}

TEST(PackModels, AModelIsReadAgainstTheFrames) {
    std::string why;
    const auto  model = Fixture().Read(why);
    ASSERT_NE(model, nullptr) << why;
    ASSERT_EQ(model->nodes.size(), 3u);
    EXPECT_FALSE(model->nodes[0].frame.has_value()) << "a mesh's own node that no frame is";
    EXPECT_EQ(model->nodes[1].frame, 0u);
    EXPECT_EQ(model->nodes[2].frame, 1u) << "a frame by its name before __, case aside";
    EXPECT_EQ(model->nodes[2].parent, 1);
    EXPECT_FLOAT_EQ(model->nodes[2].local[13], 1.0f);
    ASSERT_EQ(model->skins.size(), 1u);
    EXPECT_EQ(model->skins[0].frames, (std::vector<std::size_t>{0, 1}));
    EXPECT_FLOAT_EQ(model->skins[0].inverse_binds[1][13], -1.0f);
    ASSERT_EQ(model->meshes.size(), 1u);
    EXPECT_EQ(model->meshes[0].skin, 0u);
    const auto &primitive = model->meshes[0].primitives.at(0);
    EXPECT_EQ(primitive.positions.size(), 4u);
    EXPECT_EQ(primitive.indices.size(), 6u);
    EXPECT_EQ(primitive.joints[2][0], 1u);
    EXPECT_FLOAT_EQ(primitive.weights[2][0], 1.0f);
    ASSERT_EQ(model->pictures.size(), 1u);
    EXPECT_EQ(model->pictures[0].game_texture, "c01d03") << "the game's texture, its pixels not read";
    ASSERT_EQ(model->materials.size(), 1u);
    EXPECT_EQ(model->materials[0].picture, 0u);
    EXPECT_FALSE(model->materials[0].look.coded);
}

// A pack's model replaces only the frames it names: a third frame of the game's model, which no node of the fixture is, stays the game's.
TEST(PackModels, OnlyTheFramesItNamesAreItsOwn) {
    std::string why;
    const auto  model = Fixture().Read(why);
    ASSERT_NE(model, nullptr) << why;
    EXPECT_EQ(dc::data::pack_models::NamedFrames(*model, 3), (std::vector<bool>{true, true, false}));
    EXPECT_EQ(dc::data::pack_models::NamedFrames(*model, 1), (std::vector<bool>{true})) << "a frame past the model's isn't counted";
    const auto helped = Fixture("head.rotation").Read(why);
    ASSERT_NE(helped, nullptr) << why;
    EXPECT_EQ(dc::data::pack_models::NamedFrames(*helped, 2), (std::vector<bool>{true, true})) << "a shear helper names its frame";

    using dc::data::pack_models::ReplacesFrame;
    EXPECT_TRUE(ReplacesFrame(true, false, false)) << "named, with a mesh or as an empty that takes the part away";
    EXPECT_FALSE(ReplacesFrame(false, false, false)) << "not named: the game's own mesh stays";
    EXPECT_TRUE(ReplacesFrame(false, true, false)) << "the frame that carries the pack's meshes on no frame";
    EXPECT_TRUE(ReplacesFrame(false, false, true)) << "a custom item's model is the whole model's";
}

// The converter's shear helper ("<frame>.rotation", which carries a frame's turn, mesh and skin under it) stands for its frame; a func_
// object, which the game never places, is no frame.
TEST(PackModels, AShearHelperIsItsFrame) {
    std::string why;
    const auto  model = Fixture("head.rotation").Read(why);
    ASSERT_NE(model, nullptr) << why;
    EXPECT_EQ(model->nodes[2].frame, 1u);
    EXPECT_EQ(model->skins[0].frames, (std::vector<std::size_t>{0, 1}));
}

// A triangle on the last of `nodes` (glTF nodes, JSON), read against `frames`.
std::shared_ptr<const dc::data::pack_models::Model> Triangle(std::string_view nodes, std::span<const std::string> frames, std::string &why) {
    std::vector<std::uint8_t> bin(72 + 6);
    const std::array<float, 18> attributes = {0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 1, 0, 0, 1};
    std::memcpy(bin.data(), attributes.data(), sizeof(attributes));
    const std::array<std::uint16_t, 3> indices = {0, 1, 2};
    std::memcpy(bin.data() + 72, indices.data(), sizeof(indices));
    const std::string gltf = std::format(R"({{
  "asset": {{"version": "2.0"}},
  "buffers": [{{"uri": "model.bin", "byteLength": {}}}],
  "bufferViews": [{{"buffer": 0, "byteOffset": 0, "byteLength": 36}}, {{"buffer": 0, "byteOffset": 36, "byteLength": 36}},
                  {{"buffer": 0, "byteOffset": 72, "byteLength": 6}}],
  "accessors": [{{"bufferView": 0, "componentType": 5126, "count": 3, "type": "VEC3", "min": [0, 0, 0], "max": [1, 1, 0]}},
                {{"bufferView": 1, "componentType": 5126, "count": 3, "type": "VEC3"}},
                {{"bufferView": 2, "componentType": 5123, "count": 3, "type": "SCALAR"}}],
  "meshes": [{{"primitives": [{{"attributes": {{"POSITION": 0, "NORMAL": 1}}, "indices": 2}}]}}],
  "nodes": {}, "scenes": [{{"nodes": [0]}}], "scene": 0
}})",
                                         bin.size(), nodes);
    const auto neighbour = [&](std::string_view path, std::vector<std::uint8_t> &bytes) {
        bytes = bin;
        return path == "weapon/model.bin";
    };
    return Read(std::span(reinterpret_cast<const std::uint8_t *>(gltf.data()), gltf.size()), "weapon/w10.gltf", frames, neighbour, why);
}

// Two frames of one name, the one inside the other (the Tall Hammer's w10, under a w10 that turns it half round as it does): a node of
// that name under another takes the inner frame, so the mesh there is drawn where the game draws its own, also as Blender renames it
// (w10.001). A shear helper takes the frame of the node of its name it lies under.
TEST(PackModels, NodesOfOneNameTakeItsFramesOuterToInner) {
    const std::array<std::string, 3> frames = {"w10", "w10__m", "dcol3"};
    std::string                      why;
    const auto model = Triangle(R"([{"name": "w10", "children": [1]}, {"name": "w10__m", "children": [2]}, {"name": "dcol3", "children": [3]},
                                   {"name": "w10", "mesh": 0}])",
                                frames, why);
    ASSERT_NE(model, nullptr) << why;
    EXPECT_EQ(model->nodes[0].frame, 0u);
    EXPECT_EQ(model->nodes[1].frame, 1u) << "the inner frame of the name, not the first";
    EXPECT_EQ(model->nodes[2].frame, 2u);
    EXPECT_EQ(model->nodes[3].frame, 0u) << "more nodes of a name than frames: the outermost";
    const auto sheared = Triangle(R"([{"name": "w10", "children": [1]}, {"name": "w10", "children": [2]}, {"name": "w10.rotation", "mesh": 0}])",
                                  frames, why);
    ASSERT_NE(sheared, nullptr) << why;
    EXPECT_EQ(sheared->nodes[1].frame, 1u);
    EXPECT_EQ(sheared->nodes[2].frame, 1u) << "a shear helper is the frame of its namesake above it";
    const auto blender = Triangle(R"([{"name": "w10", "children": [1]}, {"name": "w10.001", "mesh": 0}])", frames, why);
    ASSERT_NE(blender, nullptr) << why;
    EXPECT_EQ(blender->nodes[1].frame, 1u) << "Blender's .001 on the second of a name, which it won't keep twice";
    const auto helper = Triangle(R"([{"name": "w10", "children": [1]}, {"name": "w10.001", "children": [2]}, {"name": "w10.rotation.001", "mesh": 0}])",
                                 frames, why);
    ASSERT_NE(helper, nullptr) << why;
    EXPECT_EQ(helper->nodes[2].frame, 1u) << "a shear helper Blender renamed";
}

// A skin's joints listed before their parents (as the game's Flamingo and Matador export them) are drawn parent first, as the renderer
// takes them; joints already so keep their order.
TEST(PackModels, JointsAreOrderedParentFirst) {
    using dc::game::pack_model_draw::ParentFirst;
    EXPECT_EQ(ParentFirst(std::vector<std::int32_t>{1, -1, 0}), (std::vector<std::size_t>{1, 0, 2}));
    EXPECT_EQ(ParentFirst(std::vector<std::int32_t>{-1, 0, 1, 0}), (std::vector<std::size_t>{0, 1, 2, 3})) << "already parent first";
    EXPECT_EQ(ParentFirst(std::vector<std::int32_t>{-1, 3, 1, 0}), (std::vector<std::size_t>{0, 3, 1, 2}));
    EXPECT_EQ(ParentFirst(std::vector<std::int32_t>{-1, 0, 0}), (std::vector<std::size_t>{0, 1, 2}));
    EXPECT_EQ(ParentFirst(std::vector<std::int32_t>{2, 2, -1}), (std::vector<std::size_t>{2, 0, 1}));
}

// A skinned mesh bound at the game's rest (its node's extras "game_rest"): its vertices where a rigid mesh on its node would lie, each joint
// bound where its frame rests in the game's model, whatever the file's inverse binds say.
TEST(PackModels, ASkinMayBeBoundAtTheGamesRest) {
    using dc::data::pack_models::Matrix;
    using dc::game::pack_model_draw::BindAtGameRest;
    const auto moved = [](float x, float y, float z) {
        return Matrix{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, x, y, z, 1};
    };
    // root at (0, 0, 2); HEAD turned a quarter about z, at (0, 3, 0); hat at (5, 0, 0).
    const std::array<Matrix, 3> game_rest = {moved(0, 0, 2), Matrix{0, 1, 0, 0, -1, 0, 0, 0, 0, 0, 1, 0, 0, 3, 0, 1}, moved(5, 0, 0)};
    const auto fixture = [](std::string_view body, std::string_view scene) {
        Fixture made;
        const auto replace = [&](std::string_view from, std::string_view to) {
            const std::size_t at = made.gltf.find(from);
            EXPECT_NE(at, std::string::npos) << from;
            made.gltf.replace(at, from.size(), to);
        };
        replace(R"({"name": "body", "mesh": 0, "skin": 0})", body);
        replace(R"("scenes": [{"nodes": [0, 1]}])", scene);
        return made;
    };
    const auto near = [](const Matrix &a, const Matrix &b) {
        for (std::size_t i = 0; i < a.size(); i++) {
            if (std::abs(a[i] - b[i]) > 1e-5f) {
                return false;
            }
        }
        return true;
    };
    std::string why;
    {
        const auto plain = Fixture().Read(why);
        ASSERT_NE(plain, nullptr) << why;
        EXPECT_FALSE(plain->meshes[0].game_rest) << "only where its node says";
    }
    {
        // On a node of no frame, from the model's first frame, as a carried mesh is.
        const auto model = fixture(R"({"name": "body", "mesh": 0, "skin": 0, "extras": {"game_rest": true}})", R"("scenes": [{"nodes": [0, 1]}])").Read(why);
        ASSERT_NE(model, nullptr) << why;
        ASSERT_TRUE(model->meshes[0].game_rest);
        const auto bound = BindAtGameRest(*model, model->meshes[0], game_rest);
        ASSERT_TRUE(bound.has_value());
        EXPECT_TRUE(near(bound->place, moved(0, 0, 2)));
        ASSERT_EQ(bound->inverse_binds.size(), 2u);
        EXPECT_TRUE(near(bound->inverse_binds[0], moved(0, 0, -2))) << "the file's binds left aside";
        EXPECT_TRUE(near(bound->inverse_binds[1], Matrix{0, -1, 0, 0, 1, 0, 0, 0, 0, 0, 1, 0, -3, 0, 0, 1}));
        EXPECT_FALSE(BindAtGameRest(*model, model->meshes[0], std::span(game_rest).first(1)).has_value()) << "a joint's frame with no place";
    }
    {
        // On a frame, in the frame's space whatever its node's own matrix.
        const auto model = fixture(R"({"name": "hat", "mesh": 0, "skin": 0, "translation": [9, 9, 9], "extras": {"game_rest": true}})",
                                   R"("scenes": [{"nodes": [0, 1]}])")
                               .Read(why);
        ASSERT_NE(model, nullptr) << why;
        const auto bound = BindAtGameRest(*model, model->meshes[0], game_rest);
        ASSERT_TRUE(bound.has_value());
        EXPECT_TRUE(near(bound->place, moved(5, 0, 0)));
    }
    {
        // On a node of the pack's own under a frame: where it stands from that frame, as the frame rests in the game.
        Fixture made = fixture(R"({"name": "body", "mesh": 0, "skin": 0, "translation": [1, 0, 0], "extras": {"game_rest": true}})",
                               R"("scenes": [{"nodes": [1]}])");
        const std::string from = R"({"name": "root", "children": [2]})";
        made.gltf.replace(made.gltf.find(from), from.size(), R"({"name": "root", "translation": [7, 7, 7], "children": [2, 0]})");
        const auto model = made.Read(why);
        ASSERT_NE(model, nullptr) << why;
        const auto bound = BindAtGameRest(*model, model->meshes[0], game_rest);
        ASSERT_TRUE(bound.has_value());
        EXPECT_TRUE(near(bound->place, moved(1, 0, 2))) << "root's rest in the game, then the node's step from it";
    }
}

// A normal turned by a frame's rest that shears it stays square to the surface: x' = x + y takes the plane x = 0 to x = y.
TEST(PackModels, NormalsStaySquareToASheared) {
    const dc::data::pack_models::Matrix inverse = {1, 0, 0, 0, -1, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    const std::array<float, 3>          turned = dc::game::pack_model_draw::TurnNormal(inverse, {1, 0, 0});
    EXPECT_NEAR(turned[0], 1 / std::sqrt(2.0f), 1e-6f);
    EXPECT_NEAR(turned[1], -1 / std::sqrt(2.0f), 1e-6f);
    EXPECT_NEAR(turned[2], 0, 1e-6f);
}

TEST(PackModels, AJointNoFrameIsMakesItFallBack) {
    std::string why;
    EXPECT_EQ(Fixture("ponytail").Read(why), nullptr);
    EXPECT_NE(why.find("ponytail"), std::string::npos) << why;
}

TEST(PackModels, PicturesAndTrianglesAreChecked) {
    std::string why;
    EXPECT_EQ(Fixture("head", "{}").Read(why), nullptr) << "its own picture, which the pack hasn't";
    EXPECT_NE(why.find("picture"), std::string::npos) << why;
    EXPECT_EQ(Fixture("head", R"({"game_texture": "c01d03"})", 1).Read(why), nullptr) << "lines";
    EXPECT_NE(why.find("triangles"), std::string::npos) << why;
}

TEST(PackModels, WhatIsntGltfFallsBack) {
    std::string                     why;
    const std::array<std::string, 1> frames = {"root"};
    const std::string               junk = "not a model";
    const auto none = [](std::string_view, std::vector<std::uint8_t> &) { return false; };
    EXPECT_EQ(Read(std::span(reinterpret_cast<const std::uint8_t *>(junk.data()), junk.size()), "a.gltf", frames, none, why), nullptr);
    EXPECT_FALSE(why.empty());
}

// A custom item's model (data::pack_models::ItemModel) is read from the very file its document names, once for each model it is
// drawn on, as its nodes' frames are that model's.
TEST(PackModels, AnItemModelIsItsVeryFileReadForEachModelItSitsOn) {
    namespace fs = std::filesystem;
    const fs::path directory = fs::temp_directory_path() / std::format("dc_item_models_{}", dc::test::ProcessId());
    fs::remove_all(directory);
    fs::create_directories(directory / "data");
    const Fixture fixture;
    const fs::path models = directory / "datapacks/blades/models";
    fs::create_directories(models);
    std::ofstream(models / "frost.gltf") << fixture.gltf;
    std::ofstream(models / "model.bin", std::ios::binary).write(reinterpret_cast<const char *>(fixture.bin.data()),
                                                                static_cast<std::streamsize>(fixture.bin.size()));
    std::ofstream(directory / "datapacks/datapacks.json") << R"({"schema_version":1,"load_order":["blades"]})";
    dc::platform::datapacks::Load(directory / "data", {});
    dc::data::pack_models::Reset();
    // Forgotten whichever way the test ends, so no later test sees this pack.
    struct Cleanup {
        fs::path directory;
        ~Cleanup() {
            dc::platform::datapacks::Clear();
            dc::data::pack_models::Reset();
            fs::remove_all(directory);
        }
    } cleanup{directory};

    const std::array<std::string, 3> hand = {"root", "HEAD__v", "hat"};
    const std::array<std::string, 2> chest = {"root", "hat"};
    {
        const dc::data::pack_models::ItemModel scope("models/frost.gltf");
        const auto identity = dc::data::pack_models::ScopedItemModel();
        ASSERT_TRUE(identity);
        EXPECT_NE(dc::data::pack_models::Find(*identity, hand), nullptr);
        EXPECT_EQ(dc::data::pack_models::Find(*identity, chest), nullptr) << "read again against the chest's frames, which lack its joint";
        EXPECT_NE(dc::data::pack_models::Find(*identity, hand), nullptr);
    }
    {
        const dc::data::pack_models::ItemModel scope("models/frost.glb");
        EXPECT_EQ(dc::data::pack_models::Find(*dc::data::pack_models::ScopedItemModel(), hand), nullptr)
            << "the file named, not the .gltf beside its name";
    }
}

} // namespace
