--!strict
-- The mod API's version 1 scripts (port/src/tests/packs_v1/README.md): every call, event and hook 1.0 gives scripts, used as a pack
-- made for 1.0 uses them. Each prints "reached <what>" the first time it's reached; ScriptFixtures checks every name the game
-- declares is reached, and that nothing is reported.

local reached: {[string]: boolean} = {}
local function reach(what: string)
    if not reached[what] then
        reached[what] = true
        print("reached " .. what)
    end
end

-- Every event, by its name and by Jeffie's alias where it has one.
local events = {
    "game.runtime.started", "runtime.started", "game.runtime.stopping", "runtime.stopping", "game.enemy_defeated",
    "game.enemy_spawned", "game.item_picked_up", "game.chest.opened", "game.item_used", "game.npc.talk", "game.town.event_started",
    "game.dungeon.generated", "game.fishing.caught", "game.fishing.lost", "game.scene.left", "game.scene.entered",
    "game.dungeon.floor_entered", "game.time.day_passed", "game.time.period_changed", "game.save.loaded", "game.session.new_game", "game.quest.stage_changed",
    "game.quest.started", "quests.started", "game.enemy_hit", "game.party.active_changed", "game.ui.choice_made", "ui.choice_made",
    "game.georama.piece_placed", "game.save.written", "game.party.joined", "game.georama.part_obtained", "game.dungeon.floor_reached",
    "game.player.knocked_out", "game.world.interior_entered", "game.world.interior_left", "game.player.revived", "game.weapon.broken",
    "game.story_flag_changed", "game.story_value_changed", "game.map_flag_changed", "game.item_given", "game.item_removed",
    "game.shop.closed", "game.player.thirst_changed", "game.dungeon.defeated", "game.dungeon.event_ended",
    "game.weapon.upgraded", "game.weapon.synthesized", "game.town.event_ended", "game.dungeon.back_floor", "game.scene.will_enter",
    "game.dungeon.floor_cleared", "game.georama.part_completed", "game.fishing.exchanged", "game.weapon.abs_gained", "game.shop.sold", "game.weapon.equipped", "game.world.location_changed", "game.money.changed",
    "game.georama.piece_removed", "game.georama.element_changed", "game.georama.atla_collected", "game.player.hit", "game.georama.request_changed", "game.shop.purchased", "game.weapon.built_up",
    "game.dungeon.door_opened", "game.dungeon.door_locked", "game.enemy_downed", "game.enemy_staggered",
    "game.enemy_recovered",
}
for _, name in events do
    local token, why = game.events.subscribe(name, function(payload: {[string]: any})
        assert(type(payload) == "table")
        reach("event " .. name)
    end)
    assert(token, why)
end

-- Every hook a script's handler takes part in. Each sets its outputs back to what they are, which changes nothing but goes through
-- the checks a change does.
local hooks: {[string]: {string}} = {
    ["vanilla:combat.monster_damage"] = {"damage"},
    ["vanilla:combat.enemy_poise"] = {"damage"},
    ["vanilla:player.stamina_cost"] = {"amount"},
    ["vanilla:player.stamina_regen"] = {"gain"},
    ["vanilla:combat.monster_killed"] = {"hp"},
    ["vanilla:combat.player_damage"] = {"damage", "reaction", "refill", "immunity", "stamina_cost", "attacker_poise"},
    ["vanilla:dialog.talk"] = {},
    ["vanilla:dialog.talk_line"] = {"message"},
    ["vanilla:dungeon.chest_fill"] = {"item", "trap"},
    ["vanilla:dungeon.floor_generating"] = {"seed"},
    ["vanilla:dungeon.floor_limit"] = {"limit"},
    ["vanilla:economy.gain"] = {"amount"},
    ["vanilla:economy.spend"] = {"amount"},
    ["vanilla:enemy.drops"] = {"item", "money"},
    ["vanilla:enemy.spawn"] = {"max_hp", "defense", "reward_exp", "reward_money"},
    ["vanilla:fishing.catch"] = {"size", "points"},
    ["vanilla:georama.part_allowed"] = {"allowed"},
    ["vanilla:georama.place"] = {},
    ["vanilla:item.pickup"] = {"item"},
    ["vanilla:item.use"] = {},
    ["vanilla:item.use_amount"] = {"amount"},
    ["vanilla:player.thirst_drain"] = {"drain"},
    ["vanilla:shop.price"] = {"price"},
    ["vanilla:shop.stock"] = {"goods"},
    ["vanilla:town.event_start"] = {"program"},
    ["vanilla:weapon.can_build_up"] = {"allowed"},
    ["vanilla:world.map_jump"] = {"to"},
}
for hook, outputs in hooks do
    local token, why = game.hooks.add(hook, function(fields: {[string]: any})
        for _, output in outputs do
            fields[output] = fields[output]
        end
        reach("hook " .. hook)
    end, {priority = 0})
    assert(token, why)
