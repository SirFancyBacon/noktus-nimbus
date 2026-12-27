--!strict
local Villager: VillagerScript = {}
function Villager.on_talk(self: AttachedSelf, event: NpcTalkEvent)
    print(`reached attached villager on_talk {self.id} {event.reason}`)
end
function Villager.on_event_started(self: AttachedSelf, event: TownEventStartedEvent)
    print(`reached attached villager on_event_started {self.id} {event.program}`)
end
function Villager.decide_talk(self: AttachedSelf, fields: DialogTalkFields)
    print(`reached attached villager decide_talk {self.id}`)
end
function Villager.decide_talk_line(self: AttachedSelf, fields: DialogTalkLineFields)
    print(`reached attached villager decide_talk_line {self.id}`)
end
function Villager.decide_event_start(self: AttachedSelf, fields: TownEventStartFields)
    print(`reached attached villager decide_event_start {self.id}`)
end
return Villager
