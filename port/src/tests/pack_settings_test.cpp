// nlohmann/json before the game headers, whose one-letter macros it cannot stand.
#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <string>
#include <vector>

#include "input/pack_actions.hpp"
#include "noktus/pack_manifest.hpp"
#include "options/rows.hpp"
#include "platform/config.hpp"
#include "platform/datapacks.hpp"
#include "platform/mod_report.hpp"
#include "platform/native_config.hpp"
#include "platform/pack_settings.hpp"
#include "tests/platform_fixture.hpp"
#include "ui/node/scene_document.hpp"

// Pack settings (docs/DOCUMENTS.md, "Pack settings"): what a manifest offers, the player's choices in config.json, and their values written
// into the pack's documents as they're read; the Options' Mods page made from them.
namespace dc::test {

using namespace dc::platform;
using Json = nlohmann::json;

namespace {

namespace fs = std::filesystem;

Json Manifest(const Json &settings) {
    return {
        {"schema_version", 2         },
        {"kind",           "datapack"},
        {"id",             "tester"  },
        {"name",           "Tester"  },
        {"settings",       settings  }
    };
}

Json Switch(const char *id, const char *field = "/one") {
    return Json::parse(std::format(R"({{"id": "{}", "type": "switch", "default": true,
                                        "sets": [{{"document": "gameplay/test/thing.json", "field": "{}"}}]}})",
                                   id, field));
}

class PackSettings : public ::testing::Test {
protected:
    fs::path directory = fs::canonical(fs::temp_directory_path()) / std::format("dc_pack_settings_{}", ProcessId());
    Config   before = ConfigGet();

    void SetUp() override {
        fs::remove_all(directory);
        fs::create_directories(directory / "data");
        mod_report::Clear();
    }

    void TearDown() override {
        ConfigChange(before, Saving::Later);
        datapacks::Clear();
        mod_report::Clear();
        fs::remove_all(directory);
    }

    void Pack(const Json &settings, const Json &thing) const {
        const fs::path pack = directory / "datapacks/tester";
        fs::create_directories(pack / "gameplay/test");
        std::ofstream(pack / "modpack.json") << Manifest(settings).dump();
        std::ofstream(pack / "gameplay/test/thing.json") << thing.dump();
        std::ofstream(directory / "datapacks/datapacks.json") << R"({"schema_version":1,"load_order":["tester"]})";
        datapacks::Load(directory / "data", {});
    }

    // The thing document as its reader sees it.
    [[nodiscard]] static Json Read() {
        Json seen;
        native_config::Read("test/thing.json", {.name = "thing"}, [&seen](const Json &document) {
            if (document.contains("bad") && document["bad"] == true) {
                throw std::runtime_error("bad is true");
            }
            seen = document;
        });
        return seen;
    }

    // A choice, as made in Options: the documents take it at the next start, when the packs load again.
    void Choose(const char *setting, const std::string &value) const {
        Config config = ConfigGet();
        config.pack_settings["tester"][setting] = value;
        ConfigChange(config, Saving::Later);
        datapacks::Load(directory / "data", {});
    }
};

const Json kThing = {
    {"schema_version", 2             },
    {"kind",           "thing"       },
    {"one",            false         },
    {"two",            {{"level", 1}}},
    {"bad",            false         }
};

} // namespace

TEST_F(PackSettings, AManifestsSettingsAreRead) {
    const Json                    settings = Json::array({
        Switch("plain"),
        Json::parse(R"({"id": "speed", "type": "choice", "default": "normal", "choices": [{"id": "slow", "value": 0.5}, {"id": "normal", "value": 1}],
                         "sets": [{"document": "gameplay/test/thing.json", "field": "/two/level"}]})"),
        Json::parse(R"({"id": "count", "type": "number", "default": 3, "least": 1, "most": 9, "step": 2,
                         "sets": [{"document": "gameplay/test/thing.json", "field": "/two/level"}], "later": 1})"),
    });
    const noktus::packs::Manifest manifest = noktus::packs::ReadManifest(Manifest(settings), "tester");
    ASSERT_EQ(manifest.settings.size(), 3u);
    EXPECT_EQ(manifest.settings[1].choices[0].id, "slow");
    EXPECT_EQ(manifest.settings[2].step, 2.0);
    ASSERT_EQ(manifest.problems.size(), 1u) << "count's field this version doesn't read, said; the setting kept";
    EXPECT_TRUE(manifest.problems[0].contains("later")) << manifest.problems[0];

    EXPECT_TRUE(noktus::packs::SettingAccepts(manifest.settings[2], 5));
    EXPECT_FALSE(noktus::packs::SettingAccepts(manifest.settings[2], 4)) << "off its steps";
    EXPECT_FALSE(noktus::packs::SettingAccepts(manifest.settings[2], 11)) << "past its most";
    EXPECT_EQ(noktus::packs::SettingValue(manifest.settings[2], 7), Json(7)) << "a whole number written as one";
    EXPECT_EQ(noktus::packs::SettingValue(manifest.settings[2], "seven"), Json(3)) << "a choice it can't take: its default";
    EXPECT_EQ(noktus::packs::SettingValue(manifest.settings[1], "slow"), Json(0.5)) << "a choice writes its value";
}

