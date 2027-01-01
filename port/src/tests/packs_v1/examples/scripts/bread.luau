-- scripts/bread.luau, in a pack
local Bread = {}

-- The properties the script declares, with their defaults, whose types they fix: number, string or true/false.
Bread.properties = { heal = 20 }

-- A handler: the thing's event, called on its self with the event's payload.
function Bread:on_used(event)
    game.player.heal({ amount = self.heal, character = event.character })
end

-- A decide_ handler: a decision about the thing, called on its self with the hook's fields as the game decides.
function Bread:decide_price(fields: ShopPriceFields)
    if fields.side == "sell" then
        fields.price = fields.price * 2
    end
end

return Bread
