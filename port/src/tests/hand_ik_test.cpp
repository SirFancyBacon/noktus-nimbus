#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "character.hpp"
#include "data/pack_models.hpp"
#include "framevu1.hpp"
#include "game/frame.hpp"
#include "game/hand_ik.hpp"
#include "game/model_markers.hpp"
#include "platform/config.hpp"
#include "platform/paths.hpp"
#include "platform_fixture.hpp"

namespace dc::test {

using namespace dc::game::hand_ik;
namespace rig = dc::game::rig;

namespace {

// A model of named parts, each placed where it is in the world (the root at the origin, unturned).
struct Parts {
    std::array<dc::game::CFrame, 24> frames;
    int                              used = 0;

    dc::game::CFrame &Part(const char *name, dc::game::CFrame *parent, Vec3 at) {
        dc::game::CFrame &frame = frames.at(used++);
        frame.Initialize();
        std::strcpy(frame.name, name);
        if (parent != nullptr) {
            frame.SetParent(parent);
            sceVu0FMATRIX world;
            parent->GetLWMatrix(world);
            at = {at[0] - world[3][0], at[1] - world[3][1], at[2] - world[3][2]};
        }
        frame.local[3][0] = at[0];
        frame.local[3][1] = at[1];
        frame.local[3][2] = at[2];
        return frame;
    }
};

Vec3 At(dc::game::CFrame &frame) {
    sceVu0FMATRIX world;
    frame.GetLWMatrix(world);
    return {world[3][0], world[3][1], world[3][2]};
}

// Toan's left arm as his rig has it: Softimage chains, each with its chain and effector frames where its joint is, and the hand's frame
// hung from the wrist's joint (at the model's origin, as his l_hand's rest has it).
struct ChainArm : Parts {
    dc::game::CFrame *shoulder = nullptr;
    dc::game::CFrame *elbow = nullptr;
    dc::game::CFrame *wrist = nullptr;

    ChainArm() {
        dc::game::CFrame &root = Part("ctr", nullptr, {0.0f, 0.0f, 0.0f});
        dc::game::CFrame &collar = Part("jnt8_1", &root, {0.2f, 13.2f, 0.0f});
        dc::game::CFrame &collar_end = Part("eff8", &collar, {1.1f, 13.0f, 0.0f});
        dc::game::CFrame &chain = Part("chn9", &collar_end, {1.1f, 13.0f, 0.0f});
        shoulder = &Part("jnt9_1", &chain, {1.1f, 13.0f, 0.0f});
        elbow = &Part("jnt9_2", shoulder, {3.3f, 13.0f, -0.1f});
        dc::game::CFrame &arm_end = Part("eff9", elbow, {5.8f, 13.0f, 0.0f});
        dc::game::CFrame &hand_chain = Part("chn10", &arm_end, {5.8f, 13.0f, 0.0f});
        wrist = &Part("jnt10_1", &hand_chain, {5.8f, 13.0f, 0.0f});
        Part("l_hand", wrist, {0.0f, 0.0f, 0.0f});
    }
};

// A villager's right arm, named: the shoulder blade, the upper arm, the forearm and the hand, the hand its wrist.
struct NamedArm : Parts {
    dc::game::CFrame *shoulder = nullptr;
    dc::game::CFrame *elbow = nullptr;
    dc::game::CFrame *wrist = nullptr;

    NamedArm() {
        dc::game::CFrame &root = Part("null5", nullptr, {0.0f, 0.0f, 0.0f});
        dc::game::CFrame &spine = Part("spine", &root, {0.0f, 9.0f, 0.0f});
        dc::game::CFrame &blade = Part("r_sdr", &spine, {-0.3f, 10.5f, 0.0f});
        shoulder = &Part("r_arm_1", &blade, {-1.0f, 10.5f, 0.0f});
        elbow = &Part("r_farm", shoulder, {-1.2f, 8.5f, 0.6f});
        wrist = &Part("r_hand_1", elbow, {-1.4f, 9.0f, 2.4f});
    }
};

struct EnhancedScope {
    std::filesystem::path root =
        std::filesystem::temp_directory_path() / ("chronicle-hand-ik-test-" + std::to_string(dc::test::ProcessId()));

