// The model stage's pieces on fixtures made here: frame-name codes, and morphs as one target a pose (convert/model_records.hpp,
// convert/model_clips.hpp).

#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <format>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include "gltf_builder.hpp"
#include "model_clips.hpp"
#include "model_records.hpp"

namespace {

using noktus::convert::FrameCodes;
using noktus::convert::ReadFrameCodes;
using Json = nlohmann::json;

TEST(ConvertModels, FrameCodesReadAsTheGameReadsThem) {
    FrameCodes codes = ReadFrameCodes("sky__CFS");
    EXPECT_EQ(codes.codes, "CFS");
    EXPECT_TRUE(codes.self_lit && codes.unfogged && codes.one_sided);
    EXPECT_FALSE(codes.light) << "a sky dome is named self-lit and unfogged, but isn't a light";

    codes = ReadFrameCodes("lamp01__cf");
    EXPECT_TRUE(codes.light);

    codes = ReadFrameCodes("o02_ha__sna7f");
    EXPECT_TRUE(codes.one_sided);
    EXPECT_EQ(codes.alpha_ref, 0x7F);
    EXPECT_EQ(codes.blend, 0);

    codes = ReadFrameCodes("fire__CFAPP");
    EXPECT_EQ(codes.blend, 1);
    EXPECT_FALSE(codes.alpha_ref);
    EXPECT_FALSE(codes.light) << "an added flame isn't drawn as a light";

    codes = ReadFrameCodes("shade__ANNzo");
    EXPECT_EQ(codes.blend, -1);
    EXPECT_FALSE(codes.depth_write);
    EXPECT_TRUE(codes.ignore_depth);

    codes = ReadFrameCodes("window__CTF");
    EXPECT_TRUE(codes.self_lit && codes.boosted);
    EXPECT_FALSE(codes.light);

    // A billboard's axis is its own letter, not a code: here not an alpha test.
    codes = ReadFrameCodes("leaf__ba7f");
    EXPECT_FALSE(codes.alpha_ref);

    // A test's reference cut short is the one character, as htoi reads it, and the codes stop; FrameNameIsLight gives such a name up.
    EXPECT_EQ(ReadFrameCodes("cut__A7").alpha_ref, 7);
    // A last A with nothing after it clears the reference (the Queens waterfall, taki1__a01a).
    EXPECT_EQ(ReadFrameCodes("taki1__a01a").alpha_ref, 0);
    EXPECT_FALSE(ReadFrameCodes("lamp__CFA7").light);

    codes = ReadFrameCodes("body");
    EXPECT_TRUE(codes.codes.empty());
    EXPECT_TRUE(codes.depth_write);
    EXPECT_FALSE(codes.one_sided);

    // The codes are looked for from the name's second letter, as SetFrameAttr does.
    EXPECT_TRUE(ReadFrameCodes("__C").self_lit);
    EXPECT_FALSE(ReadFrameCodes("_").self_lit);
}

// An accessor of floats from a finished document, sparse or not.
std::vector<float> Floats(const noktus::convert::GltfDocument &document, std::size_t index) {
    const Json       &accessor = document.doc.at("accessors").at(index);
    const std::size_t width = accessor.at("type") == "SCALAR" ? 1 : accessor.at("type") == "VEC3" ? 3 : 4;
    const std::size_t count = accessor.at("count").get<std::size_t>();
    const auto        bytes = [&](std::size_t view) {
        const Json &json = document.doc.at("bufferViews").at(view);
        return document.buffers.at(0).data() + json.value("byteOffset", std::size_t{0});
    };
    std::vector<float> values(count * width, 0.0f);
    if (accessor.contains("bufferView")) {
        std::memcpy(values.data(), bytes(accessor["bufferView"].get<std::size_t>()) + accessor.value("byteOffset", std::size_t{0}),
                    values.size() * sizeof(float));
    }
    if (accessor.contains("sparse")) {
        const Json               &sparse = accessor["sparse"];
        const std::size_t         moved = sparse.at("count").get<std::size_t>();
        std::vector<std::uint32_t> indices(moved);
        std::memcpy(indices.data(), bytes(sparse["indices"]["bufferView"].get<std::size_t>()), moved * 4);
        const unsigned char *data = bytes(sparse["values"]["bufferView"].get<std::size_t>());
        for (std::size_t i = 0; i < moved; i++) {
            std::memcpy(values.data() + indices[i] * width, data + i * width * 4, width * 4);
        }
    }
    return values;
}

// A vertex's place at a frame as MotionProc moves it: the key and how far towards the next found from the frame's first vertex channel, every
// channel then taking its own keys of those numbers (here held at its last where it has fewer).
using Keys = std::vector<std::pair<std::uint32_t, std::array<float, 3>>>;
std::array<float, 3> AsTheGame(const Keys &first, const Keys &own, float frame) {
    std::size_t key = 0;
    float       t = 0.0f;
    if (frame >= static_cast<float>(first.back().first)) {
        key = first.size() - 1;
    } else if (frame > static_cast<float>(first.front().first)) {
        while (static_cast<float>(first[key + 1].first) <= frame) {
            key++;
        }
        t = (frame - static_cast<float>(first[key].first)) / static_cast<float>(first[key + 1].first - first[key].first);
    }
    const std::array<float, 3> &a = own[std::min(key, own.size() - 1)].second;
    const std::array<float, 3> &b = own[std::min(key + 1, own.size() - 1)].second;
    return {a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t};
}

TEST(ConvertModels, MorphsAreOneTargetAPoseBlendedBetweenKeys) {
    using noktus::convert::MotionChannel;
    using noktus::convert::MotionKey;
    // Three positions; the second is welded into two of the glTF's vertices. The mesh is skinned, its vertices turned into the model's space
    // by a quarter turn about z.
    const std::vector<std::array<float, 3>> rest = {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}};
    const std::vector<std::uint32_t>        source = {0, 1, 2, 1};
    noktus::convert::GltfBuilder            gltf;
    gltf.doc["nodes"] = Json::array({{{"name", "face"}, {"mesh", std::size_t{0}}}});
    gltf.doc["meshes"] = Json::array({{{"primitives", Json::array({{{"attributes", Json::object()}}})}, {"extras", Json::object()}}});
    const Json meshes = Json::array({{{"frame", 0},
                                      {"vertex_count", 3},
                                      {"to_model", {0, 1, 0, 0, -1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}},
                                      {"streams", {{"positions", rest}}},
                                      {"primitives", Json::array({{{"source_vertices", source}}})}}});
    // The second position (vertex 2 to the motion, its first channel) keyed at 0, 10 and 20; the third at 5, 15 and 25, which the game
    // reads at the first channel's frames, key for key.
    const Keys second = {{0, {1, 0, 0}}, {10, {1, 2, 0}}, {20, {1, 2, 0}}};
    const Keys third = {{5, {0, 1, 0}}, {15, {0, 1, 3}}, {25, {0, 1, 1}}};
    std::vector<MotionChannel>                                        channels(2);
    for (const auto &[channel, vertex, keys] : {std::tuple{&channels[0], 2, &second}, std::tuple{&channels[1], 3, &third}}) {
        channel->frame = 0;
        channel->target = vertex;
        channel->type = 12;
        for (const auto &[frame, value] : *keys) {
            MotionKey key;
            key.frame = frame;
            key.value = {value[0], value[1], value[2], 0};
            channel->keys.push_back(key);
        }
    }
    const std::vector<noktus::convert::MorphMotion> motions = {{"talk", channels}};
    noktus::convert::PrepareMorphs(gltf, meshes, motions);
    // The first channel's keys: 0 at rest, 10 and 20 two poses.
    ASSERT_EQ(gltf.morph_targets.at(0), 2u);
    EXPECT_EQ(gltf.doc["meshes"][0]["extras"]["targetNames"], Json({"talk_10", "talk_20"}));
    EXPECT_EQ(gltf.stats.morph_unlike, 1u) << "the third position's channel is keyed at other frames";
    const auto clip = noktus::convert::AnimationClip(gltf, "talk#0", channels, 2, 18, 0, true);
    ASSERT_TRUE(clip);
    const noktus::convert::GltfDocument document = gltf.Finish();
    const Json                         &animation = document.doc.at("animations").at(*clip);
    ASSERT_EQ(animation.at("channels").size(), 1u);
    EXPECT_EQ(animation["channels"][0]["target"]["path"], "weights");
    const Json               &sampler = animation.at("samplers").at(0);
    const std::vector<float>  seconds = Floats(document, sampler.at("input").get<std::size_t>());
    const std::vector<float>  weights = Floats(document, sampler.at("output").get<std::size_t>());
    std::vector<std::vector<float>> targets;
    for (const Json &target : document.doc.at("meshes").at(0).at("primitives").at(0).at("targets")) {
        targets.push_back(Floats(document, target.at("POSITION").get<std::size_t>()));
    }
    ASSERT_EQ(targets.size(), 2u);
    ASSERT_EQ(weights.size(), seconds.size() * 2);
    // At every moment the clip samples, and halfway between, the mesh is where the game puts it, turned into the model's space.
    for (std::size_t s = 0; s < seconds.size(); s++) {
        for (const float part : {0.0f, 0.5f}) {
            if (part > 0 && s + 1 == seconds.size()) {
                continue;
            }
            const std::size_t next = part > 0 ? s + 1 : s;
            const float       frame = 2.0f + (seconds[s] + (seconds[next] - seconds[s]) * part) * 30.0f;
            for (std::size_t v = 0; v < source.size(); v++) {
                std::array<float, 3> moved{};
                for (std::size_t k = 0; k < 2; k++) {
                    const float weight = weights[s * 2 + k] + (weights[next * 2 + k] - weights[s * 2 + k]) * part;
                    for (std::size_t axis = 0; axis < 3; axis++) {
                        moved[axis] += weight * targets[k][v * 3 + axis];
                    }
                }
                std::array<float, 3> expected{};
                if (source[v] == 1 || source[v] == 2) {
                    const std::array<float, 3> at = AsTheGame(second, source[v] == 1 ? second : third, frame);
                    const std::array<float, 3> d = {at[0] - rest[source[v]][0], at[1] - rest[source[v]][1], at[2] - rest[source[v]][2]};
                    expected = {-d[1], d[0], d[2]};
                }
                for (std::size_t axis = 0; axis < 3; axis++) {
                    EXPECT_NEAR(moved[axis], expected[axis], 1e-5f) << "frame " << frame << ", vertex " << v << ", axis " << axis;
                }
            }
        }
    }
}

