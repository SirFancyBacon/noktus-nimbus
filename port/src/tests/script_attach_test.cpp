#include <gtest/gtest.h>

#include <filesystem>
#include <format>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>

#include "dialog/hooks.hpp"
#include "hooks/hooks.hpp"
#include "item/hooks.hpp"
#include "item/host.hpp"
#include "itemdata.hpp"
#include "platform/datapacks.hpp"
#include "platform/mod_report.hpp"
#include "script/attach.hpp"
#include "script/bridges.hpp"
#include "script/host.hpp"
#include "shop/hooks.hpp"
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
        // A hook handler's too, so a test under a loaded machine isn't switched off for time (the tight host below checks that).
        limits.hook_ms = 60000.0;
        limits.hook_tick_ms = 60000.0;
        return limits;
    }

    void SetUp() override {
        mod_report::Clear();
        item::Load(); // the game's items, whose IDs the hooks give: a test alone in its process has none yet
    }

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
    EXPECT_EQ(Reported("has none of the handlers its things get (on_picked_up, on_used, decide_pickup, decide_use, decide_use_amount, decide_price)"), 1u) << "on_defeated is a species' handler";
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

TEST_F(ScriptAttach, ADecideHandlerTakesPartInItsOwnThingsDecisions) {
    ASSERT_TRUE(host.Attach(Attachment(script::Of::Item, {
                                                             "vanilla:bread"
    },
                                       {{.name = "factor", .value = 3.0}}),
                            R"(
        local Item = {}
        Item.properties = { factor = 1 }
        function Item:decide_price(fields)
            print(self.id, fields.side, fields.price)
            fields.price = fields.price * self.factor
        end
        return Item
    )",
                            "item.luau"));
    shop::ShopPrice bread{.shop = "pack:shop", .item = game::ITEM_BREAD, .price = 30};
    shop::ShopPriceHook().Run(bread);
    shop::ShopPrice cheese{.shop = "pack:shop", .item = game::ITEM_CHEESE, .price = 30};
    shop::ShopPriceHook().Run(cheese);
    EXPECT_EQ(bread.price, 90);
    EXPECT_EQ(cheese.price, 30) << "the cheese has no script";
    EXPECT_EQ(printed, (std::vector<std::string>{"vanilla:bread\tbuy\t30"}));
}

TEST_F(ScriptAttach, AVillagerIsTheirTownAndTheirNumber) {
    ASSERT_TRUE(host.Attach(Attachment(script::Of::Villager, {"vanilla:norune/1"}), R"(
        local V = {}
        function V:on_talk(e) print("heard", self.id, e.villager) end
        function V:decide_talk_line(fields) fields.message = 7 end
        return V
    )",
                            "villager.luau"));
    for (const std::int64_t villager : {1, 2}) {
        host.Post(Event::NpcTalk, {
                                      {.name = "town",     .value = std::string("vanilla:norune")},
                                      {.name = "villager", .value = villager                     },
        });
    }
    host.Post(Event::NpcTalk, {
                                  {.name = "town",     .value = std::string("vanilla:matataki")},
                                  {.name = "villager", .value = std::int64_t{1}                },
    });
    host.Deliver();
    EXPECT_EQ(printed, (std::vector<std::string>{"heard\tvanilla:norune/1\t1"}));
    dialog::TalkLine theirs{.town = 0, .villager = 1, .message = 3};
    dialog::TalkLineHook().Run(theirs);
    dialog::TalkLine neighbour{.town = 0, .villager = 2, .message = 3};
    dialog::TalkLineHook().Run(neighbour);
    dialog::TalkLine elsewhere{.town = 1, .villager = 1, .message = 3};
    dialog::TalkLineHook().Run(elsewhere);
    EXPECT_EQ(theirs.message, 7);
    EXPECT_EQ(neighbour.message, 3);
    EXPECT_EQ(elsewhere.message, 3);
}

