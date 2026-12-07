# Combat actions

What each of a character's actions does at which of its frames: an event track an action, in the manner of FromSoftware's games' time
acts, our own JSON. Retail's events were constants in the game's code at absolute frames of a character's timeline; they are a document
now, `gameplay/combat/actions.json`, whose frames are each action's own, so an action edited, moved or lengthened can carry its events
with it. The game's own document holds retail's events frame for frame (checked below), so the game plays as it did.

Built so far (2026-12-06): the melee characters' attacks and the sounds their timing plays (Toan, Goro, Ungaga; `port/src/game/charakey.cpp`).
Still in the code, to come: their weapon trails, camera shakes and Goro's charged shot, the ranged characters' (Xiao, Ruby, Osmond) shots
and magic, the monsters' attacks and the spheres they're hit on (their scripts), and the player's own size as a target.

## The document

```json
{
  "schema_version": 2,
  "kind": "combat_actions",
  "characters": {
    "toan": {
      "actions": [
        { "action": 36, "name": "combo_attack_36_1", "events": [
          { "type": "attack", "from": 5, "to": 8, "points": ["dcol1"], "radius": 2.8, "attack": 0,
            "knockback": { "speed": 1.2, "decay": 0.2 } },
          { "type": "sound", "from": 5, "to": 5.3, "sound": 400 }
        ] }
      ]
    }
  }
}
```

- **Characters** by name: `toan`, `xiao`, `goro`, `ruby`, `ungaga`, `osmond` (the game's party order).
- **An action** is its number in the character's key table: its configuration's `KEY` lines, counted from 0, which is how the game's logic
  plays it. `name` is the key table's name for it, for the reader (the game doesn't look at it). Its events' frames count from the action's
  first frame in that table.
- **An event's window**: from `from` to `to`, both included, or short of `until`. Each is placed at the action's first frame (worked out in
  double precision and rounded to a float, so 820 and 5.3 make the 825.3 retail's code compared with), and is live in every tick whose
  motion time falls in it.
- **attack**: a sphere of `radius` at each of the held weapon's `points` (its model's frames: `dcol0`, `dcol1`), in turn, each a hit
  record the game makes for that tick (a hit on monsters, one tick long, a small hit), with the weapon's stats, the character as its owner,
  `attack` as its attack number (0 a swing, 1 a charge's run, 2 a charge, 3 a special) and, where given, a `knockback` from where the
  character stands. `damage` multiplies the attack's damage from that event on in the tick, as retail's code did: Goro's charge's 1.5 is
  his shot's too, on the frame both are live. A pack's weapon model can move its points (docs/ITEM_FRAMEWORK.md, "Custom models").
- **sound**: plays the game's sound effect of that number.
- **Events in a tick** play in the document's order.

**Limits.** An action is 0 to 255; an attack's radius above 0 and at most 1,000, its damage scale 0 to 100 (the damage held below an
int's top however many scales a tick chains), its attack number 0 to 9 (a hit's id is its owner's number times 10 and its attack's); a
sound 0 to 65,535; frames finite (negative ones lie before the action's first); an event ends at `to` or short of `until`, not both; at
most 4,096 events a character. A document beyond them is refused whole. A point the held weapon's model hasn't (a typo, or a custom model
without it) makes no sphere, and the log says so once. Events for Xiao, Ruby and Osmond are read but not played yet, and the log says so.

The highest-priority pack's document wins whole, then the data's; data set up before the document existed takes the copy shipped beside
the game (`assets/gameplay`). A document that can't be read is said and the next tried. Unknown fields are said, as for every document
(docs/DOCUMENTS.md). Its schema is in `tools/datapacks`.

## Checked

- **Retail's, at every moment.** `CombatActions.TheGamesDocumentIsRetails` (with `DC_MODEL_DATA` naming data set up from the disc, for the
  characters' key tables) compares the game's document with retail's constants for Toan, Goro and Ungaga at every tenth of a frame of their
  timelines and a hair either side of every window's ends: the same events, spheres, radii, damage scales, attack numbers, knockback and
  sounds.
- **The same hits in play.** `tools/harness/fight.py` plays scripted fights with `DC_COMBAT_TRACE=1` (every hit record the game makes, its
  knockback, owner and attack number, and every sound an action's timing plays, one line each) and compares two builds' traces. Toan's
  fight (three combos, a charge and a fourth combo, 2026-12-06): the build reading the document gives the same 442 lines as the build with
  retail's constants.
