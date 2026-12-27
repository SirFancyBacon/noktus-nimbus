--!strict
local Fish: FishScript = {}
function Fish.on_caught(self: AttachedSelf, event: FishingCaughtEvent)
    print(`reached attached fish on_caught {self.id} {event.size}`)
end
function Fish.on_lost(self: AttachedSelf, event: FishingLostEvent)
    print(`reached attached fish on_lost {self.id} {event.cause}`)
end
return Fish