TEST_F(ScriptAttach, ADecideHandlerThatFailsIsSwitchedOffForItsThingAlone) {
    ASSERT_TRUE(host.Attach(Attachment(script::Of::Item, {"vanilla:bread", "vanilla:cheese"}), R"(
        local Item = {}
        function Item:decide_price(fields)
            print(self.id)
            if self.id == "vanilla:bread" then error("broken") end
            fields.price += 1
        end
        return Item
    )",
                            "item.luau"));
    for (int run = 0; run < 2; run++) {
        shop::ShopPrice bread{.shop = "pack:shop", .item = game::ITEM_BREAD, .price = 30};
        shop::ShopPriceHook().Run(bread);
        shop::ShopPrice cheese{.shop = "pack:shop", .item = game::ITEM_CHEESE, .price = 30};
        shop::ShopPriceHook().Run(cheese);
        EXPECT_EQ(bread.price, 30);
        EXPECT_EQ(cheese.price, 31) << "the cheese's goes on";
    }
    EXPECT_EQ(Reported("its decide_price for vanilla:bread on vanilla:shop.price is switched off for the session"), 1u);
    EXPECT_EQ(printed, (std::vector<std::string>{"vanilla:bread", "vanilla:cheese", "vanilla:cheese"})) << "switched off, the bread's doesn't run again";
}

TEST_F(ScriptAttach, WhatTheHookRefusesSwitchesOffTheDecisionThatLeftIt) {
    ASSERT_TRUE(host.Attach(Attachment(script::Of::Item, {"vanilla:bread"}), R"(
        local Item = {}
        function Item:decide_price(fields) print("deciding") fields.price = 0/0 end
        return Item
    )",
                            "item.luau"));
    for (int run = 0; run < 2; run++) {
        shop::ShopPrice bread{.shop = "pack:shop", .item = game::ITEM_BREAD, .price = 30};
        shop::ShopPriceHook().Run(bread);
        EXPECT_EQ(bread.price, 30);
    }
    EXPECT_EQ(printed.size(), 1u) << "switched off after the first";
    EXPECT_EQ(Reported("its decide_price for vanilla:bread on vanilla:shop.price is switched off for the session"), 1u);
}

TEST_F(ScriptAttach, OnlyTheDecisionThatLeftWhatTheHookRefusedIsSwitchedOff) {
    script::Attachment doubles = Attachment(script::Of::Item, {"vanilla:bread"});
    doubles.id = "pack:doubles";
    doubles.script = "scripts/doubles.luau";
    ASSERT_TRUE(host.Attach(doubles, "local I = {} function I:decide_price(f) f.price = f.price * 2 end return I", "doubles.luau"));
    script::Attachment breaks = Attachment(script::Of::Item, {"vanilla:bread"});
    breaks.id = "pack:breaks";
    breaks.script = "scripts/breaks.luau";
    ASSERT_TRUE(host.Attach(breaks, "local I = {} function I:decide_price(f) f.price = 0/0 end return I", "breaks.luau"));
    shop::ShopPrice first{.shop = "pack:shop", .item = game::ITEM_BREAD, .price = 30};
    shop::ShopPriceHook().Run(first);
    EXPECT_EQ(first.price, 30) << "as for any handler the hook refuses, nothing the run left is kept";
    EXPECT_EQ(Reported("is switched off"), 1u) << "the one that left the price the hook refused, not the one before it";
    shop::ShopPrice second{.shop = "pack:shop", .item = game::ITEM_BREAD, .price = 30};
    shop::ShopPriceHook().Run(second);
    EXPECT_EQ(second.price, 60) << "the first goes on";
}

TEST_F(ScriptAttach, AVillagersDecisionCancelsTheirTalk) {
    ASSERT_TRUE(host.Attach(Attachment(script::Of::Villager, {"vanilla:norune/1"}),
                            "local V = {} function V:decide_talk(f) f.cancelled = true end return V", "villager.luau"));
    dialog::Talk theirs{.town = 0, .villager = 1};
    dialog::TalkHook().RunBefore(theirs);
    dialog::Talk neighbour{.town = 0, .villager = 2};
    dialog::TalkHook().RunBefore(neighbour);
    EXPECT_TRUE(theirs.cancelled);
    EXPECT_FALSE(neighbour.cancelled);
}