TEST_F(PackSettings, ASettingThatCantBeUsedIsLeftOutAndSaid) {
    for (const char *bad : {
             R"({"id": "x", "type": "slider", "default": 1, "sets": [{"document": "gameplay/test/thing.json", "field": "/one"}]})",
             R"({"id": "x", "type": "switch", "default": 1, "sets": [{"document": "gameplay/test/thing.json", "field": "/one"}]})",
             R"({"id": "x", "type": "switch", "default": true, "sets": [{"document": "../other/thing.json", "field": "/one"}]})",
             R"({"id": "x", "type": "switch", "default": true, "sets": [{"document": "gameplay/test/thing.json", "field": "one"}]})",
             R"({"id": "x", "type": "switch", "default": true, "sets": []})",
             R"({"id": "Bad Id", "type": "switch", "default": true, "sets": [{"document": "gameplay/test/thing.json", "field": "/one"}]})",
             R"({"id": "x", "type": "number", "default": 1, "least": 5, "most": 1, "sets": [{"document": "gameplay/test/thing.json", "field": "/one"}]})",
             R"({"id": "x", "type": "number", "default": 1, "least": 0, "most": 5000, "sets": [{"document": "gameplay/test/thing.json", "field": "/one"}]})",
             R"({"id": "x", "type": "choice", "default": "c", "choices": [{"id": "a", "value": 1}], "sets": [{"document": "gameplay/test/thing.json", "field": "/one"}]})",
         }) {
        const noktus::packs::Manifest manifest = noktus::packs::ReadManifest(Manifest(Json::array({Json::parse(bad)})), "tester");
        EXPECT_TRUE(manifest.settings.empty()) << bad;
        EXPECT_EQ(manifest.problems.size(), 1u) << bad;
    }
    const noktus::packs::Manifest twice = noktus::packs::ReadManifest(Manifest(Json::array({Switch("a"), Switch("a")})), "tester");
    EXPECT_EQ(twice.settings.size(), 1u) << "the second of an id left out";
}

TEST_F(PackSettings, ThePlayersChoicesAreKeptInConfigJson) {
    Config config;
    config.pack_settings["tester"]["plain"] = "false";
    config.pack_settings["tester"]["speed"] = "\"slow\"";
    const Config read = ConfigParse(ConfigSerialize(config));
    EXPECT_EQ(read.pack_settings, config.pack_settings);
    EXPECT_TRUE(ConfigParse(R"({"packs": {"tester": {"plain": [1, 2]}}})").pack_settings["tester"].empty()) << "no setting takes a list";
}

TEST_F(PackSettings, AChoiceIsWrittenIntoThePacksDocumentAsItsRead) {
    const Json settings = Json::array({
        Switch("plain"),
        Json::parse(R"({"id": "level", "type": "number", "default": 2, "least": 1, "most": 5,
                         "sets": [{"document": "gameplay/test/thing.json", "field": "/two/level"}]})"),
    });
    Pack(settings, kThing);
    Json seen = Read();
    EXPECT_EQ(seen["one"], true) << "the switch's default";
    EXPECT_EQ(seen["two"]["level"], 2) << "the number's default";
    Choose("plain", "false");
    Choose("level", "4");
    seen = Read();
    EXPECT_EQ(seen["one"], false);
    EXPECT_EQ(seen["two"]["level"], 4);
    Choose("level", "40");
    EXPECT_EQ(Read()["two"]["level"], 2) << "a choice it can't take: its default";
    EXPECT_TRUE(mod_report::Entries().empty());
}

TEST_F(PackSettings, AFieldTheDocumentLacksOrAValueItsReaderRefusesIsSaid) {
    Pack(Json::array({Switch("missing", "/nowhere"), Switch("breaks", "/bad")}), kThing);
    const Json seen = Read();
    EXPECT_EQ(seen["bad"], false) << "its reader refused it with the settings: read as the pack wrote it";
    EXPECT_FALSE(seen.contains("nowhere"));
    EXPECT_EQ(mod_report::Entries().size(), 2u);
}