// MotionProc reads a frame's vertex channels as one run from the first: a channel of another kind inside it, or a second run, it would read
// otherwise, which the model stage reports.
TEST(ConvertModels, VertexChannelsTheGameReadsOtherwiseAreReported) {
    using noktus::convert::MotionChannel;
    using noktus::convert::MotionKey;
    const auto channel = [](std::int32_t type, std::int32_t target) {
        MotionChannel made;
        made.frame = 0;
        made.type = type;
        made.target = target;
        for (const std::uint32_t frame : {0u, 10u}) {
            MotionKey key;
            key.frame = frame;
            key.value = {0, 0, static_cast<float>(frame), 0};
            made.keys.push_back(key);
        }
        return made;
    };
    const Json meshes = Json::array({{{"frame", 0},
                                      {"vertex_count", 2},
                                      {"streams", {{"positions", Json::array({{0, 0, 0}, {1, 0, 0}})}}},
                                      {"primitives", Json::array({{{"source_vertices", {0, 1}}}})}}});
    const auto reported = [&](const std::vector<MotionChannel> &channels) {
        noktus::convert::GltfBuilder gltf;
        gltf.doc["nodes"] = Json::array({{{"name", "face"}, {"mesh", std::size_t{0}}}});
        gltf.doc["meshes"] = Json::array({{{"primitives", Json::array({{{"attributes", Json::object()}}})}, {"extras", Json::object()}}});
        const std::vector<noktus::convert::MorphMotion> motions = {{"talk", channels}};
        noktus::convert::PrepareMorphs(gltf, meshes, motions);
        return gltf.stats.morph_unlike;
    };
    // A rotation before the run is read on its own.
    EXPECT_EQ(reported({channel(0, 0), channel(12, 1), channel(12, 2)}), 0u);
    // One inside it would be read as a vertex.
    EXPECT_EQ(reported({channel(12, 1), channel(0, 0), channel(12, 2)}), 1u);
    // A second run, after another frame's channel, takes its own first's keys.
    std::vector<MotionChannel> split = {channel(12, 1), channel(0, 0), channel(12, 2)};
    split[1].frame = 1;
    EXPECT_EQ(reported(split), 1u);
}

