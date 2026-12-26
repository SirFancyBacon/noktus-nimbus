#include <gtest/gtest.h>

#include <filesystem>
#include <format>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>

#include "item/hooks.hpp"
#include "item/host.hpp"
#include "itemdata.hpp"
#include "platform/datapacks.hpp"
#include "platform/mod_report.hpp"
#include "script/attach.hpp"
#include "script/bridges.hpp"
#include "script/host.hpp"
#include "tags/tags.hpp"
#include "tests/data_fixture.hpp"

// Scripts attached to things (script/attach.hpp; docs/SCRIPTING.md, "Scripts attached to things"): each thing its own self, its events
// routed to it, the document's properties over the script's.
namespace dc::test {

namespace {

namespace fs = std::filesystem;
namespace mod_report = platform::mod_report;
using script::Event;
using script::Field;

constexpr std::string_view kBread = R"(
    local Bread = {}
    Bread.properties = { heal = 20, line = "a crumb" }
    function Bread:on_used(event)
        self.uses = (self.uses or 0) + 1
        print(self.id, self.heal, self.line, event.character, self.uses)
    end
    return Bread
)";

class ScriptAttach : public ::testing::Test {
protected:
    std::vector<std::string> printed;
    script::Host             host{Limits(), [this](std::string_view, std::string_view text) { printed.emplace_back(text); }};

    static script::Limits Limits() {
        script::Limits limits;
        limits.pack_ms = 60000.0;
        limits.total_ms = 60000.0;
        limits.start_ms = 60000.0;
        return limits;
    }

    void SetUp() override { mod_report::Clear(); }

    void TearDown() override { mod_report::Clear(); }

    static script::Attachment Attachment(script::Of of, std::vector<std::string> things, std::vector<Field> properties = {}) {
        return {.id = "pack:attached",
                .source = "datapacks/pack/gameplay/scripts/pack.attached.json",
                .pack = "pack",
                .of = of,
                .things = std::move(things),
                .script = "scripts/attached.luau",
                .properties = std::move(properties)};
    }

    void Used(std::string_view item, std::string_view character) {
        host.Post(Event::ItemUsed, {
                                       {.name = "item",      .value = std::string(item)     },
                                       {.name = "character", .value = std::string(character)},
        });
    }

    [[nodiscard]] static std::size_t Reported(std::string_view text) {
        return static_cast<std::size_t>(std::ranges::count_if(mod_report::Entries(), [text](const mod_report::Entry &entry) { return entry.message.contains(text); }));
    }
};

} // namespace

TEST_F(ScriptAttach, EachThingHasItsOwnSelfAndHearsOnlyItsOwnEvents) {
    ASSERT_TRUE(host.Attach(Attachment(script::Of::Item, {
                                                             "vanilla:bread", "vanilla:cheese"
    },
                                       {{.name = "heal", .value = 40.0}}),
                            kBread, "attached.luau"));
    EXPECT_TRUE(host.Running("pack")) << "a pack with no main script has its place for its attached scripts";
    EXPECT_TRUE(host.Listens(Event::ItemUsed));
    Used("vanilla:bread", "toan");
    Used("vanilla:cheese", "xiao");
    Used("vanilla:bread", "goro");
    Used("vanilla:mint", "toan");
    host.Deliver();
    EXPECT_EQ(printed, (std::vector<std::string>{
                           "vanilla:bread\t40\ta crumb\ttoan\t1",
                           "vanilla:cheese\t40\ta crumb\txiao\t1",
                           "vanilla:bread\t40\ta crumb\tgoro\t2",
                       }))
        << "the document's heal over the script's 20, its line the script's; the mint has no script; each thing counts its own";
}

TEST_F(ScriptAttach, OneEventRoutesByTheFieldEachKindIsNamedBy) {
    const std::string_view entered = "local Place = {} function Place:on_entered(e) print(self.id, e.context) end return Place";
    ASSERT_TRUE(host.Attach(Attachment(script::Of::Town, {"vanilla:norune"}), entered, "town.luau"));
    script::Attachment dungeon = Attachment(script::Of::Dungeon, {"vanilla:divine_beast_cave"});
    dungeon.id = "pack:dungeon";
    ASSERT_TRUE(host.Attach(dungeon, entered, "dungeon.luau"));
    host.Post(Event::SceneEntered, {
                                       {.name = "context", .value = std::string("town")          },
                                       {.name = "town",    .value = std::string("vanilla:norune")},
                                       {.name = "dungeon", .value = std::string("none")          },
    });
    host.Post(Event::SceneEntered, {
                                       {.name = "context", .value = std::string("dungeon")                  },
                                       {.name = "town",    .value = std::string("none")                     },
                                       {.name = "dungeon", .value = std::string("vanilla:divine_beast_cave")},
    });
    host.Deliver();
    EXPECT_EQ(printed, (std::vector<std::string>{"vanilla:norune\ttown", "vanilla:divine_beast_cave\tdungeon"}));
}

