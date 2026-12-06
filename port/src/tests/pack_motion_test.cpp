// Motions from datapacks (convert/pack_motion.hpp): a model's clips as export-model writes them, read back as a pack's, change nothing; an
// edited clip changes its frames' keys in its action alone, the game posing them as the pack's file does.

#include <gtest/gtest.h>

#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <optional>
#include <print>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "gltf_builder.hpp"
#include "model_clips.hpp"
#include "model_math.hpp"
#include "pack_motion.hpp"

namespace {

using noktus::convert::GltfBuilder;
using noktus::convert::GltfDocument;
using noktus::convert::Matrix;
using noktus::convert::MotionChannel;
using noktus::convert::MotionKey;
using noktus::convert::MotionWords;
using noktus::convert::PackClip;
using noktus::convert::PackClipModel;
using Json = nlohmann::json;

constexpr const char *kAlias = "chara/test.chr/walk.mot";

const Matrix kRoot = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
// Turned a quarter about z and stretched along x: its scale keys over its turn make a pose glTF can't say as it is.
const Matrix kArm = {0, 2, 0, 0, -1, 0, 0, 0, 0, 0, 1, 0, 0.5f, 0, 0, 1};
const Matrix kHand = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 1, 0, 0, 1};
// Scaled at rest, twice its length along x.
const Matrix kFinger = {2, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0.5f, 0, 0, 1};
const Matrix kTip = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0.25f, 0, 0, 1};

MotionChannel Channel(std::int32_t frame, std::int32_t type, const std::vector<std::pair<std::uint32_t, std::array<float, 4>>> &keys) {
    MotionChannel made;
    made.alias = kAlias;
    made.frame = frame;
    made.type = type;
    for (const auto &[at, value] : keys) {
        MotionKey key;
        key.frame = at;
        key.value = value;
        made.keys.push_back(key);
    }
    return made;
}

// The root moved, the arm scaled and turned (the game's rotations w first, conjugated), the finger moved; the hand and the tip not.
std::vector<MotionChannel> Walk() {
    const float h = std::sqrt(0.5f);
    return {
        Channel(0, 2, {{0, {0, 0, 0, 0}}, {20, {0, 1, 0, 0}}, {40, {0, 2, 0, 0}}}),
        Channel(1, 1, {{0, {1, 1, 1, 0}}, {10, {2, 1, 1, 0}}, {20, {1, 3, 1, 0}}, {40, {1, 1, 1, 0}}}),
        Channel(1, 0, {{0, {1, 0, 0, 0}}, {20, {h, 0, 0, -h}}, {40, {1, 0, 0, 0}}}),
        Channel(3, 2, {{0, {0.5f, 0, 0, 0}}, {40, {0.5f, 0.125f, 0, 0}}}),
    };
}

MotionWords WordsOf(const std::vector<MotionChannel> &channels) {
    MotionWords words;
    for (const MotionChannel &channel : channels) {
        words.channels.push_back({static_cast<std::uint32_t>(channel.frame), static_cast<std::uint32_t>(channel.target),
                                  static_cast<std::uint32_t>(channel.type), static_cast<std::uint32_t>(channel.keys.size())});
        for (const MotionKey &key : channel.keys) {
            words.keys.push_back({key.frame, 0, 0, 0, std::bit_cast<std::uint32_t>(key.value[0]), std::bit_cast<std::uint32_t>(key.value[1]),
                                  std::bit_cast<std::uint32_t>(key.value[2]), std::bit_cast<std::uint32_t>(key.value[3])});
        }
    }
    return words;
}

Json MatrixJson(const Matrix &m) {
    Json list = Json::array();
    for (const float v : m) {
        list.push_back(double(v));
    }
    return list;
}

// The model and its two actions (0 to 20, 20 to 40), made as the model stage makes them: written (as export-model writes them) or not.
struct Model {
    GltfDocument          document;
    std::vector<PackClip> clips;
};

