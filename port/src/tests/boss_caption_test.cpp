// The bosses' name captions (ui/boss_caption.hpp): the card a boss's event shows, lettered on the UI framework from its shipped scene
// (game:boss_caption) in the bosses' name font, in place of the disc's picture.

#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

#include "gfx_fixture.hpp"
#include "localize/localize.hpp"
#include "mainselect.hpp"
#include "text/caption_text.hpp"
#include "text/captionfont.hpp"
#include "ui/boss_caption.hpp"
#include "ui/node/scene_document.hpp"

namespace dc::test {

namespace {

std::filesystem::path Repo() {
    return std::filesystem::path(__FILE__).parent_path().parent_path().parent_path().parent_path();
}

void ReadShippedCaption() {
    std::ifstream file(Repo() / "port/gameplay/ui/scenes/game.boss_caption.json");
    ui::node::ParseSceneDocument(std::string(std::istreambuf_iterator<char>(file), {}));
}

// The rows of the card (its 128 rows from y) that hold lettering, and the columns it reaches.
struct Ink {
    int top = 1000;
    int bottom = -1;
    int left = 1000;
    int right = -1;
};
Ink InkIn(const GfxFixture &fixture, int x0, int y0, int x1, int y1) {
    Ink ink;
    for (int y = y0; y < y1; y++) {
        for (int x = x0; x < x1; x++) {
            if (fixture.Pixel(static_cast<uint32_t>(x), static_cast<uint32_t>(y))[0] > 160) {
                ink.top = std::min(ink.top, y);
                ink.bottom = std::max(ink.bottom, y);
                ink.left = std::min(ink.left, x);
                ink.right = std::max(ink.right, x);
            }
        }
    }
    return ink;
}

} // namespace

TEST(BossCaption, APicturesNameIsItsBoss) {
    EXPECT_EQ(ui::boss_caption::BossOfPicture("boss_1"), 1);
    EXPECT_EQ(ui::boss_caption::BossOfPicture("boss_7"), 7);
    EXPECT_EQ(ui::boss_caption::BossOfPicture("boss_8"), 0);
    EXPECT_EQ(ui::boss_caption::BossOfPicture("boss_0"), 0);
    EXPECT_EQ(ui::boss_caption::BossOfPicture("boss_name"), 0);
    EXPECT_EQ(ui::boss_caption::BossOfPicture("shiro"), 0);
    EXPECT_FALSE(ui::boss_caption::Draw(8, 192, 320, 0x80));
    // Every boss's name, and the smaller line above it for the five that have one.
    EXPECT_EQ(ui::boss_caption::Strings().size(), 12u);
}

// Two lines (DIVINE BEAST over DRAN) as retail's card has them, the smaller above; a name alone (KING'S CURSE) larger, in the middle;
// a long one (RAGING MOON WARRIOR / MINOTAUR JOE) squeezed into the card.
TEST(BossCaption, TheCardLettersRetailsLines) {
    GfxFixture fixture(640, 480, 1.0f, GfxOptions{.offscreen = true});
    ASSERT_TRUE(text::capfont::Load(Repo() / "tools/font/ChronicleSharp-Bold.ttf"));
    ASSERT_TRUE(text::caption::BossReady());
    ReadShippedCaption();
    const s32 language = game::LanguageCode;
    game::LanguageCode = 2; // English (UK)
    for (const int boss : {1, 4, 5}) {
        fixture.Frame({40, 40, 60, 0x80}, [&] { EXPECT_TRUE(ui::boss_caption::Draw(boss, 192, 320, 0x80)); });
        const Ink outside = InkIn(fixture, 0, 0, 640, 320);
        EXPECT_EQ(outside.bottom, -1) << "nothing above the card, boss " << boss;
        if (boss == 4) {
            const Ink alone = InkIn(fixture, 192, 320 + 40, 448, 320 + 95);
            EXPECT_NEAR(alone.bottom - alone.top + 1, 41, 4) << "a name alone, as large as retail's";
            EXPECT_LE(alone.right - alone.left + 1, 238);
            continue;
        }
        const Ink top = InkIn(fixture, 192, 320 + 25, 448, 320 + 55);
        const Ink name = InkIn(fixture, 192, 320 + 56, 448, 320 + 110);
        // From the capitals' tops, as retail's card places them (a J reaches below the line, as retail's does).
        EXPECT_NEAR(top.top, 320 + 31, 3) << "the smaller line, boss " << boss;
        EXPECT_NEAR(top.bottom - top.top + 1, 19, 4) << "the smaller line, boss " << boss;
        EXPECT_NEAR(name.top, 320 + 59, 3) << "the name, boss " << boss;
        EXPECT_GE(name.bottom - name.top + 1, 36) << "the name, boss " << boss;
        EXPECT_LE(name.bottom - name.top + 1, 52) << "the name, boss " << boss;
        EXPECT_LE(name.right - name.left + 1, 238) << "within the card, boss " << boss;
        EXPECT_GE(top.left, 192 + 8);
        EXPECT_LE(top.right, 448 - 8);
    }
    game::LanguageCode = language;
}

} // namespace dc::test
