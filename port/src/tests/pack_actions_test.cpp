#include <SDL3/SDL.h>
#include <gtest/gtest.h>

#include <map>
#include <string>
#include <vector>

#include "input/pack_actions.hpp"
#include "platform/input.hpp"

namespace dc::test {

namespace {

namespace actions = input::pack_actions;

// Holds the keys given through the input script, as the harness does, and lets go of them after.
struct Holding {
    explicit Holding(std::vector<int> keys) { InputSetScriptedDevices({.keys = std::move(keys)}); }

    ~Holding() { InputSetScriptedDevices({}); }
};

struct Forget {
    Forget() { actions::Clear(); }

    ~Forget() {
        InputSetScriptedDevices({});
        actions::Clear();
    }
};

std::vector<actions::Source> Keys(std::initializer_list<const char *> names) {
    std::vector<actions::Source> sources;
    for (const char *name : names) {
        sources.push_back(*actions::Parse(name));
    }
    return sources;
}

TEST(PackActions, NamesAreReadAsTheBindingsPageWritesThem) {
    EXPECT_EQ(actions::NameOf(*actions::Parse("left shift")), "Left Shift");
    EXPECT_EQ(actions::NameOf(*actions::Parse("f6")), "F6");
    EXPECT_EQ(actions::NameOf(*actions::Parse("mouse4")), "Mouse4");
    EXPECT_EQ(actions::NameOf(*actions::Parse("GAMEPAD:A")), "Gamepad:a");
    EXPECT_EQ(actions::NameOf(*actions::Parse("Gamepad:lefttrigger")), "Gamepad:lefttrigger");
    EXPECT_FALSE(actions::Parse("Escape")) << "the game's, to go back";
    EXPECT_FALSE(actions::Parse("Mouse6"));
    EXPECT_FALSE(actions::Parse("Gamepad:jump"));
    EXPECT_FALSE(actions::Parse("NoSuchKey"));
    EXPECT_EQ(actions::GameActionOn(*actions::Parse("E")), "square") << "the game's defaults";
    EXPECT_EQ(actions::GameActionOn(*actions::Parse("F3")), "fps_toggle");
    EXPECT_EQ(actions::GameActionOn(*actions::Parse("F6")), "");
}

TEST(PackActions, APressCountsOnceAndOnlyInFreePlay) {
    const Forget forget;
    const int    f6 = InputScancodeFromName("F6");
    actions::Bind("t:map", "t", "Map", std::string(actions::kDefaultContext), Keys({"F6"}));
    {
        const Holding held({f6});
        actions::Tick(true);
        EXPECT_TRUE(actions::Find("t:map")->held);
        EXPECT_TRUE(actions::Consume("t:map"));
        EXPECT_FALSE(actions::Consume("t:map")) << "once a press";
        actions::Tick(true);
        EXPECT_FALSE(actions::Consume("t:map")) << "held is no new press";
    }
    actions::Tick(true);
    EXPECT_FALSE(actions::Find("t:map")->held);
    {
        // Pressed in a menu: thrown away, not kept for after it.
        const Holding held({f6});
        actions::Tick(false);
        EXPECT_FALSE(actions::Find("t:map")->held);
        actions::Tick(true);
        EXPECT_FALSE(actions::Consume("t:map")) << "still held as the menu closes: no press";
        EXPECT_TRUE(actions::Find("t:map")->held);
    }
}

TEST(PackActions, BindingAgainAsItWasKeepsAPressNotYetTaken) {
    const Forget forget;
    const int    f6 = InputScancodeFromName("F6");
    actions::Bind("t:map", "t", "Map", std::string(actions::kDefaultContext), Keys({"F6"}));
    {
        const Holding held({f6});
        actions::Tick(true);
    }
    const auto generation = actions::Generation();
    EXPECT_EQ(actions::Bind("t:map", "t", "Map", std::string(actions::kDefaultContext), Keys({"F6"})), actions::Bound::Replaced);
    EXPECT_EQ(actions::Generation(), generation) << "nothing for the Mods page to make again";
    EXPECT_TRUE(actions::Consume("t:map")) << "the press made before is still there";
    actions::Bind("t:map", "t", "Open Map", std::string(actions::kDefaultContext), Keys({"F6"}));
    EXPECT_NE(actions::Generation(), generation) << "its label changed";
    EXPECT_EQ(actions::Find("t:map")->label, "Open Map");
}

TEST(PackActions, OnlyTheActiveContextsActionsCount) {
    const Forget forget;
    const int    f6 = InputScancodeFromName("F6");
    const int    f7 = InputScancodeFromName("F7");
    actions::Bind("t:map", "t", "Map", std::string(actions::kDefaultContext), Keys({"F6"}));
    actions::Bind("t:pick", "t", "Pick", "t:menu", Keys({"F7"}));
    std::string token;
    ASSERT_EQ(actions::Push("t:menu", "t", token), actions::Pushed::Pushed);
    EXPECT_EQ(actions::ActiveContext(), "t:menu");
    {
        const Holding held({f6, f7});
        actions::Tick(true);
    }
    EXPECT_FALSE(actions::Consume("t:map")) << "default isn't active";
    EXPECT_TRUE(actions::Consume("t:pick"));
    EXPECT_EQ(actions::Pop(token, "u"), "") << "another pack's token";
    EXPECT_EQ(actions::Pop(token, "t"), "t:menu");
    EXPECT_EQ(actions::ActiveContext(), actions::kDefaultContext);
    for (int i = 0; i < 16; i++) {
        ASSERT_EQ(actions::Push("t:c", "t", token), actions::Pushed::Pushed);
    }
    EXPECT_EQ(actions::Push("t:c", "t", token), actions::Pushed::PackFull);
}

TEST(PackActions, ThePlayersKeysWinOverThePacksAndMayBeTheGames) {
    const Forget forget;
    actions::SetPlayerBindings({
        {"t:map", {"F7"}}
    });
    actions::Bind("t:map", "t", "Map", std::string(actions::kDefaultContext), Keys({"F6"}));
    const actions::Action *map = actions::Find("t:map");
    ASSERT_NE(map, nullptr);
    EXPECT_TRUE(map->player);
    EXPECT_EQ(actions::Label(*map), "F7");
    EXPECT_FALSE(actions::Shared(*map));
    actions::SetPlayerBindings({
        {"t:map", {"E"}}
    });
    EXPECT_EQ(actions::Label(*map), "E");
    EXPECT_TRUE(actions::Shared(*map)) << "the player chose the game's square";
    actions::SetPlayerBindings({
        {"t:map", {"NoSuchKey"}}
    });
    EXPECT_FALSE(map->player) << "a choice that doesn't read: the pack's own";
    EXPECT_EQ(actions::Label(*map), "F6");

    const auto  generation = actions::Generation();
    std::string token;
    actions::Push("t:menu", "t", token);
    actions::RemovePack("t");
    EXPECT_TRUE(actions::Actions().empty());
    EXPECT_TRUE(actions::Stack().empty());
    EXPECT_NE(actions::Generation(), generation) << "the Mods page is made again";
}

} // namespace

} // namespace dc::test