Model Build(const std::vector<MotionChannel> &channels, bool keep) {
    GltfBuilder gltf;
    gltf.keep_clips = keep;
    gltf.doc["nodes"] = Json::array({{{"name", "root"}, {"matrix", MatrixJson(kRoot)}, {"children", {1}}},
                                     {{"name", "arm"}, {"matrix", MatrixJson(kArm)}, {"children", {2}}},
                                     {{"name", "hand"}, {"matrix", MatrixJson(kHand)}, {"children", {3}}},
                                     {{"name", "finger"}, {"matrix", MatrixJson(kFinger)}, {"children", {4}}},
                                     {{"name", "tip"}, {"matrix", MatrixJson(kTip)}}});
    gltf.doc["scenes"][0]["nodes"] = {0};
    noktus::convert::PrepareTransformNodes(gltf, {channels});
    Model model;
    for (const auto &[name, start, end] : {std::tuple{"stride", 0, 20}, std::tuple{"halt", 20, 40}}) {
        EXPECT_TRUE(noktus::convert::AnimationClip(gltf, name, channels, start, end, 0, true));
        model.clips.push_back({name, name, static_cast<std::uint64_t>(start), static_cast<std::uint64_t>(end), true});
    }
    model.document = gltf.Finish();
    return model;
}

PackClipModel ModelOf(const Model &staged) {
    return {staged.document.doc.at("nodes"), staged.document.doc.at("extras").at("clip_state"), 0, {kRoot, kArm, kHand, kFinger, kTip}};
}

// A sampler's output values of an animation's channel on a node's path, to change in place.
std::vector<float *> Output(GltfDocument &document, const std::string &animation, std::size_t node, const std::string &path) {
    for (const Json &a : document.doc.at("animations")) {
        if (a.at("name") != animation) {
            continue;
        }
        for (const Json &channel : a.at("channels")) {
            if (channel.at("target").at("node") == node && channel.at("target").at("path") == path) {
                const Json &sampler = a.at("samplers").at(channel.at("sampler").get<std::size_t>());
                const Json &accessor = document.doc.at("accessors").at(sampler.at("output").get<std::size_t>());
                const Json &view = document.doc.at("bufferViews").at(accessor.at("bufferView").get<std::size_t>());
                auto       *at = reinterpret_cast<float *>(document.buffers.at(0).data() + view.value("byteOffset", std::size_t{0}) +
                                                     accessor.value("byteOffset", std::size_t{0}));
                std::vector<float *> values;
                const std::size_t    width = accessor.at("type") == "VEC4" ? 4 : 3;
                for (std::size_t i = 0; i < accessor.at("count").get<std::size_t>() * width; i++) {
                    values.push_back(at + i);
                }
                return values;
            }
        }
    }
    return {};
}

// The game's pose of a frame at a source frame, from the motion's keys as its evaluator samples them (the rest where a kind has none).
struct Pose {
    noktus::convert::Basis   basis;
    noktus::convert::Vector3 translation;
};
Pose GamePose(const MotionWords &words, std::size_t frame, const Matrix &rest, float at) {
    const std::vector<MotionChannel>      channels = noktus::convert::ChannelsOfWords(words, kAlias);
    std::array<const MotionChannel *, 3> kinds{};
    for (const MotionChannel &channel : channels) {
        if (channel.frame == static_cast<std::int32_t>(frame) && channel.type >= 0 && channel.type <= 2) {
            kinds[channel.type] = &channel;
        }
    }
    noktus::convert::Basis rotated = noktus::convert::BasisOf(rest);
    if (kinds[0] != nullptr) {
        const std::vector<float> q = noktus::convert::SampleTransform(kinds[0]->keys, true, at);
        rotated = noktus::convert::RotationBasis({q[0], q[1], q[2], q[3]});
    }
    Pose pose{rotated, {rest[12], rest[13], rest[14]}};
    if (kinds[1] != nullptr) {
        const std::vector<float> s = noktus::convert::SampleTransform(kinds[1]->keys, false, at);
        pose.basis = noktus::convert::Product(noktus::convert::Diagonal({s[0], s[1], s[2]}), rotated);
    }
    if (kinds[2] != nullptr) {
        const std::vector<float> t = noktus::convert::SampleTransform(kinds[2]->keys, false, at);
        pose.translation = {t[0], t[1], t[2]};
    }
    return pose;
}

} // namespace

