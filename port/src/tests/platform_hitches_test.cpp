#include <gtest/gtest.h>

#include <optional>
#include <string>

#include "platform/hitches.hpp"

namespace dc::test {

using namespace dc::platform;

namespace {

TickWork Took(double work, double handing = 0.0) {
    TickWork tick;
    tick.work = work;
    tick.handing = handing;
    return tick;
}

} // namespace

TEST(PlatformHitches, TicksInTimeSayNothing) {
    HitchLog log(1.0 / 60.0);
    EXPECT_FALSE(log.Note(Took(0.010, 0.002), 1).has_value());
    EXPECT_FALSE(log.Note(Took(0.016), 2).has_value());
    EXPECT_FALSE(log.Flush().has_value());
}

TEST(PlatformHitches, ALongTickIsToldWhenTheNextIsInTime) {
    HitchLog log(1.0 / 60.0);
    TickWork slow = Took(0.030, 0.004);
    slow.loads[static_cast<unsigned>(load_profile::Kind::Read)] = 0.012;
    slow.loads[static_cast<unsigned>(load_profile::Kind::Texture)] = 0.008;
    EXPECT_FALSE(log.Note(slow, 100).has_value());
    const std::optional<std::string> line = log.Note(Took(0.005), 101);
    ASSERT_TRUE(line.has_value());
    EXPECT_EQ(*line, "hitch: frame 100, a tick of 16.7 ms took the game 30.0 ms (and handing it over 4.0); of it textures 8.0, reads 12.0");
    EXPECT_FALSE(log.Note(Took(0.005), 102).has_value());
}

TEST(PlatformHitches, HandingOverIsntCounted) {
    HitchLog log(1.0 / 60.0);
    EXPECT_FALSE(log.Note(Took(0.010, 0.050), 7).has_value());
    EXPECT_FALSE(log.Flush().has_value());
}

TEST(PlatformHitches, ARunOfLongTicksIsToldAsOne) {
    HitchLog log(1.0 / 60.0);
    EXPECT_FALSE(log.Note(Took(0.020), 10).has_value());
    EXPECT_FALSE(log.Note(Took(0.050), 11).has_value());
    EXPECT_FALSE(log.Note(Took(0.030), 12).has_value());
    const std::optional<std::string> line = log.Flush();
    ASSERT_TRUE(line.has_value());
    EXPECT_EQ(*line, "hitch: frames 10 to 12, 3 ticks of 16.7 ms in a row took the game 100.0 ms, the longest 50.0 ms (and handing them over 0.0)");
    EXPECT_FALSE(log.Flush().has_value());
}

TEST(PlatformHitches, FileReadsSayHowManyFiles) {
    HitchLog log(1.0 / 60.0);
    TickWork slow = Took(0.040);
    slow.loads[static_cast<unsigned>(load_profile::Kind::Files)] = 0.025;
    slow.files = 37;
    EXPECT_FALSE(log.Note(slow, 5).has_value());
    const std::optional<std::string> line = log.Flush();
    ASSERT_TRUE(line.has_value());
    EXPECT_NE(line->find("file reads 25.0 (37 files)"), std::string::npos) << *line;
}

// Packs' scripts are named with their time, summed over the run, each pack in the order its scripts first ran.
TEST(PlatformHitches, ScriptsSayEachPacksTime) {
    HitchLog log(1.0 / 60.0);
    TickWork first = Took(0.030);
    first.loads[static_cast<unsigned>(load_profile::Kind::Read)] = 0.002;
    first.scripts = {
        {"slow_pack",  0.012},
        {"quick_pack", 0.001}
    };
    TickWork second = Took(0.020);
    second.scripts = {
        {"quick_pack", 0.001},
        {"slow_pack",  0.004}
    };
    EXPECT_FALSE(log.Note(first, 1).has_value());
    EXPECT_FALSE(log.Note(second, 2).has_value());
    const std::optional<std::string> line = log.Flush();
    ASSERT_TRUE(line.has_value());
    EXPECT_TRUE(line->ends_with("; of it reads 2.0, scripts 18.0 (slow_pack 16.0, quick_pack 2.0)")) << *line;

    TickWork alone = Took(0.020);
    alone.scripts = {
        {"slow_pack", 0.015}
    };
    EXPECT_FALSE(log.Note(alone, 3).has_value());
    EXPECT_TRUE(log.Flush()->ends_with("(and handing it over 0.0); of it scripts 15.0 (slow_pack 15.0)"));
}

TEST(PlatformHitches, TheTickLengthFollowsTheTickRate) {
    HitchLog log(1.0 / 60.0);
    log.SetTickLength(1.0 / 30.0);
    EXPECT_FALSE(log.Note(Took(0.025), 1).has_value());
    EXPECT_FALSE(log.Flush().has_value());
}

// The boot logos hold one tick of the game's for 13.6 s while the loading screen shows them: not a hitch, but a long tick waiting on it still says how
// long it waited.
TEST(PlatformHitches, WaitingOnTheLoadingScreenIsntCounted) {
    HitchLog log(1.0 / 60.0);
    TickWork logos = Took(13.6334);
    logos.waiting = 13.6230;
    EXPECT_FALSE(log.Note(logos, 160).has_value());
    EXPECT_FALSE(log.Flush().has_value());
    TickWork town = Took(0.5);
    town.waiting = 0.3;
    EXPECT_FALSE(log.Note(town, 2002).has_value());
    const std::optional<std::string> line = log.Flush();
    ASSERT_TRUE(line.has_value());
    EXPECT_EQ(*line, "hitch: frame 2002, a tick of 16.7 ms took the game 200.0 ms (and handing it over 0.0, waiting on the loading screen 300.0)");
}

} // namespace dc::test