// A walk: a root carrying a face's mesh, moved; an arm turned a quarter about z and stretched along x, whose scale keys over its turn make
// a pose glTF can't say as it is (baked again, or a helper); a vertex of the face moved.
std::vector<noktus::convert::MotionChannel> WalkChannels(const std::string &alias) {
    using noktus::convert::MotionChannel;
    using noktus::convert::MotionKey;
    const auto channel = [&](std::int32_t frame, std::int32_t type, std::int32_t target, const std::vector<std::pair<std::uint32_t, std::array<float, 4>>> &keys) {
        MotionChannel made;
        made.alias = alias;
        made.frame = frame;
        made.type = type;
        made.target = target;
        for (const auto &[at, value] : keys) {
            MotionKey key;
            key.frame = at;
            key.value = value;
            made.keys.push_back(key);
        }
        return made;
    };
    const float h = std::sqrt(0.5f);
    return {
        channel(0, 2, 0, {{0, {0, 0, 0, 0}}, {20, {0, 1, 0, 0}}}),
        channel(1, 1, 0, {{0, {1, 1, 1, 0}}, {10, {2, 1, 1, 0}}, {20, {1, 3, 1, 0}}}),
        channel(2, 0, 0, {{0, {1, 0, 0, 0}}, {20, {h, 0, 0, -h}}}),
        channel(0, 12, 2, {{0, {1, 0, 0, 0}}, {10, {1, 2, 0, 0}}, {20, {1, 2, 0, 0}}}),
    };
}

