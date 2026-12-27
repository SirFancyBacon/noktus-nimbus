--!strict
-- The performance baseline's script stress pack (tools/harness/README.md, "Baseline"): what a heavy scripted pack does, so the cost of
-- scripts in play is measured, not guessed. It listens to every event, takes part in every hook a script can, keeps state in the save
-- and does a steady amount of work every tick. It changes nothing the player would see: every output is set back to what it was.

-- The steady work each tick: as a pack simulating something of its own (a market, a schedule) would.
local WORK_PER_TICK = 400

local counts: {[string]: number} = {}
local function count(name: string)
    counts[name] = (counts[name] or 0) + 1
end

local events = {
    "game.runtime.started", "game.enemy_defeated", "game.enemy_spawned", "game.item_picked_up", "game.chest.opened", "game.item_used",
    "game.npc.talk", "game.town.event_started", "game.dungeon.generated", "game.fishing.caught", "game.fishing.lost", "game.scene.left",
    "game.scene.entered", "game.dungeon.floor_entered", "game.time.day_passed", "game.save.loaded", "game.session.new_game",
    "game.quest.stage_changed", "game.quest.started", "game.enemy_hit", "game.party.active_changed",
}
for _, name in events do
    -- Two subscriptions each, as two features of one pack would have.
    for copy = 1, 2 do
        game.events.subscribe(name, function(payload: {[string]: any})
            local keys = 0
            for key, value in payload do
                if type(value) == "string" then
                    keys += #value
                else
                    keys += 1
                end
            end
            count(`{name}:{copy}:{keys > 0}`)
        end)
    end
end

-- A multiplier a pack might keep per species, per item: looked up on every decision.
local scale: {[string]: number} = {}
for i = 1, 200 do
    scale[`vanilla:thing_{i}`] = 1 + i / 1000
end
local function factor(id: string): number
    return scale[id] or 1
end

local hooks: {[string]: {string}} = {
    ["vanilla:combat.monster_damage"] = {"damage"},
    ["vanilla:combat.player_damage"] = {"damage"},
    ["vanilla:dialog.talk_line"] = {"message"},
    ["vanilla:dungeon.chest_fill"] = {"item", "trap"},
    ["vanilla:dungeon.floor_generating"] = {"seed"},
    ["vanilla:enemy.drops"] = {"item", "money"},
    ["vanilla:item.use_amount"] = {"amount"},
    ["vanilla:shop.price"] = {"price"},
    ["vanilla:shop.stock"] = {"goods"},
    ["vanilla:combat.monster_killed"] = {"hp"},
    ["vanilla:dialog.talk"] = {},
    ["vanilla:enemy.spawn"] = {"max_hp", "defense"},
    ["vanilla:fishing.catch"] = {"size", "points"},
    ["vanilla:item.pickup"] = {"item"},
    ["vanilla:item.use"] = {},
    ["vanilla:town.event_start"] = {"program"},
    ["vanilla:world.map_jump"] = {"to"},
}
for hook, outputs in hooks do
    game.hooks.add(hook, function(fields: {[string]: any})
        local weight = factor(tostring(fields.species or fields.item or "none"))
        for _, output in outputs do
            local value = fields[output]
            if type(value) == "number" then
                -- Worked out and set back: what a real change costs, with nothing changed.
                fields[output] = (value * weight) / weight
            else
                fields[output] = value
            end
        end
        count(hook)
    end)
end

-- The steady work, every tick from the start of play, with the reads a pack makes to decide what to do.
game.events.subscribe("game.runtime.started", function()
    local ledger: {number} = table.create(64, 0)
    local tick = 0
    while true do
        tick += 1
        local player = game.player.get()
        local where = game.world.get()
        local total = 0
        for i = 1, WORK_PER_TICK do
            local slot = (i % 64) + 1
            ledger[slot] = (ledger[slot] * 31 + i + tick) % 100003
            total += ledger[slot]
        end
        if player and where and tick % 600 == 0 then
            game.save.set("stress", {tick = tick, total = total, hp = player.hp, context = where.context})
        end
        game.runtime.wait(1)
    end
end)