// export-model's clips, read back as a pack's model, are the game's: nothing changes.
TEST(PackMotion, AnExportReadBackChangesNothing) {
    const std::vector<MotionChannel> walk = Walk();
    const Model                      staged = Build(walk, false);
    const Model                      exported = Build(walk, true);
    ASSERT_FALSE(staged.document.doc.at("extras").at("clip_state").at("helpers").empty() &&
                 staged.document.doc.at("extras").at("clip_state").at("baked").empty())
        << "the arm is neither baked again nor helped: the fixture tests less";
    const auto edit = noktus::convert::ApplyPackClips(kAlias, WordsOf(walk), ModelOf(staged), staged.clips, exported.document);
    EXPECT_FALSE(edit.words);
    for (const std::string &line : edit.edited) {
        ADD_FAILURE() << "edited: " << line;
    }
    EXPECT_TRUE(edit.said.empty()) << edit.said.front();
}

// A root moved further in one action: its translation is the pack's at every frame of that action (the last shared with the next), the
// game's at every other frame, and every other channel the game's word for word.
TEST(PackMotion, AnEditedTranslationChangesItsActionAlone) {
    const std::vector<MotionChannel> walk = Walk();
    const MotionWords                words = WordsOf(walk);
    const Model                      staged = Build(walk, false);
    Model                            exported = Build(walk, true);
    for (float *value : Output(exported.document, "stride", 0, "translation")) {
        *value += 0.25f;
    }
    const auto edit = noktus::convert::ApplyPackClips(kAlias, words, ModelOf(staged), staged.clips, exported.document);
    ASSERT_TRUE(edit.words);
    ASSERT_EQ(edit.edited.size(), 1u);
    EXPECT_EQ(edit.edited[0], "stride: root translation");
    for (std::uint32_t t = 0; t <= 40; t++) {
        const Pose before = GamePose(words, 0, kRoot, static_cast<float>(t));
        const Pose after = GamePose(*edit.words, 0, kRoot, static_cast<float>(t));
        for (std::size_t i = 0; i < 3; i++) {
            // The action's last frame is the next one's first: it shows the edit.
            EXPECT_NEAR(after.translation[i], before.translation[i] + (t <= 20 ? 0.25f : 0.0f), 1e-5f) << "frame " << t << ", axis " << i;
        }
    }
    // Every other list, word for word.
    ASSERT_EQ(edit.words->channels.size(), words.channels.size());
    for (std::size_t c = 1; c < words.channels.size(); c++) {
        EXPECT_EQ(edit.words->channels[c], words.channels[c]);
    }
    const std::size_t first_others = words.channels[0][3];
    EXPECT_TRUE(std::equal(words.keys.begin() + static_cast<std::ptrdiff_t>(first_others), words.keys.end(),
                           edit.words->keys.end() - static_cast<std::ptrdiff_t>(words.keys.size() - first_others)));
}