// The walk's model, its morphs and helpers prepared and three clips made of it, as the model stage makes a scene's.
void BuildWalk(noktus::convert::GltfBuilder &gltf, const std::vector<noktus::convert::MotionChannel> &channels) {
    gltf.doc["nodes"] = Json::array({{{"name", "root"}, {"mesh", std::size_t{0}}, {"children", {1}}},
                                     {{"name", "arm"}, {"matrix", {0, 2, 0, 0, -1, 0, 0, 0, 0, 0, 1, 0, 0.5, 0, 0, 1}}, {"children", {2}}},
                                     {{"name", "hand"}, {"matrix", {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 1, 0, 0, 1}}}});
    gltf.doc["scenes"][0]["nodes"] = {0};
    gltf.doc["meshes"] = Json::array({{{"primitives", Json::array({{{"attributes", Json::object()}}})}, {"extras", Json::object()}}});
    const Json meshes = Json::array({{{"frame", 0},
                                      {"vertex_count", 3},
                                      {"streams", {{"positions", {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}}}}},
                                      {"primitives", Json::array({{{"source_vertices", {0, 1, 2}}}})}}});
    noktus::convert::PrepareMorphs(gltf, meshes, std::vector<noktus::convert::MorphMotion>{{"walk", channels}});
    noktus::convert::PrepareTransformNodes(gltf, {channels});
    for (const auto &[start, end] : {std::pair<std::uint64_t, std::uint64_t>{0, 20}, {5, 15}, {0, 10}}) {
        ASSERT_TRUE(noktus::convert::AnimationClip(gltf, std::format("walk_{}", start), channels, start, end, 0, true));
    }
}

