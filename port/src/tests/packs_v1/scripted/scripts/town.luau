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
function Town.decide_talk(self: AttachedSelf, fields: DialogTalkFields)
    print(`reached attached town decide_talk {self.id}`)
end
function Town.decide_talk_line(self: AttachedSelf, fields: DialogTalkLineFields)
    print(`reached attached town decide_talk_line {self.id}`)
end
function Town.decide_event_start(self: AttachedSelf, fields: TownEventStartFields)
    print(`reached attached town decide_event_start {self.id}`)
end
function Town.decide_place(self: AttachedSelf, fields: GeoramaPlaceFields)
    print(`reached attached town decide_place {self.id}`)
end
function Town.decide_part_allowed(self: AttachedSelf, fields: GeoramaPartAllowedFields)
    print(`reached attached town decide_part_allowed {self.id}`)
end
return Town
