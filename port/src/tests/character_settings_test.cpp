// A character's settings (save/character_settings.hpp): the options a character keeps of its own, laid over the player's while it's played;
// a pack's character settings read into their documents again as the character changes; config.json keeping the player's own; the New Game
// window's page.

#include <gtest/gtest.h>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <filesystem>
#include <format>
#include <fstream>
#include <string>

#include "item/framework.hpp"
#include "item/host.hpp"
#include "itemdata.hpp"
#include "options/rows.hpp"
#include "platform/config.hpp"
#include "platform/datapacks.hpp"
#include "platform/mod_report.hpp"
#include "platform/pack_settings.hpp"
#include "platform/paths.hpp"
#include "platform_fixture.hpp"
#include "qol/features.hpp"
#include "save/character_settings.hpp"
#include "save/characters.hpp"

namespace {

namespace fs = std::filesystem;
using Json = nlohmann::json;
using namespace dc;
using namespace dc::platform;

class CharacterSettings : public ::testing::Test {
protected:
    fs::path directory = fs::canonical(fs::temp_directory_path()) / std::format("dc_character_settings_{}", dc::test::ProcessId());
    Config   before = ConfigGet();

    void SetUp() override {
        fs::remove_all(directory);
        fs::create_directories(directory / "data");
        PathsSetSaveRoot(directory);
        mod_report::Clear();
        const fs::path pack = directory / "datapacks/tester";
        fs::create_directories(pack / "gameplay/qol");
        fs::create_directories(pack / "gameplay/items");
        fs::create_directories(pack / "gameplay/test");
        std::ofstream(pack / "modpack.json") << R"({"schema_version": 2, "kind": "datapack", "id": "tester", "name": "Tester", "settings": [
            {"id": "pool", "type": "switch", "default": true, "character": true,
             "sets": [{"document": "gameplay/qol/features.json", "field": "/party_pool_restoration"}]},
            {"id": "slot", "type": "choice", "default": "on", "character": true, "choices": [{"id": "on", "value": 0}, {"id": "off", "value": 2}],
             "sets": [{"document": "gameplay/items/items.patch.json", "field": "/items/0/stack_kind"}]},
            {"id": "food", "type": "switch", "default": true,
             "sets": [{"document": "gameplay/qol/features.json", "field": "/steady_favourite_food"}]},
            {"id": "elsewhere", "type": "switch", "default": true, "character": true,
             "sets": [{"document": "gameplay/test/thing.json", "field": "/one"}]}]})";
        std::ofstream(pack / "gameplay/qol/features.json")
            << R"({"schema_version": 2, "kind": "qol_features", "party_pool_restoration": true, "inventory_auto_repair": false, "steady_favourite_food": true})";
        std::ofstream(pack / "gameplay/items/items.patch.json")
            << R"({"schema_version": 2, "kind": "items_patch", "items": [{"id": "vanilla:repair_powder", "stack_kind": 0}]})";
        std::ofstream(pack / "gameplay/test/thing.json") << R"({"schema_version": 2, "kind": "thing", "one": true})";
        std::ofstream(directory / "datapacks/datapacks.json") << R"({"schema_version": 1, "load_order": ["tester"]})";
        datapacks::Load(directory / "data", {});
        qol::Load();
        item::Load();
        save::SetCharacterInPlay(0);
        save::NewCharacter() = save::Character{};
        save::CharacterSettingsStart();
    }

    void TearDown() override {
        save::ClearCharacterSettings();
        ConfigSetCharacterHook(nullptr);
        ConfigSetCharacterKeys({});
        options::SetCharacterPages(false);
        ConfigChange(before, Saving::Later);
        datapacks::Clear();
        qol::Load();
        item::Load();
        mod_report::Clear();
        fs::remove_all(directory);
    }

    [[nodiscard]] Json OnDisk() const {
        ConfigSave();
        std::ifstream file(directory / "config.json");
        return Json::parse(file);
    }
};

int RepairPowderStack() {
    return game::GetItemData(game::ITEM_REPAIR_POWDER)->stack_kind;
}

TEST_F(CharacterSettings, TheKeysAreTheGamesAndThePacksCharacterSettings) {
    const std::vector<std::string> &keys = ConfigCharacterKeys();
    for (const char *key : {"game.element_quick_select", "input.controls", "input.camera", "packs.tester.pool", "packs.tester.slot"}) {
        EXPECT_TRUE(std::ranges::contains(keys, key)) << key;
    }
    EXPECT_FALSE(std::ranges::contains(keys, "packs.tester.food")) << "the player's";
    EXPECT_FALSE(std::ranges::contains(keys, "packs.tester.elsewhere")) << "its document is read only at start-up";
}

