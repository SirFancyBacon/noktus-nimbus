--!strict
-- An item's script: each handler an item's script has (docs/SCRIPTING.md, "Scripts attached to things").
local Item: ItemScript = { properties = { greeting = "none" } }
function Item.on_picked_up(self: AttachedSelf, event: ItemPickedUpEvent)
    print(`reached attached item on_picked_up {self.id} {self.greeting} {event.item}`)
end
function Item.on_used(self: AttachedSelf, event: ItemUsedEvent)
    print(`reached attached item on_used {self.id} {event.item}`)
end
return Item