// The arm turned another way in the second action: the game poses it as the pack's file does at every frame of that action, its first
// action's keys untouched.
TEST(PackMotion, AnEditedTurnIsTheGamesPose) {
    const std::vector<MotionChannel> walk = Walk();
    const MotionWords                words = WordsOf(walk);
    const Model                      staged = Build(walk, false);
    Model                            exported = Build(walk, true);
    const Json &helpers = staged.document.doc.at("extras").at("clip_state").at("helpers");
    ASSERT_EQ(helpers.size(), 1u) << "the arm's pose shears: a helper turns it";
    const std::size_t turned = helpers[0][1].get<std::size_t>();
    std::vector<float *>             rotation = Output(exported.document, "halt", turned, "rotation");
    ASSERT_FALSE(rotation.empty());
    // A quarter turn about x after each key's.
    const float h = std::sqrt(0.5f);
    for (std::size_t k = 0; k + 3 < rotation.size(); k += 4) {
        const noktus::convert::Quaternion q = {*rotation[k], *rotation[k + 1], *rotation[k + 2], *rotation[k + 3]};
        const noktus::convert::Quaternion r = {h, 0, 0, h};
        const noktus::convert::Quaternion p = {r[3] * q[0] + r[0] * q[3] + r[1] * q[2] - r[2] * q[1], r[3] * q[1] - r[0] * q[2] + r[1] * q[3] + r[2] * q[0],
                                               r[3] * q[2] + r[0] * q[1] - r[1] * q[0] + r[2] * q[3], r[3] * q[3] - r[0] * q[0] - r[1] * q[1] - r[2] * q[2]};
        for (std::size_t lane = 0; lane < 4; lane++) {
            *rotation[k + lane] = p[lane];
        }
    }
    const auto edit = noktus::convert::ApplyPackClips(kAlias, words, ModelOf(staged), staged.clips, exported.document);
    ASSERT_TRUE(edit.words);
    ASSERT_EQ(edit.edited.size(), 1u);
    EXPECT_TRUE(edit.edited[0].starts_with("halt: arm rotation")) << edit.edited[0];
    for (std::uint32_t t = 0; t < 20; t++) {
        const Pose before = GamePose(words, 1, kArm, static_cast<float>(t));
        const Pose after = GamePose(*edit.words, 1, kArm, static_cast<float>(t));
        EXPECT_LT(noktus::convert::Difference(after.basis, before.basis), 1e-6f) << "frame " << t << ", the first action's";
    }
    // In the second action, the game's pose is turned, its scale the same (the file's own pose read back exactly is the last check).
    for (std::uint32_t t = 20; t <= 40; t++) {
        const Pose before = GamePose(words, 1, kArm, static_cast<float>(t));
        const Pose after = GamePose(*edit.words, 1, kArm, static_cast<float>(t));
        EXPECT_GT(noktus::convert::Difference(after.basis, before.basis), 1e-2f) << "frame " << t << " is turned";
        // Scale along the rows is the game's as before: a turn doesn't stretch.
        for (std::size_t r = 0; r < 3; r++) {
            const float a = std::hypot(after.basis[r][0], after.basis[r][1], after.basis[r][2]);
            const float b = std::hypot(before.basis[r][0], before.basis[r][1], before.basis[r][2]);
            EXPECT_NEAR(a, b, 1e-4f) << "frame " << t << ", row " << r;
        }
    }
    // The edited motion's clips are the pack's: read back again, nothing more changes.
    const auto again = noktus::convert::ApplyPackClips(kAlias, *edit.words, ModelOf(staged), staged.clips, exported.document);
    EXPECT_FALSE(again.words) << (again.edited.empty() ? "" : again.edited.front());
}

// A frame the motion doesn't move, moved by the pack in one action: a list of its own, resting either side of the action. A frame past
// the highest the motion moves isn't given one: a model the motion plays on may not have it.
TEST(PackMotion, AFrameTheMotionDidntMoveGetsItsOwnList) {
    const std::vector<MotionChannel> walk = Walk();
    const MotionWords                words = WordsOf(walk);
    const Model                      staged = Build(walk, false);
    Model                            exported = Build(walk, true);
    // The hand moved as the root is, in the second action: its channel on the root's sampler.
    Json &halt = exported.document.doc.at("animations").at(1);
    for (const Json &channel : Json(halt.at("channels"))) {
        if (channel.at("target").at("node") == 0 && channel.at("target").at("path") == "translation") {
            Json moved = channel;
            moved["target"]["node"] = 2;
            halt["channels"].push_back(moved);
            moved["target"]["node"] = 4;
            halt["channels"].push_back(std::move(moved));
        }
    }
    const auto edit = noktus::convert::ApplyPackClips(kAlias, words, ModelOf(staged), staged.clips, exported.document);
    ASSERT_TRUE(edit.words);
    ASSERT_EQ(edit.edited.size(), 1u);
    EXPECT_EQ(edit.edited[0], "halt: hand translation");
    ASSERT_EQ(edit.said.size(), 1u);
    EXPECT_EQ(edit.said[0], "halt: tip isn't a frame the motion moves on every model it plays on: left as the game's");
    ASSERT_EQ(edit.words->channels.size(), words.channels.size() + 1);
    EXPECT_EQ(edit.words->channels[0][0], 2u) << "first, before any vertex lists of its frame";
    EXPECT_EQ(edit.words->channels[0][2], 2u);
    for (std::uint32_t t = 0; t <= 50; t++) {
        const Pose hand = GamePose(*edit.words, 2, kHand, static_cast<float>(t));
        const Pose root = GamePose(words, 0, kRoot, static_cast<float>(t));
        for (std::size_t i = 0; i < 3; i++) {
            const float expected = t >= 20 && t <= 40 ? root.translation[i] : kHand[12 + i];
            EXPECT_NEAR(hand.translation[i], expected, 1e-5f) << "frame " << t << ", axis " << i;
        }
    }
}