// Each animation of `made` is the same clip as `written`'s of that number (from `from`): its name, channels' targets, and every key's time and value, word
// for word.
void ExpectSameClips(const noktus::convert::GltfDocument &made, const noktus::convert::GltfDocument &written, std::size_t from = 0,
                     std::optional<std::size_t> count = std::nullopt) {
    ASSERT_EQ(made.doc.at("animations").size(), count.value_or(written.doc.at("animations").size()));
    for (std::size_t a = 0; a < made.doc["animations"].size(); a++) {
        const Json &mine = made.doc["animations"][a];
        const Json &theirs = written.doc["animations"].at(from + a);
        EXPECT_EQ(mine.at("name"), theirs.at("name"));
        ASSERT_EQ(mine.at("channels").size(), theirs.at("channels").size()) << a;
        for (std::size_t c = 0; c < mine["channels"].size(); c++) {
            EXPECT_EQ(mine["channels"][c].at("target"), theirs["channels"][c].at("target")) << a << " " << c;
            const Json &ours = mine.at("samplers").at(mine["channels"][c].at("sampler").get<std::size_t>());
            const Json &written_sampler = theirs.at("samplers").at(theirs["channels"][c].at("sampler").get<std::size_t>());
            for (const char *part : {"input", "output"}) {
                const std::vector<float> x = Floats(made, ours.at(part).get<std::size_t>());
                const std::vector<float> y = Floats(written, written_sampler.at(part).get<std::size_t>());
                ASSERT_EQ(x.size(), y.size()) << a << " " << c << " " << part;
                EXPECT_EQ(std::memcmp(x.data(), y.data(), x.size() * sizeof(float)), 0) << a << " " << c << " " << part;
            }
        }
    }
}

// The model stage writes no clips (docs/STANDARD_MOTIONS.md): a clip it would have written leaves a stand-in and what it's made with, and
// export-model, making it again from those on the stage's finished nodes, makes the same clip: its channels, keys and values, every word.
TEST(ConvertModels, ClipsMadeAgainFromTheirStandInsAreTheSame) {
    using noktus::convert::GltfBuilder;
    using noktus::convert::GltfDocument;
    const std::vector<noktus::convert::MotionChannel> channels = WalkChannels("chara/test.chr/walk.mot");
    const auto build = [&](GltfBuilder &gltf) { BuildWalk(gltf, channels); };
    GltfBuilder written;
    build(written);
    const GltfDocument as_written = written.Finish();
    GltfBuilder        stage;
    stage.keep_clips = false;
    build(stage);
    EXPECT_FALSE(stage.rotation_nodes.empty() && stage.baked.empty()) << "the arm is neither baked again nor helped: the fixture tests less";
    const GltfDocument staged = stage.Finish();
    EXPECT_EQ(staged.doc.at("nodes"), as_written.doc.at("nodes")) << "the nodes are settled as the clips would settle them";
    EXPECT_EQ(staged.doc.at("meshes"), as_written.doc.at("meshes"));
    ASSERT_EQ(staged.doc.at("animations").size(), as_written.doc.at("animations").size());

    // Made again as export-model makes them, from the stand-ins and the clip state alone, on the finished nodes.
    GltfBuilder again;
    again.doc["nodes"] = staged.doc.at("nodes");
    again.SetClipState(staged.doc.at("extras").at("clip_state"), {{"chara/test.chr/walk.mot", channels.data()}});
    for (const Json &stand_in : staged.doc.at("animations")) {
        const Json &clip = stand_in.at("extras").at("clip");
        EXPECT_EQ(clip.at("motion"), "chara/test.chr/walk.mot");
        ASSERT_TRUE(noktus::convert::AnimationClip(again, stand_in.at("name").get<std::string>(), channels, clip.at("start").get<std::uint64_t>(),
                                                   clip.at("end").get<std::uint64_t>(), clip.at("node_offset").get<std::size_t>(), clip.at("morphs").get<bool>()));
    }
    ExpectSameClips(again.Finish(), as_written);
}

