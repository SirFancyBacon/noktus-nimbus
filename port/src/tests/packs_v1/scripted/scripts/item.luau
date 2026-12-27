--!strict
-- An item's script: each handler an item's script has (docs/SCRIPTING.md, "Scripts attached to things").
local Item: ItemScript = { properties = { greeting = "none" } }
function Item.on_picked_up(self: AttachedSelf, event: ItemPickedUpEvent)
    print(`reached attached item on_picked_up {self.id} {self.greeting} {event.item}`)
end
function Item.on_used(self: AttachedSelf, event: ItemUsedEvent)
    print(`reached attached item on_used {self.id} {event.item}`)
end
function Item.decide_pickup(self: AttachedSelf, fields: ItemPickupFields)
    print(`reached attached item decide_pickup {self.id}`)
end
function Item.decide_use(self: AttachedSelf, fields: ItemUseFields)
    print(`reached attached item decide_use {self.id}`)
end
function Item.decide_use_amount(self: AttachedSelf, fields: ItemUseAmountFields)
    print(`reached attached item decide_use_amount {self.id}`)
end
function Item.decide_price(self: AttachedSelf, fields: ShopPriceFields)
    print(`reached attached item decide_price {self.id}`)
end
return Item