TEST_F(ScriptAttach, ADocumentsPropertiesMustBeTheScriptsOwn) {
    EXPECT_FALSE(host.Attach(Attachment(script::Of::Item, {
                                                              "vanilla:bread"
    },
                                        {{.name = "heals", .value = 40.0}}),
                             kBread, "a.luau"));
    EXPECT_EQ(Reported("properties.heals: the script declares no such property"), 1u);
    EXPECT_FALSE(host.Attach(Attachment(script::Of::Item, {
                                                              "vanilla:bread"
    },
                                        {{.name = "heal", .value = std::string("lots")}}),
                             kBread, "a.luau"));
    EXPECT_EQ(Reported("properties.heal: the script declares a number, not a string"), 1u);
    EXPECT_FALSE(host.Listens(Event::ItemUsed)) << "nothing attached";
}

TEST_F(ScriptAttach, AScriptThatCantBeAttachedIsSaid) {
    EXPECT_FALSE(host.Attach(Attachment(script::Of::Item, {"vanilla:bread"}), "return 5", "a.luau"));
    EXPECT_EQ(Reported("pack/scripts/attached.luau returns its table"), 1u);
    EXPECT_FALSE(host.Attach(Attachment(script::Of::Item, {"vanilla:bread"}), "error('broken')", "a.luau"));
    EXPECT_EQ(Reported("pack/scripts/attached.luau:1: broken"), 1u);
    EXPECT_FALSE(host.Attach(Attachment(script::Of::Item, {"vanilla:bread"}), "local S = {} function S:on_defeated() end return S", "a.luau"));
    EXPECT_EQ(Reported("has none of the handlers its things get (on_picked_up, on_used)"), 1u) << "on_defeated is a species' handler";
    // A script of its own: each attempt above was at one path, whose script the pack would run again only because those attaches failed.
    script::Attachment broken = Attachment(script::Of::Item, {"vanilla:bread"});
    broken.script = "scripts/broken.luau";
    EXPECT_FALSE(host.Attach(broken, "\n\nlocal x = ", "a.luau"));
    EXPECT_EQ(mod_report::Entries().size(), 4u);
}

TEST_F(ScriptAttach, AThingsHandlersShareItsSelf) {
    const std::string_view watcher = R"(
        local Watcher = {}
        Watcher.properties = { id = "a property can't hide the thing's id" }
        function Watcher:on_spawned(e) self.seen = (self.seen or 0) + 1 end
        function Watcher:on_defeated(e) print(self.id, self.seen) end
        return Watcher
    )";
    ASSERT_TRUE(host.Attach(Attachment(script::Of::Species, {"vanilla:skeleton_soldier"}), watcher, "watcher.luau"));
    for (int i = 0; i < 2; i++) {
        host.Post(Event::EnemySpawned, {
                                           {.name = "species", .value = std::string("vanilla:skeleton_soldier")}
        });
    }
    host.Post(Event::EnemyDefeated, {
                                        {.name = "species", .value = std::string("vanilla:skeleton_soldier")}
    });
    host.Deliver();
    EXPECT_EQ(printed, (std::vector<std::string>{"vanilla:skeleton_soldier\t2"})) << "the spawns' self is the kill's";
    host.Stop(0);
    EXPECT_FALSE(host.Listens(Event::EnemySpawned));
    EXPECT_FALSE(host.Listens(Event::EnemyDefeated));
}

TEST_F(ScriptAttach, AnAttachedScriptsTopLevelSubscribesNothing) {
    const std::string_view eager = R"(
        print(game.events.subscribe("game.runtime.started", function() end))
        local S = {} function S:on_used() end return S
    )";
    ASSERT_TRUE(host.Attach(Attachment(script::Of::Item, {"vanilla:bread"}), eager, "eager.luau"));
    ASSERT_EQ(printed.size(), 1u);
    EXPECT_TRUE(printed[0].starts_with("nil\tan attached script subscribes nothing as it's attached")) << printed[0];
    EXPECT_FALSE(host.Listens(Event::RuntimeStarted));
}