TEST_F(PackSettings, TheModsPageListsThePacksAndEachHasAPageOfItsSettings) {
    Pack(Json::array({Switch("plain")}), kThing);
    const auto pages = options::Pages();
    const auto mods = std::ranges::find_if(pages, [](const options::Page &page) { return std::string_view(page.name) == "Mods"; });
    ASSERT_NE(mods, pages.end());
    ASSERT_EQ(mods->rows.size(), 1u) << "a row for the pack";
    EXPECT_EQ(std::string_view(mods->rows[0].label), "Tester");
    const int entered = mods->rows[0].enters;
    ASSERT_GE(entered, options::TabCount()) << "its page comes after the tabs";
    ASSERT_LT(entered, static_cast<int>(pages.size()));
    const options::Page &page = pages[static_cast<std::size_t>(entered)];
    EXPECT_EQ(std::string_view(page.name), "Tester") << "the pack's name, its heading";
    EXPECT_EQ(page.parent, static_cast<int>(mods - pages.begin()));
    EXPECT_EQ(options::TabCount(), static_cast<int>(pages.size()) - 1) << "every page a tab but the pack's";
    ASSERT_EQ(page.rows.size(), 1u);
    const options::Row &row = page.rows[0];
    EXPECT_EQ(options::RowCount(row, ConfigGet()), 2);
    EXPECT_EQ(options::RowGet(row, ConfigGet()), 0) << "On, its default";
    Config config = ConfigGet();
    options::RowSet(row, config, 1);
    EXPECT_EQ(config.pack_settings["tester"]["plain"], "false");
    EXPECT_TRUE(options::RowValue(row, config).ends_with(" *")) << "from the next start";

    // Its page's reset is the pack's alone; the Mods page's resets nothing of any pack's.
    config.pack_settings["other"]["kept"] = "true";
    options::ResetPage(*mods, config);
    EXPECT_EQ(config.pack_settings["tester"]["plain"], "false");
    options::ResetPage(page, config);
    EXPECT_FALSE(config.pack_settings["tester"].contains("plain"));
    EXPECT_EQ(config.pack_settings["other"]["kept"], "true") << "another pack's choice kept";

    datapacks::Clear();
    const auto none = std::ranges::find_if(options::Pages(), [](const options::Page &page) { return std::string_view(page.name) == "Mods"; });
    ASSERT_EQ(none->rows.size(), 1u);
    EXPECT_EQ(std::string_view(none->rows[0].key), "mods.none");
    EXPECT_EQ(options::TabCount(), static_cast<int>(options::Pages().size())) << "no packs, no pages of theirs";
}

TEST_F(PackSettings, ALiveSwitchCountsNowAndAPacksSceneStandsInForAGameScreenWhileItsOn) {
    const Json     live = Json::parse(R"({"id": "tablet", "type": "switch", "default": false, "live": true})");
    const fs::path scenes = directory / "datapacks/tester/gameplay/ui/scenes";
    fs::create_directories(scenes);
    const auto scene = [&](const char *name, std::string_view replaces) {
        std::ofstream(scenes / std::format("tester.{}.json", name))
            << std::format(R"({{"schema_version": 2, "kind": "ui_scene", "id": "tester:{}", "replaces": {}, "root": {{"type": "control", "name": "{}"}}}})", name,
                           replaces, name);
    };
    scene("card", R"({"scene": "game:item_icon", "setting": "tablet"})");
    scene("not_live", R"({"scene": "game:item_icon", "setting": "plain"})");
    scene("not_game", R"({"scene": "tester:card", "setting": "tablet"})");
    Pack(Json::array({Switch("plain"), live}), kThing);
    struct Reload {
        ~Reload() {
            datapacks::Clear();
            ui::node::LoadUiDocuments();
        }
    } reload;
    ui::node::LoadUiDocuments();

    EXPECT_EQ(datapacks::SettingNow("tester", "tablet"), Json(false)) << "its default";
    EXPECT_TRUE(datapacks::SettingNow("tester", "none").is_null());
    ASSERT_NE(ui::node::FindScene("game:item_icon"), nullptr);
    EXPECT_EQ(ui::node::SceneId(*ui::node::FindScene("game:item_icon")), "game:item_icon") << "the game's own while the switch is off";
    EXPECT_FALSE(ui::node::SceneReplaced("game:item_icon"));
    EXPECT_EQ(ui::node::FindScene("tester:not_live"), nullptr) << "a setting read only at start can't switch a screen in play";
    EXPECT_EQ(ui::node::FindScene("tester:not_game"), nullptr) << "only the game's own screens are stood in for";
    const std::uint64_t off = ui::node::ReplacementGeneration();

    // Turned on in Options during play, with no new start: the pack's scene from the next look.
    Config config = ConfigGet();
    config.pack_settings["tester"]["tablet"] = "true";
    ConfigChange(config, Saving::Later);
    EXPECT_EQ(datapacks::SettingNow("tester", "tablet"), Json(true));
    EXPECT_TRUE(ui::node::SceneReplaced("game:item_icon"));
    EXPECT_EQ(ui::node::SceneId(*ui::node::FindScene("game:item_icon")), "tester:card");
    const std::uint64_t on = ui::node::ReplacementGeneration();
    EXPECT_NE(on, off) << "screens showing it build again";
    EXPECT_EQ(ui::node::ReplacementGeneration(), on) << "and only once";

    // A live setting's row has no " *": it counts at once.
    const auto pages = options::Pages();
    const auto page = std::ranges::find_if(pages, [](const options::Page &each) { return std::string_view(each.name) == "Tester"; });
    ASSERT_NE(page, pages.end());
    ASSERT_EQ(page->rows.size(), 2u);
    options::RowSet(page->rows[1], config, 0);
    EXPECT_FALSE(options::RowValue(page->rows[1], config).ends_with(" *"));
    options::RowSet(page->rows[0], config, 1);
    EXPECT_TRUE(options::RowValue(page->rows[0], config).ends_with(" *"));
}