TEST_F(ScriptAttach, APackSuspendedAsItDecidesIsLeftAlone) {
    script::Limits tight = Limits();
    tight.hook_ms = 5.0;
    tight.overruns = 1;
    script::Host other(tight, [this](std::string_view, std::string_view text) { printed.emplace_back(text); });
    ASSERT_TRUE(other.Attach(Attachment(script::Of::Item, {"vanilla:bread", "vanilla:cheese"}), R"(
        local Item = {}
        function Item:decide_price(fields)
            print(self.id)
            while true do end
        end
        return Item
    )",
                             "item.luau"));
    shop::ShopPrice bread{.shop = "pack:shop", .item = game::ITEM_BREAD, .price = 30};
    shop::ShopPriceHook().Run(bread);
    EXPECT_EQ(bread.price, 30);
    EXPECT_FALSE(other.Running("pack")) << "suspended by its overrun, mid-run";
    shop::ShopPrice cheese{.shop = "pack:shop", .item = game::ITEM_CHEESE, .price = 30};
    shop::ShopPriceHook().Run(cheese);
    EXPECT_EQ(cheese.price, 30);
    EXPECT_EQ(printed, (std::vector<std::string>{"vanilla:bread"})) << "nothing more runs for the suspended pack";
    EXPECT_FALSE(shop::ShopPriceHook().Active());
}

TEST_F(ScriptAttach, ABridgeWhoseDecisionsAreAllOffIsGoneFromTheHook) {
    ASSERT_TRUE(host.Attach(Attachment(script::Of::Item, {"vanilla:bread"}), "local I = {} function I:decide_price(f) error('no') end return I", "item.luau"));
    EXPECT_TRUE(shop::ShopPriceHook().Active());
    shop::ShopPrice bread{.shop = "pack:shop", .item = game::ITEM_BREAD, .price = 30};
    shop::ShopPriceHook().Run(bread);
    EXPECT_FALSE(shop::ShopPriceHook().Active());
}

TEST_F(ScriptAttach, AnAttachAfterABridgeIsGoneMakesANewOne) {
    ASSERT_TRUE(host.Attach(Attachment(script::Of::Item, {"vanilla:bread"}), "local I = {} function I:decide_price(f) error('no') end return I", "item.luau"));
    shop::ShopPrice bread{.shop = "pack:shop", .item = game::ITEM_BREAD, .price = 30};
    shop::ShopPriceHook().Run(bread);
    ASSERT_FALSE(shop::ShopPriceHook().Active());
    script::Attachment later = Attachment(script::Of::Item, {"vanilla:cheese"});
    later.id = "pack:later";
    later.script = "scripts/later.luau";
    ASSERT_TRUE(host.Attach(later, "local I = {} function I:decide_price(f) f.price = 1 end return I", "later.luau"));
    shop::ShopPrice cheese{.shop = "pack:shop", .item = game::ITEM_CHEESE, .price = 30};
    shop::ShopPriceHook().Run(cheese);
    EXPECT_EQ(cheese.price, 1);
}

TEST_F(ScriptAttach, AStoppedHostsDecisionsAreGone) {
    {
        script::Host other(Limits(), [this](std::string_view, std::string_view text) { printed.emplace_back(text); });
        ASSERT_TRUE(other.Attach(Attachment(script::Of::Item, {"vanilla:bread"}), R"(
            local Item = {}
            function Item:decide_price(fields) fields.price = 1 end
            return Item
        )",
                                 "item.luau"));
        other.Stop(0);
    }
    shop::ShopPrice bread{.shop = "pack:shop", .item = game::ITEM_BREAD, .price = 30};
    shop::ShopPriceHook().Run(bread);
    EXPECT_EQ(bread.price, 30);
    EXPECT_FALSE(shop::ShopPriceHook().Active());
}

