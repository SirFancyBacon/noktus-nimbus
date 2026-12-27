--!strict
local Species: SpeciesScript = {}
function Species.on_spawned(self: AttachedSelf, event: EnemySpawnedEvent)
    self.spawned = true
    print(`reached attached species on_spawned {self.id} {event.species}`)
end
function Species.on_hit(self: AttachedSelf, event: EnemyHitEvent)
    print(`reached attached species on_hit {self.id} {event.damage}`)
end
function Species.on_defeated(self: AttachedSelf, event: EnemyDefeatedEvent)
    print(`reached attached species on_defeated {self.id} {self.spawned} {event.overkill}`)
end
return Species
