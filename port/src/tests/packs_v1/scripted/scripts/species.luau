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
function Species.decide_spawn(self: AttachedSelf, fields: EnemySpawnFields)
    print(`reached attached species decide_spawn {self.id}`)
end
function Species.decide_monster_damage(self: AttachedSelf, fields: CombatMonsterDamageFields)
    print(`reached attached species decide_monster_damage {self.id}`)
end
function Species.decide_player_damage(self: AttachedSelf, fields: CombatPlayerDamageFields)
    print(`reached attached species decide_player_damage {self.id}`)
end
function Species.decide_monster_killed(self: AttachedSelf, fields: CombatMonsterKilledFields)
    print(`reached attached species decide_monster_killed {self.id}`)
end
function Species.decide_drops(self: AttachedSelf, fields: EnemyDropsFields)
    print(`reached attached species decide_drops {self.id}`)
end
return Species