end

-- Every call: those needing a save from the start of play, where the stub game is walking freely.
game.events.subscribe("game.runtime.started", function()
    local function call(name: string, ...: any): any
        local domain, call_name = string.match(name, "^(%a+)%.([%a_]+)$")
        assert(domain and call_name, name)
        local result, message, code = (game :: any)[domain][call_name](...)
        assert(result ~= nil or code == nil, `{name}: {message} ({code})`)
        reach("call " .. name)
        return result
    end

    local token = call("events.subscribe", "game.time.day_passed", function() end)
    call("events.unsubscribe", token)
    local hook = call("hooks.add", "vanilla:shop.price", function() end)
    call("hooks.remove", hook)
    assert(call("session.get").kind == "story")

    call("economy.get")
    call("economy.add", {amount = 100})
    call("economy.spend", {amount = 40})
    call("items.give", {id = "vanilla:bread", count = 2})
    assert(call("items.count", {id = "vanilla:bread"}).count == 2)
    call("items.remove", {id = "vanilla:bread"})
    call("party.list")
    call("party.active")
    call("party.set_active", {id = "toan"})
    call("characters.get", {id = "toan"})
    call("player.get", {character = "toan"})
    call("player.heal", {amount = 5})
    call("player.set", {water = 10})
    call("player.thirst_set", {restore = 1})
    call("player.status_remove", {status = "poison"})
    assert(call("player.stamina_get").max_stamina == 100)
    assert(call("player.stamina_set", {add = -30}).stamina == 20, "the fixture's gauge of 50, less 30")
    call("weapons.give", {id = "vanilla:weapon_baselard"})
    assert(call("weapons.get", {id = "vanilla:weapon_baselard"}).owned_count == 1)
    call("weapons.durability_set", {id = "vanilla:weapon_baselard", durability = 5})
    call("weapons.abs_add", {id = "vanilla:weapon_baselard", amount = 10})
    call("weapons.stats_set", {id = "vanilla:weapon_baselard", elements = {fire = 5}})
    -- The floor's one monster, held and given back (combat/control.hpp).
    local live = call("enemies.list")
    assert(#live == 1, "the fixture's monster")
    local enemy = live[1].enemy
    local now = call("enemies.get", {enemy = enemy})
    assert(now.species == "vanilla:wednesday" and now.state == "standing")
    -- The same monster as an entity, before anything holds it: read, its stats set, shoved, and found within a sphere.
    assert(call("entities.query").count == 1)
    assert(call("entities.get", enemy).status == "alive")
    assert(call("entities.set_stats", {entity = enemy, max_hp = 40}).stats.hp == 40, "a most alone keeps its share of life")
    assert(call("entities.knockback", {entity = {id = enemy}, direction = {x = 1, z = 0}, speed = 8}).speed == 8)
    assert(call("entities.tint", {entity = enemy, color = {r = 255, g = 60, b = 60}, frames = 30}).frames == 30)
    assert(call("entities.scale_set", {entity = enemy, scale = 1.5}).scale == 1.5)
    assert(call("physics.query", {shape = "sphere", center = {x = 40, y = 0, z = 60}, radius = 1}).count == 1)
    assert(call("combat.damage", {entity = enemy, amount = 3}).queued)
    assert(call("combat.status_add", {entity = enemy, status = "slow", duration_frames = 30}).duration_frames == 30)
    assert(call("effects.burst", {kind = "sparks", position = {x = 40, y = 10, z = 60}, scale = 1.5}).kind == "sparks")
    assert(call("enemies.down", {enemy = enemy}).state == "downed")
    assert(call("enemies.stagger", {enemy = enemy}).state == "staggered")
    local steps: {{motion: string, loop_ticks: number?, speed: number?, end_frame: number?}} =
        {{motion = "idle", loop_ticks = 10}, {motion = "damage_1", speed = 2, end_frame = 5}}
    assert(call("enemies.play", {enemy = enemy, name = "v1_turn", steps = steps, state = "downed", lock_on = "face"}).state == "downed")
    assert(call("enemies.release", {enemy = enemy}).queued, "calls off the hold asked for")
    call("world.get")
    assert(call("api.supports", "items.give").kind == "call")
    assert(#call("api.list") > 0)
    assert(call("world.transition", {id = "vanilla:matataki"}).context == "town")
    assert(#call("shops.get", {id = "vanilla:gaffer"}).items > 0)
    call("dungeons.get", {id = "vanilla:divine_beast_cave"})
    call("dungeons.set_seed", {})
    assert(call("dungeons.set_modifiers", {chests = 20}).chests == 20)
    assert(call("dungeons.set_modifiers", {}).chests == 0, "{} takes the pack's away")
    assert(call("dungeons.set_layout", {rooms = 5}).rooms == 5)
    assert(call("dungeons.set_layout", {}).rooms == "native")
    call("save.slot_id")
    call("quests.start", {id = "v1_scripted:errand"})
    assert(call("quests.advance", {id = "v1_scripted:errand", objective = "found", amount = 3}).status == "completed")
    assert(call("quests.get", {id = "v1_scripted:errand"}).stage == "done")
    call("audio.se_play", {se = 20})
    assert(call("ui.notify", {message = "Version 1 scripts are running"}).queued)
    assert(call("render.bar_register", {id = "errand", label = "Errand", current = 1, max = 3}).percent == 33)
    assert(call("render.layer_register", {id = "errand_note", text = "Version 1 HUD line"}).status == "registered")
    assert(call("ui.hud_set", {values = {found = 3}}).set == 1)
    assert(call("render.layer_remove", {id = "errand_note"}).removed)
    assert(call("render.bar_remove", {id = "errand"}).removed)
    assert(call("input.bind", {id = "errand_key", keys = {"F9"}, label = "Errand"}).context == "default")
    assert(call("input.state", {id = "errand_key"}).down == false)
    assert(call("input.consume", {id = "errand_key"}).pressed == false)
    assert(call("input.axis", {axis = "left_x"}).value == 0)
    local errand_context = call("input.context_push", {id = "errand_menu"})
    assert(call("input.context_get").active == errand_context.id)
    call("input.context_pop", {token = errand_context.token})
    assert(call("input.unbind", {id = "errand_key"}).removed)
    assert(call("ui.choice_open", {id = "errand_road", title = "Version 1 question", options = {{title = "Yes"}, {title = "No", lines = {{text = "Later", tone = "dim"}}}}}).id == "errand_road")
    assert(call("ui.choice_close").closed)
    -- A boss's card shows in a dungeon only: in town it's refused, the call still there.
    local card, _, card_code = (game :: any).ui.boss_card({kicker = "Version 1", name = "Errand Keeper", epithet = "of the fixture"})
    assert(card ~= nil or card_code == "failed")
    reach("call ui.boss_card")
    call("world.story_flag_set", {id = 10, value = true})
    assert(call("world.story_flag_get", {id = 10}).value == true)
    call("world.map_flag_set", {map_id = 0, flag_id = 1, value = true})
    assert(call("world.map_flag_get", {map_id = 0, flag_id = 1}).value == true)
    call("world.number_set", {slot = 3, value = 7})
    assert(call("world.number_get", {slot = 3}).value == 7)

    call("save.set", "visits", 1)
    assert(call("save.get", "visits") == 1)
    assert(call("save.version") == 0)
    call("save.migrate", {from_version = 0, to_version = 1, set = {visits = 2}, delete = {"old"}})
    call("save.profile_set", "runs", 1)
    assert(call("save.profile_get", "runs") == 1)

    -- The last: what comes after a wait runs a tick later.
    call("runtime.wait", 1)
    reach("waited")
end)
