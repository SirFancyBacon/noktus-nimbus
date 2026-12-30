--!strict
local Dungeon: DungeonScript = {}
function Dungeon.on_entered(self: AttachedSelf, event: SceneEnteredEvent)
    print(`reached attached dungeon on_entered {self.id} {event.map}`)
end
function Dungeon.on_generated(self: AttachedSelf, event: DungeonGeneratedEvent)
    print(`reached attached dungeon on_generated {self.id} {event.floor}`)
end
function Dungeon.on_floor_entered(self: AttachedSelf, event: DungeonFloorEnteredEvent)
    print(`reached attached dungeon on_floor_entered {self.id} {event.floor}`)
end
function Dungeon.decide_floor_generating(self: AttachedSelf, fields: DungeonFloorGeneratingFields)
    print(`reached attached dungeon decide_floor_generating {self.id}`)
end
function Dungeon.decide_chest_fill(self: AttachedSelf, fields: DungeonChestFillFields)
    print(`reached attached dungeon decide_chest_fill {self.id}`)
end
function Dungeon.decide_floor_limit(self: AttachedSelf, fields: DungeonFloorLimitFields)
    print(`reached attached dungeon decide_floor_limit {self.id}`)
end
return Dungeon
