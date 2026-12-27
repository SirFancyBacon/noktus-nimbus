--!strict
local Town: TownScript = {}
function Town.on_entered(self: AttachedSelf, event: SceneEnteredEvent)
    print(`reached attached town on_entered {self.id} {event.map}`)
end
function Town.on_talk(self: AttachedSelf, event: NpcTalkEvent)
    print(`reached attached town on_talk {self.id} {event.villager}`)
end
function Town.on_event_started(self: AttachedSelf, event: TownEventStartedEvent)
    print(`reached attached town on_event_started {self.id} {event.program}`)
end
return Town
