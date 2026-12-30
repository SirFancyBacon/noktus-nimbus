// Characters (save/characters.hpp): each game begun at New Game keeps its saves in a folder of its own under saves/characters; saves from
// before move once into character 1, and a new character's first save claims the first free folder.

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "platform/paths.hpp"
#include "platform_fixture.hpp"
#include "save/characters.hpp"
#include "save/save_slots.hpp"

namespace {

namespace fs = std::filesystem;
using namespace dc::save;

fs::path UseTempRoot() {
    static unsigned sequence = 0;
    fs::path        root;
    do {
        root = fs::temp_directory_path() / ("dc_characters_test_" + std::to_string(dc::test::ProcessId()) + "_" + std::to_string(sequence++));
    } while (!fs::create_directory(root));
    PathsSetSaveRoot(root);
    SetCharacterInPlay(0);
    NewCharacter() = Character{};
    return root;
}

void Touch(const fs::path &path, const std::string &text = "x") {
    fs::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary) << text;
}

std::string Read(const fs::path &path) {
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

TEST(Characters, AFoldersNameIsItsNumberFromOne) {
    EXPECT_EQ(CharacterNumber("1"), 1);
    EXPECT_EQ(CharacterNumber("42"), 42);
    EXPECT_EQ(CharacterNumber("0"), 0) << "no character 0";
    EXPECT_EQ(CharacterNumber("07"), 0);
    EXPECT_EQ(CharacterNumber("state.json"), 0);
    EXPECT_EQ(CharacterNumber("1234567890"), 0) << "past nine digits";
}

TEST(Characters, BrowsingTheLoadScreenKeepsTheCharacterPlayed) {
    SetCharacterInPlay(1);
    EXPECT_EQ(CharacterPlayed(), 1);
    SetPlayedAside(1);
    SetCharacterInPlay(3); // the load screen showing character 3's saves
    EXPECT_EQ(CharacterPlayed(), 1);
    ClearPlayedAside();
    EXPECT_EQ(CharacterPlayed(), 3);

    SetCharacterInPlay(0); // a new game not saved yet
    SetPlayedAside(0);
    SetCharacterInPlay(2);
    EXPECT_EQ(CharacterPlayed(), 0) << "a new game's 0 is kept aside too";
    ClearPlayedAside();
    SetCharacterInPlay(0);
}

TEST(Characters, SavesFromBeforeMoveOnceIntoCharacterOne) {
    const fs::path root = UseTempRoot();
    Touch(root / "saves" / "1" / "save.dat", "one");
    Touch(root / "saves" / "14" / "save.dat", "fourteen");
    Touch(root / "saves" / "autosave" / "save.dat", "auto");
    Touch(root / "saves" / "state.json", R"({"last_save": 14})");
    Touch(root / "saves" / "notes.txt", "kept"); // Nothing of the game's: left where it is.

    std::string error;
    ASSERT_TRUE(CharactersMigrate(error)) << error;
    const fs::path one = root / "saves" / "characters" / "1";
    EXPECT_EQ(Read(one / "1" / "save.dat"), "one");
    EXPECT_EQ(Read(one / "14" / "save.dat"), "fourteen");
    EXPECT_EQ(Read(one / "autosave" / "save.dat"), "auto");
    EXPECT_EQ(Read(one / "state.json"), R"({"last_save": 14})");
    EXPECT_FALSE(fs::exists(root / "saves" / "1"));
    EXPECT_TRUE(fs::exists(root / "saves" / "notes.txt"));
    Character first;
    first.name = "unread";
    ASSERT_TRUE(CharacterRead(1, first));
    EXPECT_EQ(first.name, "") << "no name, the game's own settings";
    EXPECT_EQ(first.settings, "{}");
    EXPECT_EQ(LastCharacter(), 1);

    // Run again, as each start does: nothing left to move.
    ASSERT_TRUE(CharactersMigrate(error)) << error;
    EXPECT_EQ(CharacterNumbers(), std::vector<int>{1});

    // Saves of the old kind turning up after the move (an older copy of the game, or copied in) are a game of their own: a new character.
    Touch(root / "saves" / "1" / "save.dat", "stray");
    ASSERT_TRUE(CharactersMigrate(error)) << error;
    EXPECT_EQ(Read(root / "saves" / "characters" / "2" / "1" / "save.dat"), "stray");
    EXPECT_EQ(Read(one / "1" / "save.dat"), "one") << "character 1's own left alone";
    EXPECT_EQ(CharacterNumbers(), (std::vector<int>{1, 2}));
    EXPECT_EQ(LastCharacter(), 1) << "the one last played stays so";
    EXPECT_FALSE(fs::exists(root / "saves" / "characters" / "moving.json"));

    CharactersStart();
    EXPECT_EQ(CharacterInPlay(), 1) << "the last character's saves, for the title's load screen";
    EXPECT_EQ(SaveSlotPath(13), one / "14" / "save.dat");
    fs::remove_all(root);
}

// A move cut short (the game closed part way) is finished into the character it began, which moving.json names; a name that character
// already has stays where it is, and is said.
TEST(Characters, AnInterruptedMoveIsFinishedIntoTheSameCharacter) {
    const fs::path root = UseTempRoot();
    Touch(root / "saves" / "characters" / "1" / "1" / "save.dat", "moved");
    Touch(root / "saves" / "characters" / "moving.json", R"({"into": 1})");
    Touch(root / "saves" / "2" / "save.dat", "left");
    Touch(root / "saves" / "1" / "save.dat", "clash");

    std::string error;
    EXPECT_FALSE(CharactersMigrate(error));
    EXPECT_NE(error.find("is already in"), std::string::npos) << error;
    EXPECT_EQ(Read(root / "saves" / "characters" / "1" / "2" / "save.dat"), "left");
    EXPECT_EQ(Read(root / "saves" / "1" / "save.dat"), "clash") << "not over the save already there";
    EXPECT_EQ(Read(root / "saves" / "characters" / "1" / "1" / "save.dat"), "moved");
    EXPECT_EQ(CharacterNumbers(), std::vector<int>{1});
    EXPECT_FALSE(fs::exists(root / "saves" / "characters" / "moving.json")) << "done with all it could move";

    // The one left moves into a character of its own at the next start, not over character 1's.
    ASSERT_TRUE(CharactersMigrate(error)) << error;
    EXPECT_EQ(Read(root / "saves" / "characters" / "2" / "1" / "save.dat"), "clash");
    EXPECT_EQ(Read(root / "saves" / "characters" / "1" / "1" / "save.dat"), "moved");
    fs::remove_all(root);
}

TEST(Characters, ANewCharactersFirstSaveClaimsTheFirstFreeFolder) {
    const fs::path root = UseTempRoot();
    EXPECT_EQ(CharacterInPlay(), 0);
    EXPECT_EQ(SaveSlotsRoot(), root / "saves" / "characters" / "0") << "a folder no character has, until it's saved";
    fs::create_directories(root / "saves" / "characters" / "1");
    fs::create_directories(root / "saves" / "characters" / "3");
    NewCharacter().name = "Toan";
    NewCharacter().settings = R"({"qol": {"party_pool": false}})";

    ASSERT_TRUE(CharacterEnsure());
    EXPECT_EQ(CharacterInPlay(), 2) << "the gap first";
    Character made;
    ASSERT_TRUE(CharacterRead(2, made));
    EXPECT_EQ(made.name, "Toan");
    EXPECT_EQ(made.settings, R"({"qol":{"party_pool":false}})");
    EXPECT_EQ(SaveSlotsRoot(), root / "saves" / "characters" / "2");

    ASSERT_TRUE(CharacterEnsure()) << "one in play keeps its folder";
    EXPECT_EQ(CharacterInPlay(), 2);
    EXPECT_EQ(CharacterNumbers(), (std::vector<int>{1, 2, 3}));
    fs::remove_all(root);
}

TEST(Characters, TheLastCharacterIsRemembered) {
    const fs::path root = UseTempRoot();
    EXPECT_EQ(LastCharacter(), 0);
    ASSERT_TRUE(SetLastCharacter(5));
    EXPECT_EQ(LastCharacter(), 5);
    EXPECT_FALSE(SetLastCharacter(0));
    EXPECT_EQ(LastCharacter(), 5);

    CharactersStart();
    EXPECT_EQ(CharacterInPlay(), 0) << "one whose folder is gone isn't put in play";
    fs::create_directories(root / "saves" / "characters" / "5");
    CharactersStart();
    EXPECT_EQ(CharacterInPlay(), 5);

    Touch(root / "saves" / "characters" / "state.json", R"({"last_character": "five"})");
    EXPECT_EQ(LastCharacter(), 0) << "a value of another kind is none";
    fs::remove_all(root);
}

} // namespace