// A bundle of two models, their clips merged into it, and a motion placed on the second as motions of other packs are (its builder knowing
// the helpers alone, no morphs): each builder's clips made again from the merged stand-ins and state, with the motions' channels read anew
// (found by their sources, as export-model finds them), are the clips the stage would have written.
TEST(ConvertModels, MergedAndPlacedClipsAreMadeAgainTheSame) {
    using noktus::convert::GltfBuilder;
    using noktus::convert::GltfDocument;
    using noktus::convert::MotionChannel;
    const std::vector<MotionChannel> walk = WalkChannels("chara/a.chr/walk.mot");
    const std::vector<MotionChannel> run = WalkChannels("chara/b.chr/run.mot");
    const std::vector<MotionChannel> wave = WalkChannels("chara/c.chr/wave.mot");
    // The stage's way and the written way, side by side: the bundle, the placed clip's document, and where the second model's nodes start.
    struct Bundle {
        GltfDocument merged;
        GltfDocument placed;
        std::size_t  second = 0;
    };
    const auto bundle = [&](bool keep) {
        Bundle                             out{noktus::convert::EmptyGltf(), {}, 0};
        std::map<std::size_t, std::size_t> helpers; // the second model's, as its rig knows them
        for (const std::vector<MotionChannel> *channels : {&walk, &run}) {
            GltfBuilder model;
            model.keep_clips = keep;
            BuildWalk(model, *channels);
            const std::map<std::size_t, std::size_t> local = model.rotation_nodes;
            out.second = noktus::convert::MergeGltf(out.merged, model.Finish()).at("nodes");
            helpers.clear();
            for (const auto &[frame, helper] : local) {
                helpers[frame + out.second] = helper + out.second;
            }
        }
        noktus::convert::Externalize(out.merged, "bundle.gltf");
        GltfBuilder placed;
        placed.keep_clips = keep;
        placed.doc["nodes"] = out.merged.doc.at("nodes");
        placed.rotation_nodes = helpers;
        EXPECT_TRUE(noktus::convert::AnimationClip(placed, "b/wave", wave, 0, 20, out.second, false));
        out.placed = placed.Finish();
        return out;
    };
    const Bundle written = bundle(true);
    const Bundle staged = bundle(false);
    ASSERT_GT(staged.second, 0u);
    EXPECT_EQ(staged.merged.doc.at("nodes"), written.merged.doc.at("nodes"));
    const Json &stand_ins = staged.merged.doc.at("animations");
    ASSERT_EQ(stand_ins.size(), 6u);
    EXPECT_EQ(stand_ins[3]["extras"]["clip"]["node_offset"], staged.second) << "the second model's clips moved with its nodes";
    EXPECT_NE(stand_ins[0]["extras"]["clip"]["group"], stand_ins[3]["extras"]["clip"]["group"]) << "a builder a model";

    // Read anew, as export-model reads them: other vectors, found by their sources.
    const std::vector<MotionChannel> walk_read = walk, run_read = run, wave_read = wave;
    const std::map<std::string, const std::vector<MotionChannel> *> read = {
        {"chara/a.chr/walk.mot", &walk_read}, {"chara/b.chr/run.mot", &run_read}, {"chara/c.chr/wave.mot", &wave_read}};
    std::map<std::string, const void *> by_motion;
    for (const auto &[motion, channels] : read) {
        by_motion[motion] = channels->data();
    }
    const Json &state = staged.merged.doc.at("extras").at("clip_state");
    const auto  make = [&](const Json &clips, std::size_t first, std::size_t last) {
        GltfBuilder builder;
        builder.doc["nodes"] = staged.merged.doc.at("nodes");
        builder.SetClipState(state, by_motion);
        if (!clips[first]["extras"]["clip"]["morphs"].get<bool>()) {
            builder.baked.clear();
            builder.authored.clear();
            builder.reset_rotation_scale.clear();
            builder.morph_targets.clear();
            builder.morph_poses.clear();
        }
        for (std::size_t c = first; c < last; c++) {
            const Json &clip = clips[c]["extras"]["clip"];
            EXPECT_TRUE(noktus::convert::AnimationClip(builder, clips[c]["name"].get<std::string>(), *read.at(clip["motion"].get<std::string>()),
                                                       clip["start"].get<std::uint64_t>(), clip["end"].get<std::uint64_t>(),
                                                       clip["node_offset"].get<std::size_t>(), clip["morphs"].get<bool>()));
        }
        return builder.Finish();
    };
    ExpectSameClips(make(stand_ins, 0, 3), written.merged, 0, 3);
    ExpectSameClips(make(stand_ins, 3, 6), written.merged, 3, 3);
    ExpectSameClips(make(staged.placed.doc.at("animations"), 0, 1), written.placed);
}

} // namespace