TEST(ScriptAttachDecisions, EachIsOnAHookThatTakesScriptsRoutedByItsFields) {
    for (const script::AttachDecision &decision : script::AttachDecisions()) {
        SCOPED_TRACE(decision.name);
        const hooks::Hook *hook = hooks::Find(decision.hook);
        ASSERT_NE(hook, nullptr);
        EXPECT_TRUE(hook->TakesScripts());
        EXPECT_TRUE(decision.name == std::format("decide_{}", decision.hook.substr(decision.hook.rfind('.') + 1))) << "decide_ and the hook's name";
        const std::vector<hooks::ScriptField> fields = hook->ScriptFields();
        const auto                            routed = std::ranges::find(fields, decision.routed_by, &hooks::ScriptField::name);
        ASSERT_NE(routed, fields.end());
        EXPECT_EQ(routed->type, "string");
        if (!decision.also_by.empty()) {
            const auto second = std::ranges::find(fields, decision.also_by, &hooks::ScriptField::name);
            ASSERT_NE(second, fields.end());
            EXPECT_EQ(second->type, "number");
        }
    }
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
    write("scripts/villager.luau", "local V = {} function V:on_talk(e) print('talk', self.id, e.villager) end return V");
    write("gameplay/scripts/pack.villager.json",
          R"({"schema_version": 2, "kind": "script_attach", "id": "pack:villager", "of": "villager", "things": ["norune/1", "vanilla:matataki/15"], "script": "scripts/villager.luau"})");
    write("gameplay/scripts/pack.past.json",
          R"({"schema_version": 2, "kind": "script_attach", "id": "pack:past", "of": "villager", "things": ["vanilla:norune/16"], "script": "scripts/villager.luau"})");
    write("gameplay/scripts/pack.bare.json",
          R"({"schema_version": 2, "kind": "script_attach", "id": "pack:bare", "of": "villager", "things": ["vanilla:norune"], "script": "scripts/villager.luau"})");
    write("gameplay/scripts/pack.word.json",
          R"({"schema_version": 2, "kind": "script_attach", "id": "pack:word", "of": "villager", "things": ["vanilla:norune/macho"], "script": "scripts/villager.luau"})");
    write("gameplay/scripts/pack.norune.json",
          R"({"schema_version": 2, "kind": "script_attach", "id": "pack:norune", "of": "town", "things": ["norune"], "script": "scripts/town.luau"})");
    // Monster species as tags name them too: "monster" is "species", and a tag of either kind serves.
    write("scripts/bat.luau", "local Bat = {} function Bat:on_spawned(e) end return Bat");
    write("gameplay/tags/pack.bats.json", R"({"schema_version": 2, "kind": "tag", "id": "pack:bats", "of": "species", "values": ["vanilla:cave_bat"]})");
    write("gameplay/scripts/pack.bats.json",
          R"({"schema_version": 2, "kind": "script_attach", "id": "pack:bats", "of": "monster", "things": ["#pack:bats"], "script": "scripts/bat.luau"})");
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
    EXPECT_EQ(reported("vanilla:norune/16 is no villager"), 1);
    EXPECT_EQ(reported("vanilla:norune is no villager"), 1);
    EXPECT_EQ(reported("vanilla:norune/macho is no villager"), 1);
    EXPECT_EQ(reported("pack:bats"), 0) << "of monster, things a tag of species";
    const std::vector<script::Attachment> attachments = script::ReadAttachments();
    const auto bats = std::ranges::find(attachments, std::string("pack:bats"), &script::Attachment::id);
    ASSERT_NE(bats, attachments.end());
    EXPECT_EQ(bats->of, script::Of::Species);
    EXPECT_EQ(bats->things, std::vector<std::string>{"vanilla:cave_bat"});
    ASSERT_TRUE(script::Listens(Event::ItemUsed));

    item::ItemUseHook().RunAfter({.item = game::ITEM_CHEESE, .source = item::UseSource::Menu, .action = item::UseAction::Use, .character = 0, .weapon = -1});
    item::ItemUseHook().RunAfter({.item = game::ITEM_BREAD, .source = item::UseSource::Menu, .action = item::UseAction::Use, .character = 1, .weapon = -1});
    script::PostSceneEntered(0, -1);
    dialog::TalkHook().RunAfter({.town = 0, .villager = 1});
    dialog::TalkHook().RunAfter({.town = 0, .villager = 15});
    dialog::TalkHook().RunAfter({.town = 1, .villager = 15});
    script::Deliver();
    EXPECT_EQ(printed, (std::vector<std::string>{"vanilla:cheese\t20\twarm\ttoan\t1", "vanilla:bread\t20\twarm\txiao\t1", "entered\tvanilla:norune",
                                                 "talk\tvanilla:norune/1\t1", "talk\tvanilla:matataki/15\t15"}))
        << "the tag's bread, the cheese by its ID, Norune by its bare name, and each villager by their town and number";
}

} // namespace dc::test
