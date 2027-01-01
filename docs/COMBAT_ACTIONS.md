# Combat actions

What each of a character's actions does at which of its frames: an event track an action, in the manner of FromSoftware's games' time
acts, our own JSON. Retail's events were constants in the game's code at absolute frames of a character's timeline; they are a document
now, `gameplay/combat/actions.json`, whose frames are each action's own, so an action edited, moved or lengthened can carry its events
with it. The game's own document holds retail's events frame for frame (checked below), so the game plays as it did, but for one
deliberate change: Toan's blade hits along its length ("Capsules").

Built so far (2026-12-06): every character's attacks and the timing around them: their spheres, shots (Xiao's pebble, Ruby's spells,
Goro's shockwave), sounds, weapon trails, moves, Toan's leap, camera shakes and weapon wear, in both views (Xiao's and Ruby's aimed
view has a track of its own); the few pieces of logic retail timed by frames (Goro's and Ruby's charge starting) count from their
action's first frame too (`port/src/game/action_events.cpp`, `charakey.cpp`, `dun/gameloop.cpp`). Osmond's gun and flame fire by
ticks, not frames, so his track is empty, but a pack's events for him play. The monsters' spheres can come from a document too
("Monsters", below). The characters' bodies as targets are the document's too ("Bodies"). Hits may be capsules as well as spheres
("Capsules"). Still in the code: the timing outside combat (footstep dust, the
drink).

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
| `attack` | A sphere at each of the held weapon's `points` (its model's frames: `dcol0`, `dcol1`), in turn, then a capsule along each of its `capsules` (two of the frames, its ends: `["dcol0", "dcol1"]`), each a hit record for that tick (a hit on monsters, one tick long, a small hit) with the weapon's stats and the character as its owner. A pack's weapon model can move its points (docs/ITEM_FRAMEWORK.md, "Custom models"). | `points` or `capsules` or both, `radius`; `attack` (0 a swing, 1 a charge's run, 2 a charge, 3 a special); `damage`, which multiplies the attack's damage from that event on in the tick, as retail's code did (Goro's charge's 1.5 is his shockwave's too, on the frame both are live); `knockback` (`speed`, `decay`), from where the character stands; and what its hits are (below) |
| `shot` | `pebble`: Xiao's, from the weapon's `point`, forward, at the locked target, or along the aimed view, at `speed`. `spell` (hers alone): Ruby's, from her own model's `weapon` frame, forward or at the target; `twin` fires its echo after it, along its path. `shockwave`: Goro's, from the weapon's `point`, up, its `knockback` on the last hit record. | `shot`, `point` (pebble, shockwave), `speed` (pebble), `damage` (its share of the weapon's: Ruby's is half her staff's attack and half its magic first), `twin` (spell), `knockback` (shockwave); and what its hits are (below) |
| `sound` | Plays the game's sound effect of that number. | `sound` |
| `trail` | The held weapon's trail, laid at full strength for `hold` ticks. | `hold`, `fade`, `fade_out` |
| `move` | Sets the push the action carries the character forward with (0 stops it). | `power`, `decay` (a tick's loss) |
| `leap` | Toan's: a jump straight up, landing after `frames` ticks under `gravity`. | `gravity`, `frames` |
| `shake` | Shakes the camera. | `height`, `decay` (a tick's loss), `frames` |
| `wear` | Wears the held weapon, as a swing does. | `amount` |
| `end_charge_glow` | Ruby's alone: puts out the glow her charge lit, if it's still lit. | |
| `armor` | While it's live, hits on the character come to `vanilla:combat.player_damage` with this armour (`armor`, `stance` `armored`), where a rule or script may take them without a reaction (docs/COMBAT_FRAMEWORK.md, "Armour"). | `armor`, above 0 and at most 1,000 |
| `invincible` | While it's live, no hit lands on the character. | |

**What its hits are** (an `attack`'s or a `shot`'s; docs/COMBAT_FRAMEWORK.md, "Hits"): `move`, where it isn't retail's move for the
action (`combo`, `finisher`, `charged`, `special`, `shot`), and its `step` (1 to 99); `poise` and `stamina`, the poise damage each hit
deals and the stamina damage it deals to a guard, 0 to 1,000 each (0 if left out).

**Limits.** A body's height is above 0 and at most 100, its radius 0 to 100; an action is 0 to 255; an attack's radius above 0 and at most 1,000, its damage scale (and a shot's) 0 to 100 (the damage
held below an int's top however many scales a tick chains), its attack number 0 to 9 (a hit's id is its owner's number times 10 and its
attack's); a sound 0 to 65,535; a trail's hold and a shake's ticks 0 to 3,600, a trail's fades 1 to 1,000; a move's power -100 to 100, a
shake's height, a knockback's speed and every decay, a pebble's speed and wear 0 to 100; a leap's gravity 0.001 to 10 and its ticks 1 to 3,600; frames finite
(negative ones lie before the action's first); an event starts at `from` or after `after` and ends at `to` or short of `until`, one of
each; `charge`, spells and `end_charge_glow` on Ruby's events alone, `aimed_actions` on Xiao's, Ruby's and Osmond's; at most 4,096 events a track. A document beyond
them is refused whole. A point the model hasn't (a typo, or a custom model without it) makes no sphere or shot, and the log says so once;
a capsule one of whose ends the model hasn't is a sphere at the other.

The highest-priority pack's document wins whole, then the data's; data set up before the document existed takes the copy shipped beside
the game (`assets/gameplay`). A document that can't be read is said and the next tried. Unknown fields are said, as for every document
(docs/DOCUMENTS.md). Its schema is in `tools/datapacks`.

## Bodies

Each character's `body` is how it stands as a target:

- **`height`** (retail's 14 to 18): monsters' spheres are tested against an upright cylinder that tall from the character's feet, and
  their shots against a point at its top. The game places by it what sits at the character's head too: the aimed view's camera and its
  hands' model, the marker over the character, its damage numbers, and the point a monster looks at it from.
- **`radius`** (0 if left out): widens the body around its upright axis, for spheres (a hit reaches it where the sphere's middle comes
  within the sphere's radius and the body's of the axis, the heights overlapping) and for shots (within the shot's radius, 6 and the
  body's of its top). Retail's 0 is its line.

```json
"toan": { "body": { "height": 16 }, "actions": [ ... ] }
```

- **`pivot`** (none if left out): the joint its upper body tilts at, while locked on, toward a target standing higher or lower
  ("Pivot", below).

The game's own document holds retail's heights; a character without a body in the document keeps retail's height and line. They're
pinned to retail's by `CombatActions.TheGamesDocumentIsRetails`; the fights don't reach them (no monster hits the player in them), so a
change to a body shows in play, not in their traces.

## Pivot

Locked on, a character's upper body tilts up or down at its body's `pivot` toward its target, so a swing follows a monster standing
higher or lower: the joint turns about the character's side, staying where its pose put it, and all under it (arms, head, the held
weapon and what hangs from it) turn with it, after the pose, where retail turned Xiao's chest toward her target. The weapon's points move
with it, so hits do, and the character's shadow leans with it. The tilt is how far the target stands above or below `level` over the
character's feet, seen from its distance, at most `most` degrees; the target's height is the lower of its lock-on point and retail's
over its place (8 above it), so a tall monster's head on level ground needs none, a small one's low point tilts down, and a monster on
a ledge or in the air tilts up. It eases in and out over 8 ticks, turns toward a new tilt at most 0.05 radians a tick, and starts
upright for a character switched to. The pose under it is the motion's own: a tilt never builds on the one before.

```json
"toan": { "body": { "height": 16, "pivot": { "point": "jnt2_1", "most": 30, "level": 8 } } }
```

- **`point`**: the joint, by its frame's name; a model without it doesn't tilt, and the log says so once.
- **`most`** (30 if left out, 0 to 60) and **`level`** (8 if left out, retail's lock-on point over a monster's place, -100 to 100).
- Xiao, locked on, keeps retail's own look (her chest turned toward her target in every direction), so a pivot given her never
  plays.

The game's own: Toan's, Goro's and Ungaga's chests (`jnt2_1`, `jnt4_1`, `jnt27_1`), the owner's addition; Ruby and Osmond aim their
shots and have none. `DC_COMBAT_TRACE` says the tilt each tick it has one.

## Capsules

A hit may be a capsule: every point within its radius of the segment between two of a model's frames, the shape FromSoftware's games
hit with along a blade. A sphere is the capsule whose segment has no length. A capsule is one hit record, as a sphere is: a record lands
once and a monster takes one hit a tick, so a capsule along a blade hits what the blade passes through without hitting more often.

Where the game tests a hit, a capsule tests as its sphere nearest what's tested, and a sphere as itself, so spheres test exactly as
retail's did:

- **A monster's body** (a sphere, or a capsule from a document): hit where the nearest points of the two are within both radii.
- **A character's body** (an upright cylinder, "Bodies"): the capsule's sphere nearest the body's axis, tested as retail tests a sphere.
- **What else reads a hit's place** takes the capsule's point nearest it: a breakable object or switch hit by a character, the way a
  blow throws the player and the mark where it lands, and the falloff of Xiao's, Ruby's and Osmond's damage with distance.
- A monster's capsule tests as the sphere at its `point` until the monster is first drawn, as its other end is placed then, with its
  points.

Characters' attacks give them as `capsules`, monsters' attacks and bodies as `capsule` in place of `point` ("Monsters"). Monsters' move
spheres and every shot, bomb and thrown item stay spheres.

**The game's own.** Retail's Toan hit with a sphere at his blade's tip (`dcol1`), as small as 2.8 across a blade up to 8 long, so a
swing missed what its blade passed through nearer the hilt. His attacks are capsules from the hilt to the tip (`dcol0` to `dcol1`, which
every sword of his has) at retail's radii: they reach all retail's did, and what the blade passes through. The rest are retail's: Ungaga's
two spheres at his weapon's ends already overlap along it, and Goro's hammer and the shots hit at a point. Monsters keep their scripts'
spheres.

## Monsters

A monster's spheres are set by its script as it starts (its program 1): those it hits with (`_SET_DMG_COL`, `_SET_DMG_PARA`), those it's
hit on (`_SET_BODY_COL`, `_SET_BODY_COL_PARA`), the frames it blocks on (`_SET_GUARD_FRAME`) and those that keep the player out
(`_SET_MOV_COL`), at absolute frames of its model's timeline. A pack's `gameplay/combat/monsters.json` stands for them, species by
species, with frames counted from an action of the model's key table (its `info.cfg`'s `KEY` lines), so an action moved or lengthened can
carry them:

```json
{
  "schema_version": 2,
  "kind": "combat_monsters",
  "monsters": {
    "vanilla:cave_bat": {
      "attacks": [{ "action": 12, "name": "bite", "after": 2, "until": 6, "point": "dcol0", "radius": 3.5, "damage": 15 }],
      "body": [{ "capsule": ["bcol0", "bcol2"], "radius": 4 },
               { "point": "bcol1", "radius": 2, "action": 13, "after": 0, "to": 10, "damage_taken": { "xiao": 150 } }],
      "guard": [{ "action": 20, "from": 0, "to": 12 }],
      "move": [{ "point": "mcol0", "radius": 8 }]
    }
  }
}
```

- **Species** by their IDs (docs/ENEMIES.md). Every pack's document is read, the lowest priority's first; a species named again replaces
  it, said as a conflict where another pack gave it otherwise (docs/DOCUMENTS.md, "What is reported"). Each list a species gives
  replaces what its script sets for it, its AI's calls too, for the monster's life, and one left out keeps the script's. The
  document's spheres go where the script's calls would have put them, each in the monster's first free slot (an earlier
  monster's guard windows stay in its slots, as they do for a script). A list with entries none of which places on the model (each
  point or action missing) keeps the script's instead, and the log says so: a typo can't leave a monster that can't be hit. Points and
  actions are looked for on the model as it's loaded, before its script starts it.
- **Shapes**: each attack and body entry is a sphere at `point` or a capsule, `capsule`, its two ends ("Capsules"); one of them.
- **attacks** (at most 16): live just after `after` and short of `until`, as the game tests them; `damage` (twice as much while the
  monster is angry), `flags` (the game's bits for what the hit does besides damage), `kind` (3 throws the player: `angle` degrees from the
  monster's facing, 0 away from it); `poise` and `stamina`, what each hit deals to the player's poise and guard, 0 to 1,000 (0 if left
  out; docs/COMBAT_FRAMEWORK.md, "Hits").
- **body** (at most 16): always hit on, or with `action`, just after `after` to `to` (included); `damage_taken`, each character's damage
  it takes, in percent (100 if left out).
- **guard** (at most 3): blocks from `from` to `to`, both included, whole frames, as the game keeps them.
- **move** (at most 12): keeps the player out.
- A point the model hasn't, or an action its key table hasn't, makes no sphere; the log says so once. A capsule with one of its ends on
  the model is a sphere there. `name` is the action's name, for the
  reader. A species' numbers are limited as its schema says (`tools/datapacks`); a document beyond them is refused whole.

**The game's own.** The disc's scripts aren't shipped, so neither is a document of them: `darkcloud --data <data> --export-monster-combat
FILE` writes every species' spheres from the data's scripts and key tables, each window on the narrowest action holding it, for a pack to
start from. It reads program 1 and the functions it calls in their code's order and says which species it can't be sure of: one whose
start jumps (gacious, whose start sets spheres one way or another, both written), and dark genie, whose AI adds two body spheres as it
runs, written as if its start did (with its document they're there from the start, and its AI adds no more). A species whose numbers a
document can't hold, or whose model has no key table, is said and left out. `DC_MONSTER_COMBAT_CHECK=1`
lets each script set its spheres even where a document names its species, then says whether the document's are the same as those its
start set, in order (frames, radii, windows, damage, flags, kinds, angles, percents), `monster combat: <species> (monster N): the same as
its script's`; a capsule is never the same as a script's sphere. The export writes spheres, as the scripts set them.
Monsters' shots (`_SET_SHOT`) stay their scripts', fired as their AI decides.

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
- **Monsters' spheres.** The export of the game's own, loaded as a pack with `DC_MONSTER_COMBAT_CHECK=1`, is the same as what every script
  started on every front floor of every dungeon sets (`tools/harness/tour.py`, 2026-12-07: 100 species). And with it in place of the
  scripts, every monster on every floor, front and back (210 floors, 3,647 monsters), starts with the same spheres in the same slots as
  with its script (`DC_COMBAT_TRACE`'s `monster N <species> spheres:` line). The party's fights trace the same with it as without; they
  meet monsters' shots, not their melee. Not reached by the tours: the bosses' own floors' monsters, so neither dark genie nor gacious,
  which the export flags.
- **Blows that land.** The six fights swing at the air. Three more (2026-12-07) play Toan's, Goro's and Ungaga's with the nearest monster
  brought in front of them (`--monster-near 12`, a test hook): their blows land on its body and its on the player's. With spheres alone
  the capsules' code traces the six fights as before, line for line. With the game's document and with the one before Toan's capsules
  (as a pack), Goro's and Ungaga's near fights trace the same; Toan's capsule lands where his tip sphere did, on the same tick, and once
  more where the sphere missed. `CombatCapsules` tests the shapes: capsules against monsters' bodies, the player's upright body (beside
  it, across it, over its head), and the documents.
