--!strict
-- Attached to many things of every kind: each thing's own self, its events routed to it.
local Watcher = {}
Watcher.properties = { weight = 1 }
local function note(self: AttachedSelf, what: string)
    self.seen = (self.seen or 0) + self.weight
    self.last = what
end
function Watcher.on_picked_up(self: AttachedSelf, event: ItemPickedUpEvent) note(self, event.source) end
function Watcher.on_used(self: AttachedSelf, event: ItemUsedEvent) note(self, event.action) end
function Watcher.on_spawned(self: AttachedSelf, event: EnemySpawnedEvent) note(self, event.source) end
function Watcher.on_hit(self: AttachedSelf, event: EnemyHitEvent) note(self, event.element) end
function Watcher.on_defeated(self: AttachedSelf, event: EnemyDefeatedEvent) note(self, event.cause) end
function Watcher.on_entered(self: AttachedSelf, event: SceneEnteredEvent) note(self, event.context) end
function Watcher.on_generated(self: AttachedSelf, event: DungeonGeneratedEvent) note(self, event.side) end
function Watcher.on_floor_entered(self: AttachedSelf, event: DungeonFloorEnteredEvent) note(self, event.dungeon) end
function Watcher.on_talk(self: AttachedSelf, event: NpcTalkEvent) note(self, event.reason) end
function Watcher.on_event_started(self: AttachedSelf, event: TownEventStartedEvent) note(self, event.reason) end
function Watcher.on_caught(self: AttachedSelf, event: FishingCaughtEvent) note(self, event.time) end
function Watcher.on_lost(self: AttachedSelf, event: FishingLostEvent) note(self, event.cause) end
return Watcher
