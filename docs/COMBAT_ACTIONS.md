# Combat actions

What each of a character's actions does at which of its frames: an event track an action, in the manner of FromSoftware's games' time
acts, our own JSON. Retail's events were constants in the game's code at absolute frames of a character's timeline; they are a document
now, `gameplay/combat/actions.json`, whose frames are each action's own, so an action edited, moved or lengthened can carry its events
with it. The game's own document holds retail's events frame for frame (checked below), so the game plays as it did.

Built so far (2026-12-06): every character's attacks and the timing around them: their spheres, shots (Xiao's pebble, Ruby's spells,
Goro's shockwave), sounds, weapon trails, moves, Toan's leap, camera shakes and weapon wear, in both views (Xiao's and Ruby's aimed
view has a track of its own); the few pieces of logic retail timed by frames (Goro's and Ruby's charge starting) count from their
action's first frame too (`port/src/game/action_events.cpp`, `charakey.cpp`, `dun/gameloop.cpp`). Osmond's gun and flame fire by
ticks, not frames, so his track is empty, but a pack's events for him play. Still in the code, to come: the monsters' attacks and the
spheres they're hit on (their scripts), the player's own size as a target, and the timing outside combat (footstep dust, the drink).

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

- **Characters** by name: `toan`, `xiao`, `goro`, `ruby`, `ungaga`, `osmond` (the game's party order). Each has its `actions`, and Xiao,
  Ruby and Osmond their `aimed_actions` too: the aimed view's (R2), whose hands have a key table of their own (their configuration's
  `hand_up` profile).
- **An action** is its number in the key table: its configuration's `KEY` lines, counted from 0, which is how the game's logic plays it
  (Toan's combo is 36 to 40, Goro's swing 36, Ungaga's three swings 37 to 39). `name` is the key table's name for it, for the reader
  (the game doesn't look at it). Its events' frames count from the action's first frame in that table.
- **An event's window**: from `from` (included) or just after `after`, to `to` (included) or short of `until`. Each is placed at the
  action's first frame (worked out in double precision and rounded to a float, so 820 and 5.3 make the 825.3 retail's code compared
  with), and is live in every tick whose motion time falls in it.
- **in_action**: `true` plays the event only while the character's logic is in its action (the game's action number is the event's), not
  just while its frames play. Retail ran its trails, moves, Toan's leap, Xiao's and Ruby's shots so; its attacks and most sounds ran on
  the frames alone. The action is read as the character's code starts its tick, before it moves on to another action, so on the tick the
  logic enters an action an `in_action` event at its very first frame may not play yet. In the aimed view the action number is the logic's,
  compared with the hands' table's numbering, which is the same in the game's own tables.
- **charge** (Ruby's only): `full` plays the event on a spell charged its whole 60 ticks, `short` on one let go sooner.
- **Events in a tick** play in the document's order.

The kinds:

| `type` | Does | Fields |
| --- | --- | --- |
| `attack` | A sphere at each of the held weapon's `points` (its model's frames: `dcol0`, `dcol1`), in turn, each a hit record for that tick (a hit on monsters, one tick long, a small hit) with the weapon's stats and the character as its owner. A pack's weapon model can move its points (docs/ITEM_FRAMEWORK.md, "Custom models"). | `points`, `radius`; `attack` (0 a swing, 1 a charge's run, 2 a charge, 3 a special); `damage`, which multiplies the attack's damage from that event on in the tick, as retail's code did (Goro's charge's 1.5 is his shockwave's too, on the frame both are live); `knockback` (`speed`, `decay`), from where the character stands |
| `shot` | `pebble`: Xiao's, from the weapon's `point`, forward, at the locked target, or along the aimed view, at `speed`. `spell` (hers alone): Ruby's, from her own model's `weapon` frame, forward or at the target; `twin` fires its echo after it, along its path. `shockwave`: Goro's, from the weapon's `point`, up, its `knockback` on the last hit record. | `shot`, `point` (pebble, shockwave), `speed` (pebble), `damage` (its share of the weapon's: Ruby's is half her staff's attack and half its magic first), `twin` (spell), `knockback` (shockwave) |
| `sound` | Plays the game's sound effect of that number. | `sound` |
| `trail` | The held weapon's trail, laid at full strength for `hold` ticks. | `hold`, `fade`, `fade_out` |
| `move` | Sets the push the action carries the character forward with (0 stops it). | `power`, `decay` (a tick's loss) |
| `leap` | Toan's: a jump straight up, landing after `frames` ticks under `gravity`. | `gravity`, `frames` |
| `shake` | Shakes the camera. | `height`, `decay` (a tick's loss), `frames` |
| `wear` | Wears the held weapon, as a swing does. | `amount` |
| `end_charge_glow` | Ruby's alone: puts out the glow her charge lit, if it's still lit. | |

**Limits.** An action is 0 to 255; an attack's radius above 0 and at most 1,000, its damage scale (and a shot's) 0 to 100 (the damage
held below an int's top however many scales a tick chains), its attack number 0 to 9 (a hit's id is its owner's number times 10 and its
attack's); a sound 0 to 65,535; a trail's hold and a shake's ticks 0 to 3,600, a trail's fades 1 to 1,000; a move's power -100 to 100, a
shake's height, a knockback's speed and every decay, a pebble's speed and wear 0 to 100; a leap's gravity 0.001 to 10 and its ticks 1 to 3,600; frames finite
(negative ones lie before the action's first); an event starts at `from` or after `after` and ends at `to` or short of `until`, one of
each; `charge`, spells and `end_charge_glow` on Ruby's events alone, `aimed_actions` on Xiao's, Ruby's and Osmond's; at most 4,096 events a track. A document beyond
them is refused whole. A point the model hasn't (a typo, or a custom model without it) makes no sphere or shot, and the log says so once.

The highest-priority pack's document wins whole, then the data's; data set up before the document existed takes the copy shipped beside
the game (`assets/gameplay`). A document that can't be read is said and the next tried. Unknown fields are said, as for every document
(docs/DOCUMENTS.md). Its schema is in `tools/datapacks`.

## Checked

- **Retail's, at every moment.** `CombatActions.TheGamesDocumentIsRetails` (with `DC_MODEL_DATA` naming data set up from the disc, for the
  characters' key tables) compares the game's document with retail's constants for every character's track, the aimed view's too, at
  every tenth of a frame of their timelines and a hair either side of every window's ends, on a full charge and a short one: the same
  events, each kind in retail's order, with the same values. It checks that the logic now counted from its action (Goro's and Ruby's
  charge starting) falls on retail's frames as well.
- **The same fights.** `tools/harness/fight.py` plays scripted fights with `DC_COMBAT_TRACE=1` (every hit record the game makes, its
  knockback, owner and attack number; every numbered sound, trail, shot, shot effect and its damage, effect put out and weapon wear; and
  after each tick of an action, the character's action, motion time, push, camera shake, jump and place, one line each) and compares two
  builds' traces. Six fights (2026-12-06): Toan's three combos, a charge and a fourth combo; then, from the autosave with the party made
  up to six (`--party 6`) and the character picked in the party menu, Xiao's shots and held draws in both views, Goro's swing and
  charged smash, Ruby's spells, full and short charges in both views, Ungaga's combo and held charge, and Osmond's gun in both views.
  The build reading the document gives the same traces, line for line, as the one with retail's constants; a build with one damage
  changed differs where it should.