TEST_F(ScriptAttach, TheAttachIsTheGamesOwnHoweverAScriptReachesIt) {
    // debug.info gives a running function: the attach's own, which the script keeps and calls, now and later.
    const std::string_view grabby = R"(
        keep = debug.info(2, "f")
        print("now", pcall(keep))
        local S = {}
        function S:on_used() print("later", pcall(keep)) end
        return S
    )";
    ASSERT_TRUE(host.Attach(Attachment(script::Of::Item, {"vanilla:bread"}), grabby, "grabby.luau"));
    Used("vanilla:bread", "toan");
    host.Deliver();
    ASSERT_EQ(printed.size(), 2u);
    EXPECT_EQ(printed[0], "now\tfalse\tattaching is the game's own") << "not again while it runs";
    EXPECT_EQ(printed[1], "later\tfalse\tattaching is the game's own") << "nor once it's done";
}

TEST_F(ScriptAttach, AScriptPastItsTimeAsItsAttachedAttachesNothing) {
    script::Limits tight = Limits();
    tight.start_ms = 20.0;
    script::Host strict(tight, [](std::string_view, std::string_view) {});
    EXPECT_FALSE(strict.Attach(Attachment(script::Of::Item, {"vanilla:bread"}), "while true do end", "slow.luau"));
    // Nor one that catches the stop and returns its table.
    EXPECT_FALSE(strict.Attach(Attachment(script::Of::Item, {"vanilla:bread"}),
                               "pcall(function() while true do end end) local S = {} function S:on_used() end return S", "sly.luau"));
    EXPECT_FALSE(strict.Listens(Event::ItemUsed));
    EXPECT_GE(Reported("ran past the pack's time this tick"), 1u);
}

TEST_F(ScriptAttach, APackWhoseMainScriptFailedAttachesNothing) {
    EXPECT_FALSE(host.AddPack("pack", "pack/scripts/main.luau", "error('no')", "main.luau"));
    EXPECT_FALSE(host.Attach(Attachment(script::Of::Item, {"vanilla:bread"}), kBread, "a.luau"));
    EXPECT_FALSE(host.Listens(Event::ItemUsed));
}

TEST_F(ScriptAttach, AttachedHandlersBringTheirHooksBridgesAndTakeThemAway) {
    item::Load();
    host.Watch([this](Event event, bool listened) { script::Bridge(host, event, listened); });
    ASSERT_TRUE(host.Attach(Attachment(script::Of::Item, {"vanilla:bread"}), kBread, "a.luau"));
    ASSERT_TRUE(item::ItemUseHook().Active());
    item::ItemUseHook().RunAfter({.item = game::ITEM_BREAD, .source = item::UseSource::Menu, .action = item::UseAction::Use, .character = 3, .weapon = -1});
    host.Deliver();
    EXPECT_EQ(printed, (std::vector<std::string>{"vanilla:bread\t20\ta crumb\truby\t1"}));
    host.Stop(0);
    EXPECT_FALSE(item::ItemUseHook().Active());
}