TEST_F(CharacterSettings, ACharactersValuesAreLaidOverThePlayersAndTheirDocumentsReadAgain) {
    EXPECT_TRUE(qol::Get().party_pool_restoration);
    EXPECT_EQ(RepairPowderStack(), game::ITEM_STACK_MULTI);
    ASSERT_NE(item::Find("vanilla:repair_powder"), nullptr);
    const item::Def *powder = item::Find("vanilla:repair_powder");
    EXPECT_TRUE(powder->Has<item::QuickSlot>());

    save::ApplyCharacterSettings(R"({"packs.tester.pool": false, "packs.tester.slot": "off", "input.controls": "type_b"})");
    EXPECT_FALSE(qol::Get().party_pool_restoration) << "features.json read again with the character's switch";
    EXPECT_TRUE(qol::Get().steady_favourite_food) << "the player's own setting, as it was";
    EXPECT_EQ(RepairPowderStack(), game::ITEM_STACK_NEVER) << "the item table patched again";
    EXPECT_EQ(item::Find("vanilla:repair_powder"), powder) << "its definition put anew where it was";
    EXPECT_FALSE(powder->Has<item::QuickSlot>());
    EXPECT_TRUE(ConfigGet().control_type_b);
    const Json disk = OnDisk();
    EXPECT_EQ(disk["input"]["controls"], "type_a") << "config.json keeps the player's own";
    EXPECT_FALSE(disk.contains("packs") && disk["packs"].contains("tester") && disk["packs"]["tester"].contains("pool"));

    save::ClearCharacterSettings();
    EXPECT_TRUE(qol::Get().party_pool_restoration);
    EXPECT_EQ(RepairPowderStack(), game::ITEM_STACK_MULTI);
    EXPECT_TRUE(powder->Has<item::QuickSlot>());
    EXPECT_FALSE(ConfigGet().control_type_b);
}

TEST_F(CharacterSettings, OptionsChangesWhileACharacterIsPlayedAreItsOwn) {
    save::BeginNewCharacter();
    Config changed = ConfigGet();
    changed.element_quick_select = !changed.element_quick_select;
    const bool chosen = changed.element_quick_select;
    ConfigChange(changed);
    const Json kept = Json::parse(save::NewCharacter().settings);
    EXPECT_EQ(kept["game.element_quick_select"], chosen) << "the new character's, which its first save writes";
    EXPECT_EQ(OnDisk()["game"]["element_quick_select"], !chosen) << "the player's own stays";

    // Saved, it's in the character's character.json; a change then goes there.
    ASSERT_TRUE(save::CharacterEnsure());
    const int character = save::CharacterInPlay();
    changed = ConfigGet();
    changed.camera_modern = !changed.camera_modern;
    ConfigChange(changed);
    const Json written = Json::parse(save::CharacterSettingsOf(character));
    EXPECT_EQ(written["game.element_quick_select"], chosen);
    EXPECT_EQ(written["input.camera"], changed.camera_modern ? "modern" : "original");

    // At the title, the player's own again; a change there is the player's.
    save::ClearCharacterSettings();
    EXPECT_EQ(ConfigGet().element_quick_select, !chosen);
}

// A pack holding settings (its manifest's "holds"): laid over the character's own while it's played, never kept as the character's, a
// change undone, shown held; a key that isn't a character's or a value it can't take left out, said; two packs at odds, the later's.
TEST_F(CharacterSettings, APackHoldsACharactersSettingsWhileItsOn) {
    for (const auto &[folder, holds] : {std::pair{"other", R"({"input.controls": "type_a"})"},
                                        std::pair{"holder", R"({"input.controls": "type_b", "packs.tester.pool": false, "packs.tester.food": false, "input.camera": "sideways"})"}}) {
        fs::create_directories(directory / "datapacks" / folder);
        std::ofstream(directory / "datapacks" / folder / "modpack.json")
            << std::format(R"({{"schema_version": 2, "kind": "datapack", "id": "{}", "name": "{}", "holds": {}}})", folder,
                           std::string(folder) == "holder" ? "Holder" : "Other", holds);
    }
    std::ofstream(directory / "datapacks/datapacks.json") << R"({"schema_version": 1, "load_order": ["tester", "other", "holder"]})";
    save::ClearCharacterSettings();
    datapacks::Clear();
    mod_report::Clear();
    datapacks::Load(directory / "data", {});
    qol::Load();
    item::Load();
    save::CharacterSettingsStart();
    const auto &entries = mod_report::Entries();
    const auto said = [&entries](std::string_view text) {
        return std::ranges::any_of(entries, [text](const mod_report::Entry &entry) { return entry.message.find(text) != std::string::npos; });
    };
    EXPECT_TRUE(said("holds packs.tester.food, which isn't one of a character's settings"));
    EXPECT_TRUE(said("holds input.camera at \"sideways\", which it can't take"));
    EXPECT_TRUE(std::ranges::any_of(entries, [](const mod_report::Entry &entry) { return entry.kind == mod_report::Kind::Conflict && entry.part == "input.controls"; }));

    // Nothing held at the title.
    EXPECT_TRUE(ConfigHeldBy("input.controls").empty());
    EXPECT_FALSE(ConfigGet().control_type_b);
    EXPECT_TRUE(qol::Get().party_pool_restoration);

    save::ApplyCharacterSettings(R"({"input.controls": "type_a", "packs.tester.pool": true})");
    EXPECT_TRUE(ConfigGet().control_type_b) << "the later pack's hold, over the character's own";
    EXPECT_FALSE(qol::Get().party_pool_restoration) << "the documents read with the held value";
    EXPECT_EQ(ConfigHeldBy("input.controls"), "Holder");
    EXPECT_TRUE(ConfigHeldBy("input.camera").empty()) << "left out";
    const Json own = Json::parse(save::CharacterSettingsNow());
    EXPECT_EQ(own["input.controls"], "type_a") << "the character keeps its own";
    EXPECT_EQ(own["packs.tester.pool"], true);

    // A change to it is undone; to another, the character's.
    Config changed = ConfigGet();
    changed.control_type_b = false;
    changed.camera_modern = !changed.camera_modern;
    ConfigChange(changed);
    EXPECT_TRUE(ConfigGet().control_type_b);
    EXPECT_EQ(ConfigGet().camera_modern, changed.camera_modern);

    options::Row row{.key = "input.controls", .label = "Controls"};
    EXPECT_TRUE(options::RowHeld(row));
    EXPECT_TRUE(options::RowUnavailable(row));
    EXPECT_NE(options::RowHelp(row).find("Held by Holder."), std::string::npos);

    save::ClearCharacterSettings();
    EXPECT_FALSE(ConfigGet().control_type_b) << "the player's own back";
    EXPECT_TRUE(qol::Get().party_pool_restoration);
    EXPECT_FALSE(options::RowHeld(row));
}

