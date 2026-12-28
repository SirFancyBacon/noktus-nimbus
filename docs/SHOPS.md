# Shops

What the item shops sell, as documents packs change (`port/src/shop/stock.cpp`). The town scripts still choose which list a
shopkeeper opens, by its number, as retail does (Odd Gaffer sells a shorter list while his back hurts). The list holds what
is sold. Storage (shops 100 to 105) isn't part of this.

## The game's shops

Eighteen lists, each with an ID and its keeper's:

| `shop_no` | ID | Keeper (`vanilla:keeper/...`) | Where | Sells |
|---|---|---|---|---|
| 13 | `vanilla:gaffer_early` | `gaffer`, Odd Gaffer while his back hurts | Norune | 9 basics |
| 0 | `vanilla:gaffer` | `gaffer`, Odd Gaffer | Norune | 20 |
| 14 | `vanilla:mustache_early` | `mustache`, Mr. Mustache | Matataki | 13, no baits or sword |
| 1 | `vanilla:mustache` | `mustache` | Matataki | 16, Mimi, Prickly and the Wise Owl Sword among them |
| 2 | `vanilla:ruty` | `ruty`, Ruty | Queens | fish, ice, water |
| 3 to 6 | `vanilla:suzy_1` to `vanilla:suzy_4` | `suzy`, Suzy | Queens | drinks, each with other attachments |
| 7 | `vanilla:lana` | `lana`, Lana | Queens | fruit, powders |
| 8 | `vanilla:jack` | `jack`, Jack | Queens | weapons, powders |
| 12 | `vanilla:joker` | `joker`, Joker | Queens | gems, attachments |
| 15 | `vanilla:queens_harbour` | `queens_harbour`, a young man in a turban | Queens' harbour | general goods |
| 11 | `vanilla:fairy_king` | `fairy_king`, the Fairy King, at Queens' villager 9's | Queens | general goods |
| 16 | `vanilla:fairy_king_gems` | `fairy_king` | | gems |
| 17 | `vanilla:fairy_king_attachments` | `fairy_king` | | attachments |
| 9 | `vanilla:brooke` | `brooke`, Brooke | Muska Lacka | general goods, the Jackal and Snail |
| 10 | `vanilla:ledan` | `ledan`, Ledan | Yellow Drops | general goods |

`gameplay/shops/stock.json` (kind `shop_stock`) holds them, written from the compiled lists (`--export-gameplay`) and loading
back to them as they are. A shop's `shop` and `keeper` there are its number's. Retail's one rule in code about goods (`ShopSpecialFunc`: list 1 drops item 5 while Toan owns it)
never fires, since goods are always item 81 or above, so the Wise Owl Sword can be bought again and again, as on the disc.

## Changing them

Each pack's `gameplay/shops/shops.patch.json` (kind `shop_patch`, the name Jeffie's API gives it) applies over the stock, the
lowest priority's first. A row names a `shop`, by ID or number, or a `keeper`, meaning every list of that keeper's, and gives
its `items`:

```json
{ "schema_version": 2, "kind": "shop_patch", "shops": [
  { "keeper": "vanilla:keeper/mustache", "items": { "add": [
      "mypack:frost_blade",
      { "item": "mypack:owl_charm", "when": { "floor_reached": { "dungeon": "vanilla:wise_owl_forest", "floor": 8 } } },
      { "item": "mypack:lucky_bait", "price": 40 },
      "#mypack:snacks" ],
    "remove": ["vanilla:soap"] } },
  { "shop": "vanilla:lana", "items": ["vanilla:throbbing_cherry", "vanilla:gooey_peach"] } ] }
```

- **A list replaces the goods,** keeping every pack's additions after them, so one pack rotating a shop and another adding to
  it both work. A pack replacing goods another pack replaced or took from is a conflict in the mod report; the later wins.
- **`add`** puts its entries after the goods, never a conflict. **`remove`** takes away every copy of each item it names
  (tags as their items), the packs' additions too, as every patch's `remove` does (docs/DOCUMENTS.md, "Patches").
- **Repeats are kept:** a good listed twice takes two cells, as Ruty's three Flapping Fish do.
- **An entry** is an item's ID (a bag item, weapon or attachment, the game's or a pack's) or a tag of items (`#...`, each of
  its items), or an object with `item` and any of:
  - `when`: sold only while it holds, in the quests' conditions (docs/DOCUMENTS.md, "Conditions");
  - `price`: its buying price in this shop, 0 to 32767, for every cell of that item there (the first entry giving one
    sets it); without it, the item's own (`prices.json`). The selling price is always the item's own;
  - `once`: sold only while the party doesn't carry one, as a quest's `has_item` counts it. A single deal can still take
    several, since a cell never runs out.

  The conditions are checked as the shop opens and again after each deal settled on the board, when the screen reads its
  list again (retail's `IncludeBuyItem2`), so a `once` good leaves the board after such a deal. A quick buy, made without
  the board, leaves it there until the next deal or visit.
- **At most 60** goods a shop, additions and entries with conditions counted. A patch leaving more is refused whole, as one
  naming a shop or keeper there isn't.
- **The board grows** for a shop selling more than retail's 20 (`ShopBoardCells`, `game/shop.cpp`): its goods and ten cells more
  for what the player sells, in rows of five, scrolling as retail's does. A shop of 20 or fewer has retail's 30 cells, as it
  looked. Read again after a deal, a board may grow or shrink.
- **An item no loaded item has** is reported and left out, so a pack can add another pack's item without depending on it.

## A pack's own shop

A row naming an ID outside `vanilla:` that no shop has, with its `items` as a list, makes that shop (a pack's own namespace
is the one to use). A quest opens
it with `open_shop`'s `stock` in place of `goods` (docs/QUEST_FRAMEWORK.md, section 5), and other packs can add to it as to
the game's:

```json
{ "open_shop": { "look_of_shop": 2, "keeper": "speaker", "stock": "mypack:herb_stall" } }
```

A shop selling a stock sells as the game's shops do: its list read again after each deal settled on the board, a pack's custom
items at their own price or the entry's.

## How it works

`shop::LoadStock` reads the stock and the patches at start-up, after the items and the tags. Whenever the screen fills its
board (as the shop opens and after each deal settled on it), `GetItemShopList` asks `shop::BeginVisit` for what it sells now; the entries' prices hold until the shop closes (`shop::VisitPrice`, read by the
screen's `GetItemMoney`; `CommonShopLoop` ends the visit). Shop numbers 18 to 20, which `ShopNoInput` lets through and retail
read past its lists for, sell shop 0's. Before the board takes the list, handlers of `vanilla:shop.stock` may change it
(docs/HOOKS.md): the game's own code, and scripts' handlers, which see the goods as a list of `{item, price}` (docs/SCRIPTING.md,
"Hooks"); packs change lists with their documents. A pack's
hook rule can change what goods cost or fetch in a shop (`vanilla:shop.price`, docs/HOOKS.md). A script reads a shop's goods and their
prices as its documents leave them (`game.shops.get`, docs/SCRIPTING.md, "Calls"): `shop::OnSale` and `shop::ItemPrices`, the
item's own prices as `GetItemMoney` reads them.