TEST(ScriptAttachDocuments, ReadFromThePacksAndAttachedAsTheGameStarts) {
    const fs::path dir = datafix::TempDir("script_attach");

    struct Cleanup {
        fs::path dir;

        explicit Cleanup(fs::path made) : dir(std::move(made)) {}

        ~Cleanup() {
            script::Stop();
            platform::datapacks::Clear();
            tags::Clear();
            mod_report::Clear();
            fs::remove_all(dir);
        }

        Cleanup(const Cleanup &) = delete;
        Cleanup &operator=(const Cleanup &) = delete;
    } const cleanup(dir);

    const auto write = [&dir](const std::string &path, std::string_view text) {
        fs::create_directories((dir / "datapacks/pack" / path).parent_path());
        std::ofstream(dir / "datapacks/pack" / path) << text;
    };
    write("scripts/bread.luau", kBread);
    write("gameplay/tags/pack.breads.json", R"({"schema_version": 2, "kind": "tag", "id": "pack:breads", "of": "item", "values": ["vanilla:bread"]})");
    write("gameplay/scripts/pack.bread.json",
          R"({"schema_version": 2, "kind": "script_attach", "id": "pack:bread", "of": "item", "things": ["#pack:breads", "vanilla:cheese"],
              "script": "scripts/bread.luau", "properties": {"line": "warm"}})");
    write("gameplay/scripts/pack.misnamed.json",
          R"({"schema_version": 2, "kind": "script_attach", "id": "pack:other", "of": "item", "things": ["vanilla:bread"], "script": "scripts/bread.luau"})");
    write("gameplay/scripts/pack.unknown.json",
          R"({"schema_version": 2, "kind": "script_attach", "id": "pack:unknown", "of": "item", "things": ["vanilla:no_such"], "script": "scripts/bread.luau"})");
    write("gameplay/scripts/pack.missing.json",
          R"({"schema_version": 2, "kind": "script_attach", "id": "pack:missing", "of": "item", "things": ["vanilla:bread"], "script": "scripts/gone.luau"})");
    write("gameplay/scripts/pack.outside.json",
          R"({"schema_version": 2, "kind": "script_attach", "id": "pack:outside", "of": "town", "things": ["vanilla:norune"], "script": "../bread.luau"})");
    write("gameplay/scripts/pack.main.json",
          R"({"schema_version": 2, "kind": "script_attach", "id": "pack:main", "of": "item", "things": ["vanilla:bread"], "script": "scripts/main.luau"})");
    write("gameplay/scripts/vanilla.taken.json",
          R"({"schema_version": 2, "kind": "script_attach", "id": "vanilla:taken", "of": "item", "things": ["vanilla:bread"], "script": "scripts/bread.luau"})");
    write("gameplay/scripts/pack.castle.json",
          R"({"schema_version": 2, "kind": "script_attach", "id": "pack:castle", "of": "town", "things": ["vanilla:dark_heaven_castle"], "script": "scripts/town.luau"})");
    // A town by its bare name is the town by its ID, as the events name it.
    write("scripts/town.luau", "local Town = {} function Town:on_entered(e) print('entered', self.id) end return Town");
    write("gameplay/scripts/pack.norune.json",
          R"({"schema_version": 2, "kind": "script_attach", "id": "pack:norune", "of": "town", "things": ["norune"], "script": "scripts/town.luau"})");
    std::ofstream(dir / "datapacks/datapacks.json") << R"({"schema_version": 1, "load_order": ["pack"]})";
    fs::create_directories(dir / "data");
    platform::datapacks::Load(dir / "data", {});
    item::Load();
    tags::Load();
    mod_report::Clear();

    std::vector<std::string> printed;
    script::Load([&printed](std::string_view, std::string_view text) { printed.emplace_back(text); });
    const auto reported = [](std::string_view text) {
        return std::ranges::count_if(mod_report::Entries(), [text](const mod_report::Entry &entry) { return entry.message.contains(text); });
    };
    EXPECT_EQ(reported("must be named for its ID"), 1);
    EXPECT_EQ(reported("no item is vanilla:no_such"), 1);
    EXPECT_EQ(reported("the pack has no scripts/gone.luau to attach"), 1);
    EXPECT_EQ(reported("must be a .luau file under the pack's scripts/"), 1);
    EXPECT_EQ(reported("scripts/main.luau is the pack's main script"), 1);
    EXPECT_EQ(reported("vanilla: is the game's own"), 1);
    EXPECT_EQ(reported("vanilla:dark_heaven_castle"), 1) << "no town whose events name it";
    ASSERT_TRUE(script::Listens(Event::ItemUsed));

    item::ItemUseHook().RunAfter({.item = game::ITEM_CHEESE, .source = item::UseSource::Menu, .action = item::UseAction::Use, .character = 0, .weapon = -1});
    item::ItemUseHook().RunAfter({.item = game::ITEM_BREAD, .source = item::UseSource::Menu, .action = item::UseAction::Use, .character = 1, .weapon = -1});
    script::PostSceneEntered(0, -1);
    script::Deliver();
    EXPECT_EQ(printed, (std::vector<std::string>{"vanilla:cheese\t20\twarm\ttoan\t1", "vanilla:bread\t20\twarm\txiao\t1", "entered\tvanilla:norune"}))
        << "the tag's bread, the cheese by its ID, and Norune by its bare name";
}

} // namespace dc::test
