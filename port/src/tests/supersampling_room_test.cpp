#include <gtest/gtest.h>

#include "render/supersampling.hpp"

namespace {

using dc::render::GpuRoom;
using dc::render::MostSupersamplingFor;

constexpr std::uint64_t kMiB = 1024ull * 1024ull;

// The laptop that ran out: a 4 GB T1200 at 3840x2400, the desktop holding some of it.
TEST(SupersamplingRoom, AFourGigabyteGpuAt4KDrawsWithoutSupersampling) {
    EXPECT_EQ(MostSupersamplingFor({.heap = 4096 * kMiB, .budget = 3300 * kMiB}, 3840, 2400, dc::render::FramesKept::None), 1);
}

TEST(SupersamplingRoom, AnEightGigabyteGpuAt4KTakesTwoNotFour) {
    EXPECT_EQ(MostSupersamplingFor({.heap = 8192 * kMiB, .budget = 6700 * kMiB}, 3840, 2400, dc::render::FramesKept::None), 2);
}

TEST(SupersamplingRoom, ALargeGpuTakesFour) {
    EXPECT_EQ(MostSupersamplingFor({.heap = 24576 * kMiB, .budget = 22000 * kMiB}, 3840, 2160, dc::render::FramesKept::Taa), 4);
}

TEST(SupersamplingRoom, ASmallerWindowLeavesRoomForMore) {
    const GpuRoom room = {.heap = 4096 * kMiB, .budget = 3300 * kMiB};
    EXPECT_GT(MostSupersamplingFor(room, 1920, 1080, dc::render::FramesKept::None), MostSupersamplingFor(room, 3840, 2400, dc::render::FramesKept::None));
}

TEST(SupersamplingRoom, WithoutABudgetLessOfTheMemoryIsCountedOn) {
    // 2x at 4K is counted at about 3.4 GB. A 4.7 GB GPU that allows 4.5 GB has room (90% of it, 4 GB); with no budget known, 70% of 4.7 GB, 3.3 GB, is counted on.
    EXPECT_EQ(MostSupersamplingFor({.heap = 4800 * kMiB, .budget = 0}, 3840, 2400, dc::render::FramesKept::None), 1);
    EXPECT_EQ(MostSupersamplingFor({.heap = 4800 * kMiB, .budget = 4600 * kMiB}, 3840, 2400, dc::render::FramesKept::None), 2);
}

TEST(SupersamplingRoom, NothingKnownLimitsNothing) {
    EXPECT_EQ(MostSupersamplingFor({}, 3840, 2400, dc::render::FramesKept::None), 4);
    EXPECT_EQ(MostSupersamplingFor({.heap = 8192 * kMiB, .budget = 6700 * kMiB}, 0, 0, dc::render::FramesKept::None), 4);
}

TEST(SupersamplingRoom, OffIsOfferedHoweverLittleRoomThereIs) {
    EXPECT_EQ(MostSupersamplingFor({.heap = 256 * kMiB, .budget = 200 * kMiB}, 7680, 4320, dc::render::FramesKept::Taa), 1);
}

} // namespace

// FSR keeps more than TAA: never more samples, and fewer where it's close.
TEST(SupersamplingRoom, FsrKeepsMoreThanTaa) {
    constexpr std::uint64_t kMiB = 1024ull * 1024ull;
    for (const std::uint64_t budget : {3000ull, 6000ull, 9000ull, 14000ull, 22000ull}) {
        const dc::render::GpuRoom room = {.heap = budget * kMiB, .budget = budget * kMiB};
        EXPECT_LE(MostSupersamplingFor(room, 3840, 2160, dc::render::FramesKept::Fsr), MostSupersamplingFor(room, 3840, 2160, dc::render::FramesKept::Taa));
    }
    EXPECT_LT(MostSupersamplingFor({.heap = 8800 * kMiB, .budget = 8800 * kMiB}, 3840, 2160, dc::render::FramesKept::Fsr),
              MostSupersamplingFor({.heap = 8800 * kMiB, .budget = 8800 * kMiB}, 3840, 2160, dc::render::FramesKept::Taa));
}