// A new character keeps every value it was begun with, a pack setting's default too: the player choosing otherwise later, at the title,
// doesn't reach it. Laying its values over, or clearing them, isn't a change of its own.
int g_hook_calls = 0;

TEST_F(CharacterSettings, ACharacterKeepsItsDefaultsWhateverThePlayerChoosesLater) {
    save::BeginNewCharacter();
    const std::string begun = save::NewCharacter().settings;
    EXPECT_EQ(Json::parse(begun)["packs.tester.pool"], true) << "the default, though the player never chose it";
    EXPECT_EQ(Json::parse(begun)["packs.tester.slot"], "on");

    save::ClearCharacterSettings();
    EXPECT_EQ(save::NewCharacter().settings, begun) << "clearing them changes nothing of the character's";
    Config players = ConfigGet();
    players.pack_settings["tester"]["pool"] = "false";
    ConfigChange(players); // At the title: the player's own, which a character begun after starts from.
    EXPECT_EQ(save::NewCharacter().settings, begun) << "the player's change isn't the character's";

    save::ApplyCharacterSettings(begun);
    EXPECT_TRUE(qol::Get().party_pool_restoration) << "its own default, not the player's later choice";
    EXPECT_EQ(save::NewCharacter().settings, begun) << "laying its values over isn't a change of its own";

    // Laying a character's values over and clearing them never tell the hook: only a settings screen's change does.
    g_hook_calls = 0;
    ConfigSetCharacterHook([] { g_hook_calls++; });
    save::ApplyCharacterSettings(R"({"packs.tester.pool": false, "input.controls": "type_b"})");
    save::ClearCharacterSettings();
    save::ApplyCharacterSettings(begun);
    EXPECT_EQ(g_hook_calls, 0);
    Config changed = ConfigGet();
    changed.control_type_b = !changed.control_type_b;
    ConfigChange(changed, Saving::Later);
    EXPECT_EQ(g_hook_calls, 0) << "a screen's step waits for the save";
    ConfigFlush();
    EXPECT_EQ(g_hook_calls, 1) << "told once, as the settings are saved";
}

TEST_F(CharacterSettings, TheNewGameWindowIsOnePageOfTheCharactersOptions) {
    options::SetCharacterPages(true);
    const auto pages = options::Pages();
    ASSERT_EQ(pages.size(), 1u);
    EXPECT_EQ(std::string_view(pages[0].name), "Character");
    EXPECT_EQ(options::TabCount(), 1);
    std::vector<std::string> keys;
    for (const options::Row &row : pages[0].rows) {
        keys.emplace_back(row.key);
    }
    EXPECT_EQ(keys, ConfigCharacterKeys()) << "a row for each, as Options shows it";
    const auto pool = std::ranges::find(pages[0].rows, std::string_view("packs.tester.pool"), [](const options::Row &row) { return std::string_view(row.key); });
    ASSERT_NE(pool, pages[0].rows.end());
    EXPECT_FALSE(options::RowValue(*pool, ConfigGet()).ends_with(" *")) << "applied as the character's game starts, not at the next start";
    options::SetCharacterPages(false);
    EXPECT_GT(options::Pages().size(), 1u);
}

} // namespace