    EnhancedScope() {
        PathsSetSaveRoot(root);
        dc::platform::Config config;
        config.enhanced_cloth = true;
        EXPECT_TRUE(dc::platform::ConfigChange(config));
    }

    ~EnhancedScope() {
        dc::platform::ConfigChange(dc::platform::Config{});
        std::error_code error;
        std::filesystem::remove_all(root, error);
    }
};

dc::data::pack_models::Matrix Translation(float x, float y, float z) {
    dc::data::pack_models::Matrix m{};
    m[0] = m[5] = m[10] = m[15] = 1.0f;
    m[12] = x;
    m[13] = y;
    m[14] = z;
    return m;
}

} // namespace

// Toan's arm: the shoulder, the elbow and the wrist are the joints where it bends, the chain and effector frames standing with them skipped,
// the hand's frame (wherever it stands) hung from the wrist.
TEST(HandIk, AChainsArmIsFoundByItsHand) {
    ChainArm            arm;
    std::array<Arm, 2>  arms{};
    std::array<bool, 2> found = FindArms(&arm.frames[0], arms);
    EXPECT_TRUE(found[0]);
    EXPECT_FALSE(found[1]);
    EXPECT_EQ(arms[0].shoulder, arm.shoulder);
    EXPECT_EQ(arms[0].elbow, arm.elbow);
    EXPECT_EQ(arms[0].wrist, arm.wrist);
}

// A villager's named arm: its hand (with a _N after) is its wrist.
TEST(HandIk, ANamedArmIsFoundByItsHand) {
    NamedArm            arm;
    std::array<Arm, 2>  arms{};
    std::array<bool, 2> found = FindArms(&arm.frames[0], arms);
    EXPECT_FALSE(found[0]);
    EXPECT_TRUE(found[1]);
    EXPECT_EQ(arms[1].shoulder, arm.shoulder);
    EXPECT_EQ(arms[1].elbow, arm.elbow);
    EXPECT_EQ(arms[1].wrist, arm.wrist);
}

// Two hands hung straight off the spine: neither is an arm (the spine and the root aren't an elbow and a shoulder).
TEST(HandIk, HandsOffTheSpineAreNoArms) {
    Parts             rig;
    dc::game::CFrame &root = rig.Part("null5", nullptr, {0.0f, 0.0f, 0.0f});
    dc::game::CFrame &spine = rig.Part("spine", &root, {0.0f, 6.0f, 0.0f});
    rig.Part("l_hand", &spine, {2.0f, 7.0f, 0.0f});
    rig.Part("r_hand", &spine, {-2.0f, 7.0f, 0.0f});
    std::array<Arm, 2>  arms{};
    std::array<bool, 2> found = FindArms(&root, arms);
    EXPECT_FALSE(found[0]);
    EXPECT_FALSE(found[1]);
}

// The markers of a model as drawn: placed by the game's frame they hang under, found by its name (its "__" codes and case aside); a part
// placed again (its frames copied) has them where the copy stands; an empty frame noted over an old model has none.
TEST(HandIk, AModelsMarkersAreFoundOnItAndItsCopies) {
    auto model = std::make_shared<dc::data::pack_models::Model>();
    model->nodes.push_back({.name = "H01", .parent = -1, .local = Translation(0.0f, 0.0f, 0.0f), .frame = 0});
    model->nodes.push_back({.name = "door_handle", .parent = 0, .local = Translation(1.0f, 2.0f, 3.0f), .frame = std::nullopt});
    std::array<dc::game::CFrameVu1, 2> house;
    std::array<dc::game::CFrameVu1, 2> copy;
    for (auto *frames : {&house, &copy}) {
        for (dc::game::CFrameVu1 &frame : *frames) {
            frame.Initialize();
        }
        std::strcpy((*frames)[0].name, "root");
        std::strcpy((*frames)[1].name, "h01__N");
        (*frames)[1].SetParent(&(*frames)[0]);
    }
    house[0].local[3][0] = 10.0f;
    copy[0].local[3][0] = 50.0f;
    dc::game::model_markers::Note(&house[0], model);
    dc::game::model_markers::NoteCopy(&copy[0], &house[0]);
    const std::vector<Vec3> at_house = dc::game::model_markers::Places(&house[0], "door_handle");
    const std::vector<Vec3> at_copy = dc::game::model_markers::Places(&copy[0], "door_handle");
    // Forgotten before anything is checked, so no frame on this stack stays noted past the test.
    dc::game::model_markers::Note(&house[0], nullptr);
    dc::game::model_markers::Note(&copy[0], nullptr);
    EXPECT_TRUE(dc::game::model_markers::Places(&house[0], "door_handle").empty());
    ASSERT_EQ(at_house.size(), 1u);
    ASSERT_EQ(at_copy.size(), 1u);
    EXPECT_FLOAT_EQ(at_house[0][0], 11.0f);
    EXPECT_FLOAT_EQ(at_copy[0][0], 51.0f);
    EXPECT_FLOAT_EQ(at_copy[0][2], 3.0f);
}

// A hand reaches for a handle within its arm's length, fully from a little over half of it, and eases between.
TEST(HandIk, AHandReachesForAHandleWithinItsArm) {
    EXPECT_FLOAT_EQ(ReachShare(6.0f, 5.0f), 0.0f);
    EXPECT_FLOAT_EQ(ReachShare(2.5f, 5.0f), 1.0f);
    const float half = ReachShare(4.0f, 5.0f);
    EXPECT_GT(half, 0.0f);
    EXPECT_LT(half, 1.0f);
    EXPECT_GT(ReachShare(3.5f, 5.0f), half);
    EXPECT_FLOAT_EQ(ReachShare(1.0f, 0.0f), 0.0f);
}

// Stood for a door: moved across the ground so the motion's grip rests at the nearest handle, its height left to the reach; a handle a
// long way off is another door's.
TEST(HandIk, ACharacterIsStoodAtTheDoorsHandle) {
    const DoorGrip grip = {.arm = 1, .ahead = 0.5f, .across = 2.0f, .up = 11.0f};
    // Facing +z, the grip rests at (-2, 0.5) across the ground (across is (-cos, sin) of the turn).
    const Vec3 shift = DoorShift(grip, {
                                           0.0f, 10.0f, 0.0f
    },
                                 0.0f, {{-3.0f, 19.0f, 1.0f}, {-6.5f, 19.0f, 1.0f}});
    EXPECT_NEAR(shift[0], -1.0f, 1e-4f);
    EXPECT_NEAR(shift[1], 0.0f, 1e-4f);
    EXPECT_NEAR(shift[2], 0.5f, 1e-4f);
    const Vec3 none = DoorShift(grip, {
                                          0.0f, 10.0f, 0.0f
    },
                                0.0f, {{-12.0f, 19.0f, 1.0f}});
    EXPECT_FLOAT_EQ(none[0], 0.0f);
    EXPECT_FLOAT_EQ(none[2], 0.0f);
}

// Markers are the empty nodes of their name (or with `.N` or `_N` after it) under a frame of the game's model, placed by that frame and the nodes'
// own matrices down to them; one under no such frame stands nowhere.
TEST(HandIk, MarkersArePlacedByTheirFrame) {
    dc::data::pack_models::Model model;
    model.nodes.push_back({.name = "h01", .parent = -1, .local = Translation(5.0f, 0.0f, 0.0f), .frame = 0});
    model.nodes.push_back({.name = "door_handle", .parent = 0, .local = Translation(1.0f, 2.0f, 3.0f), .frame = std::nullopt});
    model.nodes.push_back({.name = "leaf", .parent = 0, .local = Translation(0.0f, 1.0f, 0.0f), .frame = std::nullopt});
    model.nodes.push_back({.name = "door_handle.001", .parent = 2, .local = Translation(0.0f, 0.0f, 1.0f), .frame = std::nullopt});
    model.nodes.push_back({.name = "door_handle", .parent = -1, .local = Translation(9.0f, 9.0f, 9.0f), .frame = std::nullopt});
    model.nodes.push_back({.name = "window", .parent = 0, .local = Translation(1.0f, 1.0f, 1.0f), .frame = std::nullopt});
    model.nodes.push_back({.name = "door_handlebar", .parent = 0, .local = Translation(2.0f, 2.0f, 2.0f), .frame = std::nullopt});
    model.nodes.push_back({.name = "door_handle", .parent = 0, .local = Translation(3.0f, 3.0f, 3.0f), .frame = std::nullopt});
    model.meshes.emplace_back();
    model.meshes.back().node = model.nodes.size() - 1; // a mesh named so is no marker
    const std::vector<Vec3> places = dc::game::model_markers::PlacesIn(model, "door_handle", [](const dc::data::pack_models::Node &frame, std::array<float, 16> &world) {
        if (frame.frame != 0u) {
            return false;
        }
        world = Translation(10.0f, 0.0f, 0.0f); // the game's frame where it stands now, not the node's rest
        return true;
    });
    ASSERT_EQ(places.size(), 2u);
    EXPECT_FLOAT_EQ(places[0][0], 11.0f);
    EXPECT_FLOAT_EQ(places[0][1], 2.0f);
    EXPECT_FLOAT_EQ(places[0][2], 3.0f);
    EXPECT_FLOAT_EQ(places[1][0], 10.0f);
    EXPECT_FLOAT_EQ(places[1][1], 1.0f);
    EXPECT_FLOAT_EQ(places[1][2], 1.0f);
}

// A reach: the hand's grip comes onto the handle, the bones keeping their lengths; let go, the arm eases back to the motion's pose.
TEST(HandIk, AHandIsPutOnTheHandleAndLetGo) {
    EnhancedScope        enhanced;
    NamedArm             arm;
    dc::game::CCharacter villager;
    villager.frame = &arm.frames[0];
    villager.SetPosition(0.0f, 0.0f, 0.0f);
    villager.SetRotation(0.0f, 0.0f, 0.0f);
    const Vec3  shoulder = At(*arm.shoulder);
    const Vec3  elbow = At(*arm.elbow);
    const Vec3  wrist = At(*arm.wrist);
    const float upper = rig::Distance(shoulder, elbow);
    const float forearm = rig::Distance(elbow, wrist);
    const auto  grip = [&] {
        const Vec3 e = At(*arm.elbow);
        const Vec3 w = At(*arm.wrist);
        return rig::Add(w, rig::Scale(rig::Sub(w, e), 0.3f));
    };
    const Vec3 rest_grip = grip();
    const Vec3 handle = {rest_grip[0] + 0.4f, rest_grip[1] - 1.2f, rest_grip[2] + 0.3f};
    Reach(&villager, {handle}, 1);
    for (int tick = 0; tick < 40; ++tick) {
        const ScopedPose posing(&villager, villager.frame, false);
        Apply(villager.frame);
    }
    EXPECT_LT(rig::Distance(grip(), handle), 0.05f);
    EXPECT_NEAR(rig::Distance(At(*arm.shoulder), At(*arm.elbow)), upper, 1e-3f);
    EXPECT_NEAR(rig::Distance(At(*arm.elbow), At(*arm.wrist)), forearm, 1e-3f);
    StopReaching(&villager);
    for (int tick = 0; tick < 40; ++tick) {
        const ScopedPose posing(&villager, villager.frame, false);
        Apply(villager.frame);
    }
    // The motion here never poses it again, so what's left is the pose the reach found it in, as the joints were put back.
    {
        const ScopedPose posing(&villager, villager.frame, false);
    }
    EXPECT_LT(rig::Distance(grip(), rest_grip), 0.01f);
    Forget(&villager);
    villager.frame = nullptr;
}

} // namespace dc::test
