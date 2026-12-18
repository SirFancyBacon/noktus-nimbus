// MotionProc (port/src/game/gameutil.cpp) reads only the keys inside its list: a jump's guess at its key, the frame number
// less one, is taken where it lies inside the list as retail took it, and searched for where it lies past the end; a step
// past the last key leaves the frame as retail's check did. Each list here has a decoy key past its end that a read past the
// list would find.

#include <gtest/gtest.h>

#include <array>

#include "framevu1.hpp"
#include "gameutil.hpp"

namespace dc::test {

using namespace dc::game;

namespace {

constexpr float kUnposed = -7.0f;

struct Motion {
    std::array<Mot_Key, 8> keys{};
    Mot_List               list{};
    CFrameVu1              frame;
    MOTION_STATE           state{};

    // Keys at these frames, each moving the frame to x, the list holding the first `count` of them.
    Motion(std::initializer_list<std::pair<u32, float>> at, u32 count) {
        int i = 0;
        for (const auto &[key_frame, x] : at) {
            keys[i].frame = key_frame;
            keys[i].value[0] = x;
            keys[i].value[3] = 1.0f;
            ++i;
        }
        list.type = MOTION_KEY_TRANSLATION;
        list.key_count = count;
        list.keys = keys.data();
        frame.Initialize();
        frame.local[3][0] = kUnposed;
    }

    float Run(u32 at, u32 next_frame, float blend) {
        state.frame = at;
        state.time = static_cast<float>(at);
        state.next_frame = next_frame;
        state.blend = blend;
        MotionProc(&frame, &state, &list);
        return frame.local[3][0];
    }
};

} // namespace

TEST(MotionProc, AJumpPastTheListSearchesForItsKey) {
    // Three keys; the decoy at index 4, where frame 5's guess (5 - 1) would read, claims frame 5.
    Motion motion({{0, 0.0f}, {10, 10.0f}, {20, 20.0f}, {99, 1000.0f}, {5, 1000.0f}}, 3);
    // From frame 15 (key 1, x 10) back to frame 5, whose key is the first (x 0), half blended.
    EXPECT_FLOAT_EQ(motion.Run(15, 5, 0.5f), 5.0f);
}

TEST(MotionProc, AJumpInsideTheListKeepsRetailsGuess) {
    // Two keys at frame 2: the guess for frame 2 is index 1 (x 2), where a search would find the last of them (x 30).
    Motion motion({{1, 1.0f}, {2, 2.0f}, {2, 30.0f}, {3, 3.0f}}, 4);
    EXPECT_FLOAT_EQ(motion.Run(3, 2, 0.5f), 2.5f);
}

TEST(MotionProc, AJumpToFrameNoughtSearches) {
    // Frame 0's guess would be index -1.
    Motion motion({{0, 4.0f}, {10, 10.0f}}, 2);
    EXPECT_FLOAT_EQ(motion.Run(10, 0, 1.0f), 4.0f);
}

TEST(MotionProc, AStepPastTheLastKeyLeavesTheFrame) {
    Motion motion({{0, 0.0f}, {10, 10.0f}, {11, 1000.0f}}, 2);
    EXPECT_FLOAT_EQ(motion.Run(10, 11, 0.5f), kUnposed);
}

TEST(MotionProc, AStepBetweenKeysBlendsByTime) {
    Motion motion({{0, 0.0f}, {10, 10.0f}, {11, 1000.0f}}, 2);
    motion.state.time = 2.5f;
    motion.state.frame = 2;
    motion.state.next_frame = 3;
    MotionProc(&motion.frame, &motion.state, &motion.list);
    EXPECT_FLOAT_EQ(motion.frame.local[3][0], 2.5f);
}

} // namespace dc::test