TEST_F(PackSettings, APacksActionsAreRowsOnItsPageThePlayerRebinds) {
    input::pack_actions::Clear();
    const struct Forget {
        ~Forget() { input::pack_actions::Clear(); }
    } forget;
    input::pack_actions::Bind("keyed:open_map", "keyed", "open_map", std::string(input::pack_actions::kDefaultContext), {*input::pack_actions::Parse("F6")});

    // A pack with actions and no settings has a page too, its heading the pack's ID.
    const auto pages = options::Pages();
    const auto mods = std::ranges::find_if(pages, [](const options::Page &page) { return std::string_view(page.name) == "Mods"; });
    ASSERT_NE(mods, pages.end());
    ASSERT_EQ(mods->rows.size(), 1u);
    EXPECT_EQ(std::string_view(mods->rows[0].label), "keyed");
    const options::Page &page = pages[static_cast<std::size_t>(mods->rows[0].enters)];
    EXPECT_EQ(std::string_view(page.name), "keyed");
    ASSERT_EQ(page.rows.size(), 1u);
    const options::Row &row = page.rows[0];
    ASSERT_TRUE(options::BindingRow(row));
    EXPECT_EQ(std::string_view(row.pack_action), "keyed:open_map");
    EXPECT_EQ(std::string_view(row.label), "open map");
    EXPECT_EQ(options::RowValue(row, ConfigGet()), "F6");

    // Rebound by the player, on a key the game uses too: kept in config.json and shown as shared.
    Config config = ConfigGet();
    EXPECT_FALSE(options::SetPackBinding(config, "keyed:open_map", "Escape"));
    ASSERT_TRUE(options::SetPackBinding(config, "keyed:open_map", "e"));
    EXPECT_EQ(config.pack_key_bindings["keyed:open_map"], std::vector<std::string>{"E"});
    input::pack_actions::SetPlayerBindings(config.pack_key_bindings);
    EXPECT_EQ(options::RowValue(row, config), "E (shared)");
    // A gamepad button replaces its buttons and keeps its keys, as the Bindings page keeps them apart.
    Config pad = config;
    ASSERT_TRUE(options::SetPackBinding(pad, "keyed:open_map", "Gamepad:x"));
    EXPECT_EQ(pad.pack_key_bindings["keyed:open_map"], (std::vector<std::string>{"E", "Gamepad:x"}));
    EXPECT_EQ(ConfigParse(ConfigSerialize(config)).pack_key_bindings, config.pack_key_bindings);
    options::ResetPage(page, config);
    EXPECT_TRUE(config.pack_key_bindings.empty()) << "back on the pack's own keys";

    input::pack_actions::RemovePack("keyed");
    EXPECT_EQ(std::string_view(std::ranges::find_if(options::Pages(), [](const options::Page &page) { return std::string_view(page.name) == "Mods"; })->rows[0].key),
              "mods.none")
        << "made again as its actions go";
}

} // namespace dc::test
