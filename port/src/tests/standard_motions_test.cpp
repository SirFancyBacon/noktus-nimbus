// Standard motions (docs/STANDARD_MOTIONS.md): a motion's records written as glTF by the converter (convert/standard_motion.hpp) come back
// word for word in the game (data/standard_motions.hpp), on motions made here; what can't be read is refused, never read past.

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <map>
#include <print>
#include <set>
#include <string>
#include <vector>

#include <fastgltf/core.hpp>
#include <nlohmann/json.hpp>

#include "data/data_read.hpp"
#include "data/pack_motions.hpp"
#include "platform/datapacks.hpp"
#include "gltf_builder.hpp"
#include "model_clips.hpp"
#include "data/model_index.hpp"
#include "data/standard_motions.hpp"
#include "data_fixture.hpp"
#include "dataread.hpp"
#include "platform/paths.hpp"
#include "standard_motion.hpp"

namespace {

using dc::data::motion_records::Records;
using dc::data::standard_motions::Decode;
using noktus::convert::MotionGlb;
using Json = nlohmann::json;

std::uint32_t Word(float value) {
    return std::bit_cast<std::uint32_t>(value);
}

struct Channel {
    std::uint32_t                             frame;
    std::uint32_t                             target;
    std::uint32_t                             type;
    std::vector<std::array<std::uint32_t, 8>> keys;
};

std::array<std::uint32_t, 8> Key(std::uint32_t frame, std::array<float, 4> value, std::array<std::uint32_t, 3> words = {}) {
    return {frame, words[0], words[1], words[2], Word(value[0]), Word(value[1]), Word(value[2]), Word(value[3])};
}

// MotionRecords' words: every channel's row, then every key.
std::vector<std::uint32_t> Words(const std::vector<Channel> &channels) {
    std::vector<std::uint32_t> words;
    for (const Channel &channel : channels) {
        words.insert(words.end(), {channel.frame, channel.target, channel.type, static_cast<std::uint32_t>(channel.keys.size())});
    }
    for (const Channel &channel : channels) {
        for (const auto &key : channel.keys) {
            words.insert(words.end(), key.begin(), key.end());
        }
    }
    return words;
}

void ExpectSame(const std::vector<Channel> &channels, const Records &records) {
    ASSERT_EQ(records.channels.size(), channels.size());
    std::size_t key = 0;
    for (std::size_t c = 0; c < channels.size(); c++) {
        const std::array<std::uint32_t, 4> row{channels[c].frame, channels[c].target, channels[c].type,
                                               static_cast<std::uint32_t>(channels[c].keys.size())};
        EXPECT_EQ(records.channels[c], row) << "channel " << c;
        for (const auto &expected : channels[c].keys) {
            ASSERT_LT(key, records.keys.size());
            EXPECT_EQ(records.keys[key], expected) << "channel " << c << ", key " << key;
            key++;
        }
    }
    EXPECT_EQ(records.keys.size(), key);
}

std::vector<std::uint8_t> Glb(const std::vector<Channel> &channels) {
    const std::vector<std::uint32_t> words = Words(channels);
    const auto                       glb = MotionGlb(words, channels.size());
    return {glb.begin(), glb.end()};
}

std::uint32_t JsonSize(const std::vector<std::uint8_t> &glb) {
    std::uint32_t size = 0;
    std::memcpy(&size, glb.data() + 12, 4);
    return size;
}

Json DocumentOf(const std::vector<std::uint8_t> &glb) {
    return Json::parse(glb.begin() + 20, glb.begin() + 20 + JsonSize(glb));
}

// The same file with another JSON chunk.
std::vector<std::uint8_t> WithDocument(const std::vector<std::uint8_t> &glb, const Json &doc) {
    std::string text = doc.dump();
    while (text.size() % 4 != 0) {
        text.push_back(' ');
    }
    std::vector<std::uint8_t> out(glb.begin(), glb.begin() + 20);
    out.insert(out.end(), text.begin(), text.end());
    out.insert(out.end(), glb.begin() + 20 + JsonSize(glb), glb.end());
    const auto put = [&](std::size_t at, std::uint32_t value) { std::memcpy(out.data() + at, &value, 4); };
    put(8, static_cast<std::uint32_t>(out.size()));
    put(12, static_cast<std::uint32_t>(text.size()));
    return out;
}

// What a standard glTF reader (fastgltf, which the game reads models with) finds wrong with a file, loading all of it and checking it
// against the specification: nothing, where it's sound.
std::string GltfProblem(const std::vector<std::uint8_t> &glb, std::size_t *channels = nullptr) {
    auto input = fastgltf::GltfDataBuffer::FromBytes(reinterpret_cast<const std::byte *>(glb.data()), glb.size());
    if (input.error() != fastgltf::Error::None) {
        return std::string(fastgltf::getErrorMessage(input.error()));
    }
    fastgltf::Parser parser;
    auto             asset = parser.loadGltf(input.get(), {}, fastgltf::Options::None, fastgltf::Category::All);
    if (asset.error() != fastgltf::Error::None) {
        return std::string(fastgltf::getErrorMessage(asset.error()));
    }
    if (const fastgltf::Error error = fastgltf::validate(asset.get()); error != fastgltf::Error::None) {
        return std::string(fastgltf::getErrorMessage(error));
    }
    if (channels != nullptr) {
        *channels = asset->animations.empty() ? 0 : asset->animations[0].channels.size();
    }
    return {};
}

std::vector<std::uint8_t> ReadAll(const std::filesystem::path &path) {
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

const float kHalf = std::sqrt(0.5f);

std::vector<Channel> Transforms() {
    return {
        {0, 0, 0, {Key(0, {1, 0, 0, 0}), Key(10, {kHalf, kHalf, 0, 0}, {7, 0, 0}), Key(25, {kHalf, 0, -kHalf, 0})}},
        {1, 0, 1, {Key(0, {1, 1, 1, 0}), Key(40, {2, 0.5f, 1, 1})}},
        {3, 0, 2, {Key(5, {0.25f, -3, 12.5f, 0}, {0, 0xDEADBEEF, 1})}},
    };
}

TEST(StandardMotions, TransformsComeBackWordForWord) {
    const auto  glb = Glb(Transforms());
    std::string why;
    const auto  records = Decode(glb, &why);
    ASSERT_TRUE(records) << why;
    ExpectSame(Transforms(), *records);
    const Json doc = DocumentOf(glb);
    ASSERT_EQ(doc["animations"][0]["channels"].size(), 3u) << "rotation, scale and translation are glTF's own channels";
    EXPECT_EQ(doc["animations"][0]["channels"][1]["target"]["path"], "scale");
    EXPECT_EQ(doc["animations"][0]["channels"][2]["target"]["node"], 3);
    EXPECT_EQ(doc["nodes"].size(), 4u);
}

TEST(StandardMotions, RotationsAreInGltfsOrder) {
    const auto  glb = Glb({{0, 0, 0, {Key(0, {kHalf, 0, kHalf, 0})}}});
    const Json  doc = DocumentOf(glb);
    const Json &accessor = doc["accessors"][doc["animations"][0]["samplers"][0]["output"].get<std::size_t>()];
    EXPECT_EQ(accessor["type"], "VEC4");
    // The game's (w, -x, -y, -z), (√½, 0, √½, 0), is glTF's (x, y, z, w), (-0, -√½, -0, √½).
    const std::size_t view = accessor["bufferView"].get<std::size_t>();
    const std::size_t at = 20 + JsonSize(glb) + 8 + doc["bufferViews"][view].value("byteOffset", std::size_t{0});
    std::array<float, 4> xyzw{};
    std::memcpy(xyzw.data(), glb.data() + at, 16);
    EXPECT_EQ(Word(xyzw[0]), Word(-0.0f));
    EXPECT_EQ(xyzw[1], -kHalf);
    EXPECT_EQ(Word(xyzw[2]), Word(-0.0f));
    EXPECT_EQ(xyzw[3], kHalf);
    const auto records = Decode(glb);
    ASSERT_TRUE(records);
    EXPECT_EQ(records->keys[0], Key(0, {kHalf, 0, kHalf, 0}));
}

TEST(StandardMotions, TimesHaveTheirRange) {
    const Json doc = DocumentOf(Glb(Transforms()));
    for (const Json &sampler : doc["animations"][0]["samplers"]) {
        const Json &input = doc["accessors"][sampler["input"].get<std::size_t>()];
        ASSERT_TRUE(input.contains("min") && input.contains("max")) << "glTF requires an animation input's min and max";
        EXPECT_LE(input["min"][0].get<double>(), input["max"][0].get<double>());
        EXPECT_EQ(sampler["interpolation"], "LINEAR");
    }
    EXPECT_FLOAT_EQ(doc["accessors"][doc["animations"][0]["samplers"][0]["input"].get<std::size_t>()]["max"][0].get<float>(), 25.0f / 30.0f);
}

TEST(StandardMotions, WhatGltfHasNoChannelForKeepsItsWords) {
    // A camera's position, a material's alpha, a visibility, a vertex and a .mot's weights.
    const std::vector<Channel> channels{
        {0, 0, 30, {Key(0, {1, 2, 3, 0}), Key(9, {4, 5, 6, 0})}},
        {2, 0, 40, {Key(0, {0.5f, 0, 0, 0})}},
        {2, 0, 50, {Key(3, {1, 0, 0, 0}, {1, 2, 3})}},
        {1, 17, 12, {Key(0, {0, 1, 0, 0}), Key(4, {0, 2, 0, 0})}},
        {0, 2, 20, {Key(311, {75, 0, 0, 0}), Key(312, {25, 0, 0, 0})}},
    };
    const auto  glb = Glb(channels);
    std::string why;
    const auto  records = Decode(glb, &why);
    ASSERT_TRUE(records) << why;
    ExpectSame(channels, *records);
    const Json doc = DocumentOf(glb);
    EXPECT_FALSE(doc.contains("animations")) << "no glTF channel where there is no rotation, scale or translation";
    EXPECT_EQ(doc["extras"]["dark_cloud_motion"]["other"].size(), 5u);
}

TEST(StandardMotions, ChannelsWithoutKeysKeepTheirRows) {
    const std::vector<Channel> channels{{0, 0, 0, {}}, {1, 0, 2, {Key(0, {1, 2, 3, 0})}}, {2, 0, 200, {}}};
    std::string                why;
    const auto                 records = Decode(Glb(channels), &why);
    ASSERT_TRUE(records) << why;
    ExpectSame(channels, *records);
}

TEST(StandardMotions, KeysGltfCantHoldExactlyKeepTheirWords) {
    const float                nan = std::numeric_limits<float>::quiet_NaN();
    const std::vector<Channel> channels{
        {0, 0, 0, {Key(0, {1, 0, 0, 0}), Key(0, {1, 0, 0, 0})}},  // a frame twice
        {1, 0, 2, {Key(4, {1, 2, 3, 0}), Key(2, {1, 2, 3, 0})}},  // frames falling
        {2, 0, 2, {Key(0, {nan, 0, 0, 0})}},                      // not a number
        {3, 0, 0, {Key(0, {0.9f, 0, 0, 0})}},                     // not a unit rotation
        {4, 0, 1, {Key(0x7FFFFFF1u, {1, 1, 1, 0})}},              // a frame no float time brings back
        {5, 0, 0, {Key(0, {1, 0, 0, 0}), Key(30, {0, 1, 0, 0})}}, // glTF's
    };
    const auto  glb = Glb(channels);
    std::string why;
    const auto  records = Decode(glb, &why);
    ASSERT_TRUE(records) << why;
    ExpectSame(channels, *records);
    const Json doc = DocumentOf(glb);
    EXPECT_EQ(doc["animations"][0]["channels"].size(), 1u);
    EXPECT_EQ(doc["extras"]["dark_cloud_motion"]["other"].size(), 5u);
}

TEST(StandardMotions, WhatIsntOneIsRefused) {
    const auto  glb = Glb(Transforms());
    std::string why;

    EXPECT_FALSE(Decode({}, &why));
    EXPECT_FALSE(why.empty());

    auto bad = glb;
    bad[0] = 'X';
    EXPECT_FALSE(Decode(bad, &why)) << "not glTF";

    bad = glb;
    bad.resize(glb.size() - 40);
    EXPECT_FALSE(Decode(bad, &why)) << "cut short";

    Json doc = DocumentOf(glb);
    doc["extras"]["dark_cloud_motion"]["version"] = 2;
    EXPECT_FALSE(Decode(WithDocument(glb, doc), &why)) << "a later version";

    doc = DocumentOf(glb);
    doc["bufferViews"][0]["byteLength"] = 1u << 30;
    EXPECT_FALSE(Decode(WithDocument(glb, doc), &why)) << "a view past its buffer";

    doc = DocumentOf(glb);
    doc["animations"][0]["channels"][0]["target"]["node"] = 9;
    EXPECT_FALSE(Decode(WithDocument(glb, doc), &why)) << "a glTF channel on another frame than its row's";
    EXPECT_NE(why.find("frame"), std::string::npos) << why;

    doc = DocumentOf(glb);
    doc["animations"][0]["channels"].erase(2);
    EXPECT_FALSE(Decode(WithDocument(glb, doc), &why)) << "a channel missing";

    doc = DocumentOf(glb);
    doc["accessors"][0]["count"] = 99;
    EXPECT_FALSE(Decode(WithDocument(glb, doc), &why)) << "times fewer than the row's keys";

    doc = DocumentOf(glb);
    doc["animations"][0]["samplers"][0]["interpolation"] = "STEP";
    EXPECT_FALSE(Decode(WithDocument(glb, doc), &why)) << "not played as the game plays it";

    // A row saying more keys than any buffer holds is refused before anything is made for them.
    auto              huge = Glb({{0, 0, 30, {Key(0, {1, 2, 3, 0})}}});
    const Json        one = DocumentOf(huge);
    const std::size_t rows = one["extras"]["dark_cloud_motion"]["rows"].get<std::size_t>();
    const std::size_t at = 20 + JsonSize(huge) + 8 + one["bufferViews"][rows].value("byteOffset", std::size_t{0});
    const std::uint32_t many = 0x40000000u;
    std::memcpy(huge.data() + at + 12, &many, 4);
    EXPECT_FALSE(Decode(huge, &why));
}

TEST(StandardMotions, StandardReadersTakeThem) {
    std::size_t channels = 0;
    EXPECT_EQ(GltfProblem(Glb(Transforms()), &channels), "");
    EXPECT_EQ(channels, 3u);
    EXPECT_EQ(GltfProblem(Glb({{0, 0, 30, {Key(0, {1, 2, 3, 0})}}, {1, 0, 0, {}}}), &channels), "") << "a motion with no glTF channel";
    EXPECT_EQ(channels, 0u);
}

// Every motion, weights file and bind pose a setup converted, read by the game from its glTF, is its records, word for word, and a standard
// reader takes every file. The records are those of data set up before layout 6 (DC_MOTION_RECORDS, its folder): since then each is its
// file alone.
TEST(StandardMotions, EveryMotionInTheDataIsItsRecords) {
    const char *root = std::getenv("DC_MODEL_DATA");
    const char *older = std::getenv("DC_MOTION_RECORDS");
    if (root == nullptr) {
        GTEST_SKIP() << "Set DC_MODEL_DATA to data the converter has set up (and DC_MOTION_RECORDS to data set up before layout 6)";
    }
    const std::filesystem::path base(root);
    if (older == nullptr) {
        // Without older data: every file the data names reads whole, and a standard reader takes it.
        const Json  index = Json::parse(ReadAll(base / "models.json"));
        std::size_t read = 0;
        std::set<std::string> checked;
        for (const auto &[alias, entry] : index.items()) {
            for (const char *key : {"motion", "pose"}) {
                if (!entry.contains(key) || !checked.insert(entry[key].get<std::string>()).second) {
                    continue;
                }
                const std::vector<std::uint8_t> glb = ReadAll(base / entry[key].get<std::string>());
                std::string                     why;
                const bool                      whole = std::string_view(key) == "pose" ? noktus::convert::ReadBindPoseGlb(glb, &why).has_value()
                                                                                         : Decode(glb, &why) != nullptr;
                EXPECT_TRUE(whole) << entry[key] << ": " << why;
                EXPECT_EQ(GltfProblem(glb), "") << entry[key];
                read++;
            }
        }
        EXPECT_GT(read, 0u);
        std::println("{} files read whole (set DC_MOTION_RECORDS to compare them with older data's records)", read);
        return;
    }
    const std::filesystem::path records_base(older);
    const Json                      index = Json::parse(ReadAll(base / "models.json"));
    const Json                      records_index = Json::parse(ReadAll(records_base / "models.json"));
    const std::vector<std::uint8_t> store = ReadAll(records_base / "motion_records.bin");
    std::map<std::string, std::shared_ptr<const Records>> files;
    std::map<std::string, std::vector<std::uint32_t>>     poses;
    std::size_t                                           motions = 0, bind_poses = 0;
    for (const auto &[alias, entry] : records_index.items()) {
        if (!entry.contains("records")) {
            continue;
        }
        ASSERT_TRUE(index.contains(alias)) << alias << " isn't in the data";
        const Json        &place = entry["records"];
        const std::size_t  offset = place["offset"].get<std::size_t>();
        if (place.contains("matrices")) {
            ASSERT_TRUE(index[alias].contains("pose")) << alias << " is a bind pose without its glTF";
            const std::string path = index[alias]["pose"].get<std::string>();
            if (!poses.contains(path)) {
                const std::vector<std::uint8_t> glb = ReadAll(base / path);
                std::string                     why;
                const auto                      read = noktus::convert::ReadBindPoseGlb(glb, &why);
                ASSERT_TRUE(read) << path << ": " << why;
                EXPECT_EQ(GltfProblem(glb), "") << path;
                poses[path] = *read;
            }
            const std::size_t words = place["matrices"].get<std::size_t>() * 16;
            ASSERT_LE(offset + words * 4, store.size()) << alias;
            std::vector<std::uint32_t> expected(words);
            std::memcpy(expected.data(), store.data() + offset, words * 4);
            EXPECT_EQ(poses[path], expected) << alias;
            bind_poses++;
            continue;
        }
        ASSERT_TRUE(index[alias].contains("motion")) << alias << " has records but no glTF";
        const std::string path = index[alias]["motion"].get<std::string>();
        auto             &records = files[path];
        if (!records) {
            const std::vector<std::uint8_t> glb = ReadAll(base / path);
            std::string                     why;
            records = Decode(glb, &why);
            ASSERT_TRUE(records) << path << ": " << why;
            EXPECT_EQ(GltfProblem(glb), "") << path;
        }
        const std::size_t rows = place["channels"].get<std::size_t>();
        const std::size_t keys = place["keys"].get<std::size_t>();
        ASSERT_LE(offset + (rows * 4 + keys * 8) * 4, store.size()) << alias;
        Records expected;
        expected.channels.resize(rows);
        expected.keys.resize(keys);
        std::memcpy(expected.channels.data(), store.data() + offset, rows * 16);
        std::memcpy(expected.keys.data(), store.data() + offset + rows * 16, keys * 32);
        EXPECT_EQ(records->channels, expected.channels) << alias;
        EXPECT_EQ(records->keys, expected.keys) << alias;
        motions++;
    }
    EXPECT_GT(motions, 0u);
    EXPECT_GT(bind_poses, 0u);
    EXPECT_FALSE(std::filesystem::exists(base / "motion_records.bin")) << "since layout 6 the data has no records' store";
    std::println("{} motions and weights read from {} files, {} bind poses from {}, each its records", motions, files.size(), bind_poses,
                 poses.size());
}

// A bind pose's matrices come back word for word, and a file cut short or changed anywhere is refused or read, never read past.
TEST(StandardMotions, BindPosesComeBackWordForWord) {
    std::vector<std::uint32_t> words;
    for (std::uint32_t i = 0; i < 3 * 16; i++) {
        words.push_back(Word(static_cast<float>(i) * 0.5f - 3.0f));
    }
    words[5] = 0x80000000u; // -0
    const auto        glb = noktus::convert::BindPoseGlb(words);
    const std::vector<std::uint8_t> file(glb.begin(), glb.end());
    std::string       why;
    const auto        read = noktus::convert::ReadBindPoseGlb(file, &why);
    ASSERT_TRUE(read) << why;
    EXPECT_EQ(*read, words);
    EXPECT_EQ(GltfProblem(file), "");
    for (std::size_t size = 0; size < file.size(); size++) {
        EXPECT_FALSE(noktus::convert::ReadBindPoseGlb(std::span(file.data(), size))) << "cut to " << size;
    }
    for (std::size_t at = 0; at < file.size(); at++) {
        auto bad = file;
        bad[at] ^= 0xFF;
        if (const auto damaged = noktus::convert::ReadBindPoseGlb(bad)) {
            EXPECT_EQ(damaged->size() % 16, 0u) << at;
        }
    }
}

TEST(StandardMotions, ChannelsThatWouldBeBadGltfKeepTheirWords) {
    const std::vector<Channel> channels{
        {5000, 0, 0, {Key(0, {1, 0, 0, 0})}},              // a frame past any model's: a node for every frame up to it
        {0xFFFFFFFFu, 0, 2, {Key(0, {1, 2, 3, 0})}},        // one whose node number would wrap
        {2, 0, 1, {Key(0, {1, 1, 1, 0})}},                  // glTF's
        {2, 1, 1, {Key(0, {2, 2, 2, 0})}},                  // the same frame's scale again: glTF allows one channel a node and path
    };
    const auto  glb = Glb(channels);
    std::string why;
    const auto  records = Decode(glb, &why);
    ASSERT_TRUE(records) << why;
    ExpectSame(channels, *records);
    const Json doc = DocumentOf(glb);
    EXPECT_EQ(doc["animations"][0]["channels"].size(), 1u);
    EXPECT_EQ(doc["nodes"].size(), 3u);
    EXPECT_EQ(GltfProblem(glb), "");
}

TEST(StandardMotions, OnlyTheConvertersNamesAreItsFiles) {
    const std::vector<std::uint32_t> words = Words(Transforms());
    EXPECT_TRUE(noktus::convert::IsMotionGlbPath(noktus::convert::MotionGlbPath(words)));
    EXPECT_FALSE(noktus::convert::IsMotionGlbPath("motions/walk.glb"));
    EXPECT_FALSE(noktus::convert::IsMotionGlbPath("motions/0123456789abcdef-.glb"));
    EXPECT_FALSE(noktus::convert::IsMotionGlbPath("motions/0123456789ABCDEF-12.glb"));
    EXPECT_FALSE(noktus::convert::IsMotionGlbPath("other/0123456789abcdef-12.glb"));
}

TEST(StandardMotions, MalformedPartsAreRefused) {
    const auto  glb = Glb(Transforms());
    std::string why;
    Json        doc = DocumentOf(glb);
    doc["extras"]["dark_cloud_motion"]["other"] = Json::array({Json::array({0, "views", 1})});
    EXPECT_FALSE(Decode(WithDocument(glb, doc), &why)) << "an other channel that isn't views";

    doc = DocumentOf(glb);
    doc["extras"]["dark_cloud_motion"]["fourths"] = doc["extras"]["dark_cloud_motion"]["rows"];
    EXPECT_FALSE(Decode(WithDocument(glb, doc), &why)) << "fourths of another count than the keys'";

    doc = DocumentOf(glb);
    doc["extras"]["dark_cloud_motion"]["version"] = "1";
    EXPECT_FALSE(Decode(WithDocument(glb, doc), &why)) << "a version that isn't a number";

    doc = DocumentOf(glb);
    doc["bufferViews"][0]["byteOffset"] = 2;
    EXPECT_FALSE(Decode(WithDocument(glb, doc), &why)) << "a view not on a word";
}

// A key time no frame of the game's has (not a number, before the start, not after the last key's) isn't the converter's:
// refused, so the records play.
TEST(StandardMotions, KeyTimesNoFrameHasAreRefused) {
    const auto  glb = Glb(Transforms());
    const auto  third = std::bit_cast<std::array<std::uint8_t, 4>>(25.0f / 30.0f); // the rotation's third key's time
    const auto  at = std::ranges::search(glb, third);
    ASSERT_FALSE(at.empty()) << "the key's time is in the file";
    ASSERT_TRUE(std::ranges::search(at.end(), glb.end(), third.begin(), third.end()).empty()) << "and only there, so it's the key changed";
    const auto offset = at.begin() - glb.begin();
    // The last three: before the start, not after the second key (10 / 30), and on the second key's frame though after it.
    for (const float bad : {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(), -1.0f, 0.0f, 10.4f / 30.0f}) {
        auto changed = glb;
        std::ranges::copy(std::bit_cast<std::array<std::uint8_t, 4>>(bad), changed.begin() + offset);
        std::string why;
        EXPECT_FALSE(Decode(changed, &why)) << bad;
        EXPECT_TRUE(why.contains("a time no frame of the game's has")) << why;
    }
}

// A file cut short anywhere, or any byte of it changed, is refused or read, never read past (run under a sanitizer to be sure of it).
TEST(StandardMotions, DamageAnywhereIsSafe) {
    const auto glb = Glb(Transforms());
    for (std::size_t size = 0; size < glb.size(); size++) {
        const std::vector<std::uint8_t> cut(glb.begin(), glb.begin() + static_cast<std::ptrdiff_t>(size));
        EXPECT_FALSE(Decode(cut)) << "cut to " << size;
    }
    for (std::size_t at = 0; at < glb.size(); at++) {
        for (const std::uint8_t change : {std::uint8_t{0x01}, std::uint8_t{0x80}, std::uint8_t{0xFF}}) {
            auto bad = glb;
            bad[at] ^= change;
            const auto records = Decode(bad);
            if (records) {
                EXPECT_LE(records->keys.size(), bad.size() / 4) << at;
            }
        }
    }
}

} // namespace

namespace dc::test {

using namespace dc::data;
using namespace dc::game;
using namespace datafix;

// The game finds a motion's file by the loaded bytes' name, and keeps what it read: the same motion loaded again isn't read again, until the
// data is set up anew. A file it can't read isn't played.
TEST(StandardMotions, FoundByNameAndKept) {
    const fs::path dir = TempDir("standard_motions_kept");
    const Disc     disc = StandardDisc();
    WriteBytes(dir / "disc.iso", MakeIso("DATA.DAT;1", disc.dat, "DATA.HD2;1", disc.hd2));
    dcdata::Extract(dcdata::OpenArchive(dir / "disc.iso"), dir / "data", nullptr);
    const Bytes                    walk = Pattern(64, 40);
    const std::vector<std::uint8_t> glb = Glb(Transforms());
    WriteBytes(dir / "data/walk.mot", walk);
    WriteBytes(dir / "data/motions/0123456789abcdef-40.glb", Bytes(glb.begin(), glb.end()));
    const nlohmann::json index = {{"walk.mot", {{"bundle", "walk.gltf"}, {"kind", "animations"}, {"motion", "motions/0123456789abcdef-40.glb"}}}};
    const std::string    text = index.dump();
    WriteBytes(dir / "data/models.json", Bytes(text.begin(), text.end()));
    PathsSetDataRoot(dir / "data");
    PathsSetSaveRoot(dir / "save");
    DataReadReset();
    InitCDFile();

    std::vector<u_long128> buffer(walk.size() / 16 + 2048 / 16 + 1);
    int                    size = 0;
    std::string            name = "walk.mot";
    ASSERT_EQ(LoadFile2(name.data(), reinterpret_cast<u_int *>(buffer.data()), &size, 0), 1);
    const auto first = dc::data::standard_motions::Find(buffer.data());
    ASSERT_TRUE(first);
    ExpectSame(Transforms(), *first);

    // The file damaged: the motion is still the one read.
    WriteBytes(dir / "data/motions/0123456789abcdef-40.glb", Bytes(16, 0));
    EXPECT_EQ(dc::data::standard_motions::Find(buffer.data()), first);

    // Set up anew, it's read again, and refused.
    DataReadReset();
    InitCDFile();
    ASSERT_EQ(LoadFile2(name.data(), reinterpret_cast<u_int *>(buffer.data()), &size, 0), 1);
    testing::internal::CaptureStderr();
    EXPECT_FALSE(dc::data::standard_motions::Find(buffer.data()));
    EXPECT_TRUE(testing::internal::GetCapturedStderr().contains("motions/0123456789abcdef-40.glb (walk.mot): not a glTF binary; it isn't played"));

    DataReadReset();
    fs::remove_all(dir);
}

// A pack's model file changes a motion for the model it stands for alone: the same motion built for another model, or outside a model's
// scope, keeps the game's keys (data/pack_motions.hpp).
TEST(StandardMotions, APackEditIsTheModelsOwn) {
    using noktus::convert::GltfBuilder;
    const fs::path dir = TempDir("standard_motions_scoped");
    const Disc     disc = StandardDisc();
    WriteBytes(dir / "disc.iso", MakeIso("DATA.DAT;1", disc.dat, "DATA.HD2;1", disc.hd2));
    dcdata::Extract(dcdata::OpenArchive(dir / "disc.iso"), dir / "data", nullptr);
    // A root moved from 0 to 1 along y over frames 0 to 20: one action, "stride".
    const std::vector<Channel> walk = {{0, 0, 2, {Key(0, {0, 0, 0, 0}), Key(20, {0, 1, 0, 0})}}};
    const std::vector<std::uint8_t> glb = Glb(walk);
    WriteBytes(dir / "data/motions/0123456789abcdef-12.glb", Bytes(glb.begin(), glb.end()));
    WriteBytes(dir / "data/walk.mot", Pattern(64, 41));
    WriteBytes(dir / "data/a.mds", Pattern(96, 42));
    WriteBytes(dir / "data/b.mds", Pattern(96, 43));
    WriteBytes(dir / "data/c.mds", Pattern(96, 42)); // a's copy, in another place
    // The model's bundle as the model stage leaves it, and its file as export-model writes it.
    std::vector<noktus::convert::MotionChannel> channels(1);
    channels[0].alias = "walk.mot";
    channels[0].frame = 0;
    channels[0].type = 2;
    for (const auto &[frame, y] : {std::pair<std::uint32_t, float>{0, 0}, {20, 1}}) {
        noktus::convert::MotionKey key;
        key.frame = frame;
        key.value = {0, y, 0, 0};
        channels[0].keys.push_back(key);
    }
    const auto made = [&](bool keep) {
        GltfBuilder gltf;
        gltf.keep_clips = keep;
        gltf.doc["nodes"] = Json::array({{{"name", "root"}}});
        gltf.doc["scenes"][0]["nodes"] = {0};
        EXPECT_TRUE(noktus::convert::AnimationClip(gltf, "stride", channels, 0, 20, 0, true));
        return gltf.Finish();
    };
    const noktus::convert::GltfDocument staged = made(false);
    noktus::convert::GltfDocument       exported = made(true);
    // The pack's edit: the root a quarter further at every key of the action.
    const Json &sampler = exported.doc.at("animations")[0].at("samplers")[0];
    const Json &output = exported.doc.at("accessors").at(sampler.at("output").get<std::size_t>());
    float      *values = reinterpret_cast<float *>(exported.buffers.at(0).data() + output.value("byteOffset", std::size_t{0}) +
                                              exported.doc.at("bufferViews").at(output.at("bufferView").get<std::size_t>()).value("byteOffset", std::size_t{0}));
    for (std::size_t i = 0; i < output.at("count").get<std::size_t>(); i++) {
        values[i * 3 + 1] += 0.25f;
    }
    const auto text = [](const Json &json) {
        const std::string dumped = json.dump();
        return Bytes(dumped.begin(), dumped.end());
    };
    WriteBytes(dir / "data/a.gltf", text(Json{{"nodes", staged.doc.at("nodes")}, {"scenes", Json::array({{{"name", "a"}, {"nodes", {0}}}})}}));
    WriteBytes(dir / "data/a.game.json", text(Json{{"kind", "model"}, {"frames", Json::array({{{"name", "root"}, {"local_matrix", {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}}}})}}));
    Json clips = Json::array();
    for (const Json &stand_in : staged.doc.at("animations")) {
        Json clip = stand_in.at("extras").at("clip");
        clip["name"] = stand_in.at("name");
        clip["group"] = 0;
        clips.push_back(std::move(clip));
    }
    WriteBytes(dir / "data/a.clips.json", text(Json{{"schema_version", 1}, {"kind", "model_clips"}, {"clips", clips},
                                                    {"state", staged.doc.at("extras").at("clip_state")}}));
    WriteBytes(dir / "data/models.json",
               text(Json{{"walk.mot", {{"bundle", "a.gltf"}, {"kind", "animations"}, {"motion", "motions/0123456789abcdef-12.glb"}}},
                         {"a.mds", {{"bundle", "a.gltf"}, {"kind", "model"}, {"index", 0}, {"model_key", "key-a"}, {"export", "a"}}},
                         {"b.mds", {{"bundle", "b.gltf"}, {"kind", "model"}, {"index", 0}, {"model_key", "key-b"}, {"export", "b"}}},
                         {"c.mds", {{"bundle", "c.gltf"}, {"kind", "model"}, {"index", 0}, {"model_key", "key-a"}, {"export", "c"}}}}));
    const std::vector<std::uint8_t> file = noktus::convert::Glb(exported.doc, exported.buffers.at(0));
    WriteBytes(dir / "datapacks/edit/a.glb", Bytes(file.begin(), file.end()));
    WriteBytes(dir / "datapacks/datapacks.json", text(Json{{"schema_version", 1}, {"load_order", {"edit"}}}));
    PathsSetDataRoot(dir / "data");
    PathsSetSaveRoot(dir / "save");
    DataReadReset();
    InitCDFile();
    platform::datapacks::Load(dir / "data", {});

    const auto load = [&](const char *path, std::size_t size) {
        auto        buffer = std::make_shared<std::vector<u_long128>>(size / 16 + 2048 / 16 + 1);
        int         read = 0;
        std::string name = path;
        EXPECT_EQ(LoadFile2(name.data(), reinterpret_cast<u_int *>(buffer->data()), &read, 0), 1) << path;
        return buffer;
    };
    const auto motion = load("walk.mot", 64);
    const auto a = load("a.mds", 96);
    const auto b = load("b.mds", 96);
    const auto c = load("c.mds", 96);
    // The root's y at the action's last frame (an edited motion keeps the game's value a frame past it).
    const auto last_y = [](const std::shared_ptr<const Records> &records) {
        if (records) {
            for (const auto &key : records->keys) {
                if (key[0] == 20) {
                    return std::bit_cast<float>(key[5]);
                }
            }
        }
        return -1.0f;
    };
    EXPECT_FLOAT_EQ(last_y(dc::data::standard_motions::Find(motion->data())), 1.0f) << "outside a model's scope, the game's";
    {
        const dc::data::pack_motions::ForModel model(a->data());
        const auto                              edited = dc::data::standard_motions::Find(motion->data());
        ASSERT_TRUE(edited);
        EXPECT_NE(edited->keys.size(), 2u) << "a key a frame of the action";
        EXPECT_FLOAT_EQ(last_y(edited), 1.25f) << "for the model the pack's file stands for, the pack's";
    }
    {
        const dc::data::pack_motions::ForModel model(b->data());
        EXPECT_FLOAT_EQ(last_y(dc::data::standard_motions::Find(motion->data())), 1.0f) << "for another model playing it, the game's";
    }
    {
        const dc::data::pack_motions::ForModel model(c->data());
        EXPECT_FLOAT_EQ(last_y(dc::data::standard_motions::Find(motion->data())), 1.25f) << "for a copy of the model's bytes, the pack's";
    }
    {
        const dc::data::pack_motions::ForModel outer(a->data());
        {
            const dc::data::pack_motions::ForModel inner(b->data());
            EXPECT_FLOAT_EQ(last_y(dc::data::standard_motions::Find(motion->data())), 1.0f) << "the inner scope's model";
        }
        EXPECT_FLOAT_EQ(last_y(dc::data::standard_motions::Find(motion->data())), 1.25f) << "the outer scope's again";
    }

    platform::datapacks::Clear();
    DataReadReset();
    fs::remove_all(dir);
}

} // namespace dc::test

