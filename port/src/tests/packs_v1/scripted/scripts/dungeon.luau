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
return Dungeon