// A file that can't be read whole changes nothing, and says why.
TEST(PackMotion, AFileItCantReadChangesNothing) {
    const std::vector<MotionChannel> walk = Walk();
    const Model                      staged = Build(walk, false);
    Model                            exported = Build(walk, true);
    exported.document.doc["animations"][0]["samplers"][0]["output"] = 9999;
    const auto edit = noktus::convert::ApplyPackClips(kAlias, WordsOf(walk), ModelOf(staged), staged.clips, exported.document);
    EXPECT_FALSE(edit.words);
    ASSERT_FALSE(edit.said.empty());
    EXPECT_EQ(edit.said.back(), "a sampler names an accessor the file hasn't");
}

// Every model export-model wrote from the data, read back as a pack's, leaves every motion it plays word for word (DC_MODEL_DATA, a data
// folder set up since layout 5; DC_MODEL_EXPORT, export-model's folder from it).
TEST(PackMotion, EveryExportReadBackChangesNothing) {
    const char *data_root = std::getenv("DC_MODEL_DATA");
    const char *export_root = std::getenv("DC_MODEL_EXPORT");
    if (data_root == nullptr || export_root == nullptr) {
        GTEST_SKIP() << "Set DC_MODEL_DATA to set-up data and DC_MODEL_EXPORT to export-model's folder from it";
    }
    namespace fs = std::filesystem;
    const fs::path data(data_root);
    const fs::path exported(export_root);
    const auto     read = [](const fs::path &path) {
        std::ifstream file(path, std::ios::binary);
        return std::vector<unsigned char>(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
    };
    const Json index = Json::parse(read(data / "models.json"));
    const auto started = std::chrono::steady_clock::now();
    std::size_t bundles = 0, models = 0, motions = 0, clips = 0;
    double      applied = 0; // seconds in ApplyPackClips
    for (const fs::directory_entry &entry : fs::recursive_directory_iterator(data)) {
        const std::string name = entry.path().filename().string();
        if (!name.ends_with(".clips.json")) {
            continue;
        }
        const fs::path    stem = entry.path().parent_path() / name.substr(0, name.size() - std::string_view(".clips.json").size());
        const std::string bundle = fs::relative(stem, data).generic_string() + ".gltf";
        const Json        gltf = Json::parse(read(data / bundle));
        const Json        sidecar = Json::parse(read(stem.string() + ".game.json"));
        const Json        clips_doc = Json::parse(read(entry.path()));
        bundles++;
        for (const noktus::convert::PackClipSet &set : noktus::convert::BundleClips(bundle, gltf, sidecar, clips_doc)) {
            const std::vector<unsigned char> glb = read(exported / (set.path + ".glb"));
            ASSERT_GE(glb.size(), 20u) << set.path;
            std::uint32_t json_size = 0;
            std::memcpy(&json_size, glb.data() + 12, 4);
            GltfDocument pack;
            pack.doc = Json::parse(glb.begin() + 20, glb.begin() + 20 + json_size);
            const std::size_t bin = 20 + json_size;
            if (bin + 8 <= glb.size()) {
                std::uint32_t bin_size = 0;
                std::memcpy(&bin_size, glb.data() + bin, 4);
                pack.buffers.emplace_back(glb.begin() + static_cast<std::ptrdiff_t>(bin + 8), glb.begin() + static_cast<std::ptrdiff_t>(bin + 8 + bin_size));
            }
            models++;
            for (const auto &[motion, list] : set.clips) {
                ASSERT_TRUE(index.contains(motion) && index[motion].contains("motion")) << motion;
                const std::vector<unsigned char> file = read(data / index[motion]["motion"].get<std::string>());
                std::string                      why;
                const auto words = noktus::convert::ReadMotionGlb(std::span(reinterpret_cast<const std::uint8_t *>(file.data()), file.size()), &why);
                ASSERT_TRUE(words) << motion << ": " << why;
                const auto applying = std::chrono::steady_clock::now();
                const auto edit = noktus::convert::ApplyPackClips(motion, *words, set.model, list, pack);
                applied += std::chrono::duration<double>(std::chrono::steady_clock::now() - applying).count();
                EXPECT_FALSE(edit.words) << set.path << " " << motion << ": " << (edit.edited.empty() ? "" : edit.edited.front()) << " ("
                                         << edit.edited.size() << " frames)";
                for (const std::string &line : edit.said) {
                    EXPECT_TRUE(line.ends_with("its shape keys stay the game's")) << set.path << " " << motion << ": " << line;
                }
                motions++;
                clips += list.size();
            }
        }
    }
    EXPECT_GT(models, 0u);
    std::println("{} bundles, {} models, {} motions of them, {} clips read back unchanged, in {:.1f} s ({:.1f} s reading them back)", bundles,
                 models, motions, clips, std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count(), applied);
}

// A tool's file whose names are another case and carry codes (as a tool may write them) is read by the names before their codes, a shear
// helper's too: read back, it changes nothing.
TEST(PackMotion, RenamedFramesAreFoundByTheirNames) {
    const std::vector<MotionChannel> walk = Walk();
    const Model                      staged = Build(walk, false);
    Model                            exported = Build(walk, true);
    // Every name upper case, with codes on (the helper's before its ".ROTATION").
    std::size_t renamed_helpers = 0;
    for (Json &node : exported.document.doc.at("nodes")) {
        std::string name = node.value("name", "");
        const bool  helper = name.ends_with(".rotation");
        if (helper) {
            name.resize(name.size() - std::string_view(".rotation").size());
            renamed_helpers++;
        }
        name += "__XY";
        if (helper) {
            name += ".rotation";
        }
        for (char &c : name) {
            c = static_cast<char>(c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c);
        }
        node["name"] = name;
    }
    ASSERT_EQ(renamed_helpers, 1u);
    const auto edit = noktus::convert::ApplyPackClips(kAlias, WordsOf(walk), ModelOf(staged), staged.clips, exported.document);
    EXPECT_FALSE(edit.words) << (edit.edited.empty() ? "" : edit.edited.front());
    EXPECT_TRUE(edit.said.empty()) << edit.said.front();
}

// A frame scaled at rest that the motion moves but doesn't turn, turned by the pack in one action: in the others it keeps its resting
// scale (a rotation list replaces the resting basis, scale and all, so its scale gets a list of its own).
TEST(PackMotion, ATurnOfAFrameScaledAtRestKeepsItsScaleElsewhere) {
    const std::vector<MotionChannel> walk = Walk();
    const MotionWords                words = WordsOf(walk);
    const Model                      staged = Build(walk, false);
    Model                            exported = Build(walk, true);
    // The finger turned as the arm's helper turns, in the second action.
    Json &halt = exported.document.doc.at("animations").at(1);
    const std::size_t helper = staged.document.doc.at("extras").at("clip_state").at("helpers")[0][1].get<std::size_t>();
    for (const Json &channel : Json(halt.at("channels"))) {
        if (channel.at("target").at("node") == helper && channel.at("target").at("path") == "rotation") {
            Json turned = channel;
            turned["target"]["node"] = 3;
            halt["channels"].push_back(std::move(turned));
        }
    }
    const auto edit = noktus::convert::ApplyPackClips(kAlias, words, ModelOf(staged), staged.clips, exported.document);
    ASSERT_TRUE(edit.words);
    ASSERT_EQ(edit.edited.size(), 1u);
    EXPECT_EQ(edit.edited[0], "halt: finger rotation scale");
    for (std::uint32_t t = 0; t <= 50; t++) {
        const Pose before = GamePose(words, 3, kFinger, static_cast<float>(t));
        const Pose after = GamePose(*edit.words, 3, kFinger, static_cast<float>(t));
        if (t < 20 || t > 40) {
            EXPECT_LT(noktus::convert::Difference(after.basis, before.basis), 1e-5f) << "frame " << t;
        }
    }
    // glTF stretches the turned finger along its own turned length, which the game (scaling after turning) can't: it's said.
    ASSERT_EQ(edit.said.size(), 1u);
    EXPECT_EQ(edit.said[0], "halt: finger is posed as near as the game can (it scales after it turns, so it can't shear)");
}

// A pack's model file is read whole or not at all, whatever it holds: never past its bytes, never throwing.
TEST(PackMotion, APackFileIsReadWholeOrNotAtAll) {
    const auto none = [](const std::string &) -> std::optional<std::vector<std::uint8_t>> { return std::nullopt; };
    const auto glb = [](std::uint32_t declared, std::uint32_t json_length, const std::string &json) {
        std::vector<std::uint8_t> bytes(20);
        const auto                put = [&](std::size_t at, std::uint32_t v) { std::memcpy(bytes.data() + at, &v, 4); };
        put(0, 0x46546C67u);
        put(4, 2);
        put(8, declared);
        put(12, json_length);
        put(16, 0x4E4F534Au);
        bytes.insert(bytes.end(), json.begin(), json.end());
        return bytes;
    };
    std::string why;
    const std::string json = R"({"asset":{"version":"2.0"}})";
    EXPECT_TRUE(noktus::convert::ReadPackGltf(glb(20 + json.size(), json.size(), json), "a/b.glb", none, why)) << why;
    for (const std::uint32_t declared : {0u, 12u, 19u, 1000000u}) {
        EXPECT_FALSE(noktus::convert::ReadPackGltf(glb(declared, json.size(), json), "a/b.glb", none, why)) << declared;
    }
    EXPECT_FALSE(noktus::convert::ReadPackGltf(glb(20 + json.size(), json.size() + 1, json), "a/b.glb", none, why));
    for (const char *bad : {R"({"buffers":[5]})", R"({"buffers":[{"uri":5}]})", R"({"buffers":7})", "[1,2]", "{not json",
                            R"({"buffers":[{"uri":"data:application/octet-stream;base64,@@"}]})"}) {
        const std::string text = bad;
        EXPECT_FALSE(noktus::convert::ReadPackGltf(std::span(reinterpret_cast<const std::uint8_t *>(text.data()), text.size()), "a/b.gltf", none, why))
            << bad;
    }
    // A buffer beside it, its name escaped as a tool writes a space; one written into it.
    std::string asked;
    const auto  beside = [&](const std::string &path) -> std::optional<std::vector<std::uint8_t>> {
        asked = path;
        return std::vector<std::uint8_t>{1, 2, 3};
    };
    // Never above the data's root, however it's written: the neighbour isn't even asked.
    for (const char *uri : {"../../../etc/passwd", "a/../../../../x", "%2e%2e/%2e%2e/%2e%2e/x", "/etc/passwd", "C:/x", "a\\..\\..\\..\\x"}) {
        const std::string text = Json{{"buffers", Json::array({Json{{"uri", uri}}})}}.dump();
        asked.clear();
        EXPECT_FALSE(noktus::convert::ReadPackGltf(std::span(reinterpret_cast<const std::uint8_t *>(text.data()), text.size()), "chara/c01d/c01d.gltf",
                                                   beside, why))
            << uri;
        EXPECT_EQ(asked, "") << uri;
    }
    // One large buffer named many times is refused once they hold more than a model's file may.
    const auto large = [](const std::string &) -> std::optional<std::vector<std::uint8_t>> {
        return std::vector<std::uint8_t>(noktus::convert::kMostPackBytes / 3);
    };
    const std::string many = R"({"buffers":[{"uri":"a.bin"},{"uri":"a.bin"},{"uri":"a.bin"},{"uri":"a.bin"}]})";
    EXPECT_FALSE(noktus::convert::ReadPackGltf(std::span(reinterpret_cast<const std::uint8_t *>(many.data()), many.size()), "x/y.gltf", large, why));
    EXPECT_EQ(why, "it and its buffers hold more than a model's file may");
    const std::string gltf = R"({"buffers":[{"uri":"My%20Edit.bin"},{"uri":"data:application/octet-stream;base64,AQID"}]})";
    const auto read = noktus::convert::ReadPackGltf(std::span(reinterpret_cast<const std::uint8_t *>(gltf.data()), gltf.size()), "chara/c01d/c01d.gltf",
                                                    beside, why);
    ASSERT_TRUE(read) << why;
    EXPECT_EQ(asked, "chara/c01d/My Edit.bin");
    ASSERT_EQ(read->buffers.size(), 2u);
    EXPECT_EQ(read->buffers[1], (std::vector<std::uint8_t>{1, 2, 3}));
}

