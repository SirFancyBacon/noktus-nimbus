# Combat framework

The combat framework (`port/src/combat/`, `dc::combat`) is what packs build combat changes from, beside the weapon and item frameworks:
the actions' event tracks (docs/COMBAT_ACTIONS.md), the monsters' spheres, the damage hooks (docs/HOOKS.md), and what this page
describes: what each hit is, holding a monster to play a reaction, enemies' poise, the player's stamina, armour, and the guard. A
weapon scales its hits' poise, its attacks' costs and its guard's (docs/ITEM_FRAMEWORK.md, "Weapons in combat"), and an item may cost
stamina to use ("Using items" there). With no pack, the game plays as retail.

## Hits

The game keeps its hits in `CCollisionData` (`NowColData`): 96 records, each made by `Set` and freed when its life runs out or it
lands. A record carries damage, owner, kind and knockback, but not the move that made it: Toan's five combo hits all have attack number
0, the finisher's too, and a monster's attack number is the order its script made its spheres in. So a description is kept beside
each record (`combat/hits.hpp`), set where the record is made:

| Field | What it holds |
|---|---|
| `attacker` | a character, a monster, an item (thrown, or a gem's effect), a bomb, the floor (a trap), or none for a record no site described |
| `who` | the character, 0 Toan to 5 Osmond, or the monster's place on the floor, 0 to 15 |
| `move` | `combo`, `finisher`, `charged`, `special`, `shot`, `thrown`, `blast`, `trap`, or a monster's `attack` |
| `step` | the combo step or charge level, from 1; 0 none |
| `action` | the action that made it, by its key table's number: a character's, or the one a monster's sphere is live in |
| `event` | a character's: its event's place in the action track |
| `species`, `sphere` | a monster's species, and which of its attack spheres (none for its shots) |
| `point` | the frame the hit rides on: the weapon's point, or the monster's sphere's |
| `poise`, `stamina` | the poise damage it deals, and the stamina damage it deals to a guard |

**Where hits are described.**

| Source | Where | Description |
|---|---|---|
| Characters' attacks | their action tracks' `attack` events (`action_events.cpp`) | the character, the move (the event's, or retail's for the action), its action, event and point, the event's `poise` (times the equipped weapon's `poise_scale`) and `stamina` |
| Characters' shots | the `shot` events (Xiao's pebble, Ruby's spell, Goro's shockwave) | the event's (its `poise` times the weapon's `poise_scale` as it's fired), carried by the shot to each record it makes as it flies |
| Toan's and Ungaga's charge waves | `ToanKey_Play`, `UngagaKey_Play` | charged: Toan's level 2 (action 24), Ungaga's level 1 (action 14) |
| Other weapon effects and spells | `CSHOT_EFFECT::Step` | the character's shot |
| Osmond's gun and flame | `CSHOT_MACHINGUN::Step`, `shot_firebar.cpp` | Osmond's shot |
| Monsters' attacks | `CMonstorUnit::CheckDmg` | the monster, its species, `attack`, the action its sphere is live in and its point; a `combat/monsters.json` attack's `poise` and `stamina` |
| Monsters' shots | `CSHOT_EFFECT::Step` | the monster, its species, `shot` |
| Gems | `CSHOT_EFFECT::Step` | an item's shot |
| Thrown items | `mainitemmodel.cpp` | an item, `thrown` |
| Bombs | `itembombeffect.cpp` | a bomb, `blast` |
| Traps | `_SET_STATUS_ERR` | the floor, `trap` |

**Retail's moves.** An action track's events don't say what their moves are, so the game names retail's by the actions its code plays
them with: Toan's 36 to 39 a combo's steps 1 to 4, 40 the finisher (step 5), 3 and 24 his charged attacks (levels 1 and 2); Goro's 36 a
combo's step 1, 14 his charge; Ungaga's 37 and 38 a combo's steps 1 and 2, 39 the finisher (step 3), 14 his charge; Xiao's 13 and Ruby's 11 shots,
Ruby's 16 a charged spell. An `attack` or `shot` event may name its own `move` (`combo`, `finisher`, `charged`, `special`, `shot`) and
`step`; one naming a move takes no step but its own.

**A monster's attack** is known by its action and point, as `combat/monsters.json` names it (docs/COMBAT_ACTIONS.md, "Monsters"): the
document's action where its list fills the sphere, otherwise the narrowest action of the model's key table that holds the sphere's
window (the export's way), and the frame the sphere rides on, without the flags after its name's `__`.

**Values.** Hits deal no poise or stamina damage unless a document gives them: `poise` and `stamina` on an `attack` or `shot` event
(docs/COMBAT_ACTIONS.md), or on an attack of `combat/monsters.json`, 0 to 1,000 each. The game's own documents give none. Toan's and
Ungaga's charge waves, which no event fires, deal none (the waves' hooks see their move, so a rule can still treat them as charged).

**Who hears.** `game.enemy_hit` and `game.player.hit` (docs/SCRIPTING.md) carry the hit's `move`, `step`, `action`, `point`, `poise` and
`stamina`. `vanilla:combat.monster_damage` takes its `move` and `step`, and `vanilla:combat.player_damage` its `move`, `action`,
`point` and `poise` (docs/HOOKS.md), each of which a rule can match but `poise` (rules don't compare numbers): a move, a combo's step, one monster's attack. So a rule can make a move hit
harder:

```json
{ "schema_version": 2, "kind": "hook_rule", "id": "mypack:heavy_charges", "hook": "vanilla:combat.monster_damage",
  "if": { "move": ["charged", "finisher"] }, "multiply": { "damage": 1.3 } }
```

**Trace.** With `DC_COMBAT_TRACE=1` each hit that lands on a monster or on the player is named, as `Toan finisher 5 (action 40, dcol1)`
or `monster 3 attack (action 12, dcol0)`, with its values where it has any.

## Enemy control

The framework can take a monster from its script, play a sequence of its own motions by name, and hand it back (`combat/control.hpp`,
`port/src/game/monster_control.cpp`). A knockdown and a stagger are built on it, and packs can play their own.

**How a monster runs.** Each tick, `CMonstorUnit::Step` checks the hits on it (`CheckDmg`): a hit starts the script's hit handler
(program 110) and a kill its death handler (120), dropping whatever the script was doing. Then it runs a step of the script, unless a
stop status holds it; a finished script starts its loop (program 100) again. A monster's attacks are spheres its script made once, each
hurting only while its motion's frames are in its window, so playing another motion stops an attack.

**A hold** takes a monster from its script:

- **Its script is stopped.** It doesn't step, and a hit doesn't start the hit handler: the hit still deals its damage, number, sound and
  red flash, and gives 8 steps of immunity, as a common monster's hit handler would (one swing makes a hit every tick of its window).
  Starting a hold gives the same, or keeps a longer immunity its script gave (a boss's).
- **It stands still:** no walking, turning or knockback.
- **It plays the reaction's steps,** each a motion by its name in the model's key table (its converted configuration's `KEY` lines,
  read as the floor loads its kinds). A step plays once, to its end or to a frame of it (`end_frame`), whichever comes first, or loops for a number of
  ticks; the first snaps into its motion as a hit reaction does, unless it loops, later ones blend in, and a step played once is timed
  from when its motion is taken up, the blend over. A speed may be given; slowed, the monster plays at half its speed.
- **A reaction can move the lock-on** to a frame of its own while it lasts.
- **At its end, the script starts its loop again,** as after its hit handler.
- **A kill ends it** and runs the death handler as usual, and so does a monster's script taking it off the floor. A stop status pauses
  it with the script. Holds are dropped as the floor's monsters are cleared, and as a place takes a new monster.
- **More damage while downed or staggered:** any held monster's hits are multiplied by the rules' `down_damage` (1.5) or
  `stagger_damage` (1.3), a script's down or stagger as well as a broken poise's, or by its species' `damage_bonus` ("Poise", below);
  a pack that wants none sets them to 1.
- **States.** A hold puts the monster in a state: **downed**, lying on the ground, or **staggered**. Scripts hear each
  (`game.enemy_downed`, `game.enemy_staggered`) and its end (`game.enemy_recovered`), and `enemies.list` and `enemies.get` tell a
  monster's (`standing`, `downed`, `staggered`).
- **A downed monster is hit as columns.** Its spheres follow its bones, so lying down puts them on the floor, under level swings. While
  it's downed, each sphere is reached by any hit as near across the ground as the two radii, at any height its spheres
  spanned as it stood when it went down (a capsule's hit by its point nearest the sphere).

**Reactions:**

| Reaction | For | Steps |
|---|---|---|
| Down (`DownReaction`), downed | a model whose `damage_2` and `get_up` have frames of their own | `damage_2`, then `get_up`, played whole. With a down's marks (where the fall reaches the ground and lies still, where the get-up is upright) the fall and the rise keep their speed and only the roll on the ground gives way, sped up at most 3x, to fit a down's length |
| Stagger (`StaggerReaction`), staggered | Master Utan (`c14a`) | `damage_left_foot_enter`, `panting_loop` for 120 ticks, `damage_left_foot_return`, the lock-on on his `face`, as in retail when he's hit on a foot |
| Stagger, staggered | another model with a hit reaction | its first of `damage_1`, `damage`, `damage_6_1`, `damage_face`, `damage_eye`, then 50 ticks of its first of `idle`, `idle_0`, `wait`, `base_idle_0` |
| A pack's own, downed or staggered as it says | any model | the motions `enemies.play` names |

Many models keep `damage_2` and `get_up` as placeholders on their idle's frames (the Dasher, the Golem, the Lich...). A motion counts
only with frames of its own, some and not the idle's (the key table's first), so those models stagger instead of falling.

**Handles.** Scripts know a live monster by its handle, the `enemy` of `game.enemy_spawned`, `game.enemy_hit`, `game.enemy_defeated`,
`game.enemy_downed`, `game.enemy_staggered` and `game.enemy_recovered`, or of `enemies.list`. A handle names its monster from its start (before its script's
first program, so a spawn's handlers have it) until it's killed or taken off the floor, or its floor is left; a later monster in the
same place has another. A call with a stale one fails with `"not_found"`; leaving the dungeon (a town, the title) leaves no live
monsters.

**From scripts** (docs/SCRIPTING.md, "Calls"): `enemies.list`, `enemies.get`, `enemies.down`, `enemies.stagger`, `enemies.play` and
`enemies.release`. A call asks; the monster takes it up as its next tick starts, which `game.enemy_downed` or `game.enemy_staggered`
tells, and `game.enemy_recovered` its end, its `how` one of `finished`, `released`, `replaced`, `killed`, `removed` (taken off the floor by its script) and `cleared` (its
floor left). A request replaces the one before it not yet taken up, so `enemies.release` calls off a hold asked for and not yet begun;
one for a monster killed meanwhile is dropped.

**Trace and trying it.** With `DC_COMBAT_TRACE=1` a hold's start and end are said (`monster 3 (e03a) down`, `... down ends:
finished`). `DC_COMBAT_TEST=down` downs a monster (or staggers one that can't fall) with each finisher or charged hit, to try control in
play with no pack.

## Poise

A species can be given poise in its stats (`gameplay/enemies/species.json`'s `poise`, docs/ENEMIES.md "Stats"; a pack patches it,
field by field): a meter the poise damage of the hits that land empties, and what a hit and a break make the monster do
(`combat/poise.hpp`). No species has poise as compiled, so with no pack every hit is retail's.

```json
{ "species": { "vanilla:skeleton_soldier": { "poise": { "meter": 30, "flinch": "every", "break": "down",
                                                        "down": { "ground": 4, "still": 20, "upright": 9 } } } } }
```

| Field | Meaning |
|---|---|
| `meter` | the meter's size, above 0 and at most 1,000 |
| `flinch` | which hits run its hit handler: `every` (retail), `heavy` (poise damage of the rules' `heavy_poise` or more), `never` |
| `break` | what it does as its meter breaks: `down` (a knockdown, a stagger for a model that can't fall), `stagger`, `none` |
| `immunity` | steps of immunity a hit gives when its handler doesn't run (8 if left out; the handler would have given its own) |
| `damage_bonus` | what damage is multiplied by while it's downed or staggered, in place of the rules' |
| `down` | its down's frames, to fit the down to the rules' `down_seconds`: where `damage_2` reaches the `ground` and lies `still`, where `get_up` is `upright`; without them the fall and get-up play whole |

**A hit that lands** on a monster with poise, and doesn't kill it:

1. Its damage is retail's, times the rules' `down_damage` or `stagger_damage` (or the species' `damage_bonus`) while it's downed or
   staggered.
2. Its poise damage (the hit's own: docs/COMBAT_ACTIONS.md's `poise` on an attack or a shot, a monster document's; else the rules' for a
   thrown item, a blast or a trap) goes through `vanilla:combat.enemy_poise` (docs/HOOKS.md), where rules and scripts can change it, and
   comes off the meter, which starts full. A meter that reaches 0 breaks and refills.
3. A break downs or staggers the monster as its `break` says, in place of its hit handler (Enemy control, above). Hits that retail lets
   pass without the handler (Xiao's shots) can break it too.
4. Otherwise `flinch` decides: a hit that doesn't run the handler still does its damage and red flash, pushes the monster nowhere, and
   gives `immunity` steps where retail's handler would have run; the monster carries on with what it was doing.

A hit that does no damage (a status item's that didn't take, one aimed at another family) isn't judged.

A downed or staggered monster's meter takes nothing. After a hit the meter waits its size times `regen_pause` seconds, then comes back
at `regen_rate`. Meters are dropped with the floor's monsters. Dran (`c12a`) keeps one rule in code: his hit handler is his fight's
mechanics (hit in the air he comes down, hit by Xiao's shot he rushes), so those hits run it whatever his poise says, and take nothing
from his meter.

**The rules** (`gameplay/combat/rules.json`, kind `combat_rules`) are what every enemy shares; each pack's applies the fields it names
over the defaults, the lowest priority's first, whole or not at all, two packs setting a field a conflict:

| Field | Default | Meaning |
|---|---|---|
| `heavy_poise` | 15 | a heavy hit's poise damage, at least |
| `regen_pause` | 1/13 | seconds without regen after a hit, per point of the meter's size |
| `regen_rate` | 13 | poise regained a second, after the pause |
| `down_damage` | 1.5 | what damage is multiplied by while downed |
| `stagger_damage` | 1.3 | while staggered |
| `down_seconds` | 2 | a down's length, where the species' `down` frames let it be fitted |
| `thrown_poise`, `blast_poise`, `trap_poise` | 0 | the poise damage a thrown item, a bomb's blast and a trap deal |
| `perfect_guard` | 0 | seconds after the player's guard begins to rise that a guarded hit is a perfect guard ("Guard"); 0 none |

Scripts read a monster's meter in `enemies.list` and `enemies.get` (`poise`, `max_poise`). With `DC_COMBAT_TRACE=1` each judged hit
is said: `monster 3 (e03a) poise 8/20 after 12: unmoved` (or `flinch`, `broke`).

## Stamina

The action gauge is the player's stamina: retail's attacks need it and spend it, and it refills at a rate the weapon's Speed sets.
Each of its numbers goes through a hook (`game/stamina.cpp`), so a pack can make a move cost more, a combo need more to go on, or the
refill slower; with no handler each is retail's.

**What actions need and cost** (`vanilla:player.stamina_cost`, docs/HOOKS.md), asked where the game checks or spends them, `kind`
`needs` or `cost`, for the action it's for, named by `move` and `step` as its hits are ("Hits"), and Toan's charge (`charged`), Xiao's
shot's start and Osmond's shots (`shot`) besides:

| Character | Needs | Costs |
|---|---|---|
| Toan | his first swing to start: 0; a combo step to go on: 20 | his first swing: 0; each step after: 25; his charge: the whole gauge |
| Ungaga | his first swing to start: 0; a combo step to go on: 40 | his first swing: 0; each step after: 20 |
| Goro | his swing to start: 100 | his swing: the whole gauge; letting go of his charge early swings again for 15, a charge held to its end takes the whole gauge |
| Xiao, Ruby | a shot or spell to start: 100 | its start: the whole gauge; Ruby's charged spell: the whole gauge |
| Osmond | a charged gun's shot to start: 100 | its start: the whole gauge; a held gun and an alternate (the flamethrower) each tick they fire: their drain (a held gun's its weapon's, the alternate's 0.5) |

A cost is scaled by the equipped weapon's `stamina_scale` (docs/ITEM_FRAMEWORK.md, "Weapons in combat") before the hook hears it,
but for one that takes the whole gauge; what an action needs isn't. Toan's and Ungaga's first swings, which retail neither checks nor
charges, ask the hook as they start only while a handler is active (`needs` and `cost`, each 0 as retail's, `combo` step 1): a need
the gauge lacks refuses the swing (the press does nothing), and a cost is taken as it starts; with no handler nothing is asked, so
a weapon's `stamina_scale` alone gives them no cost. The first swing is also how a charge begins (the button held through it),
so its need holds a charge back too, and its cost is taken before the charge takes the whole gauge. Osmond's held and alternate guns (docs/ITEM_FRAMEWORK.md's firings) start
whenever the gauge hasn't run out, with no check a pack can change. A check compares the gauge with what's needed as retail did (a shot's or spell's "full" with the gauge cut
to a whole number, so a need of 50.5 asks 51); a cost is taken and the gauge held at 0, but for Goro's 15 and Osmond's drains, which
retail didn't hold, so the gauge can dip below 0. The refill and Osmond's drains ask their hooks each tick, so a handler for them
runs that often: keep it light.

**The refill** (`vanilla:player.stamina_regen`) is retail's: the weapon's Speed / 30 each tick, halved under Goo, doubled under Stamina,
at least 1, then a quarter for Toan and Ungaga (none on a tick they swing), for Osmond half again with a charged gun and, with a held
or alternate one, none until the gauge has run out, then half, and half again for Xiao and Ruby; `guard` says whether the character
holds the guard (`guarded`, else `open`), so a rule can slow the refill while guarding. A hit, water, and a change of weapon or
character still fill the gauge to 100, as in retail, but a guarded hit with stamina damage ("Guard").

An item used from a quick slot can cost stamina too, its row's `stamina_cost` (docs/ITEM_FRAMEWORK.md, "Using items"): refused
when the gauge holds less, taken as the use goes ahead.

Scripts read and set the gauge with `player.stamina_get` and `player.stamina_set` (docs/SCRIPTING.md), in a dungeon; set full, it
flashes and Osmond's guns are ready again, as the refill leaves it, and set empty it has run out.

## Armour

The player's actions can give armour and invincibility (`armor` and `invincible` events on their tracks: docs/COMBAT_ACTIONS.md), and
`vanilla:combat.player_damage` (docs/HOOKS.md) decides, besides the damage, how the character reacts:

- **An `invincible` window** lets no hit land while it's live, as retail's own invincibility does.
- **An `armor` window** gives each hit on the character its armour: the hook's `armor` input, and `stance` `armored` for rules, which
  don't compare numbers. Its output `reaction` `none` takes the hit without a reaction: the damage, its number and sound, but no throw,
  no knockdown or flinch, and no recoil, the character's action carrying on (in the aimed view too); `immunity` ticks (20 if left as
  it is, at least 10) let no other hit land meanwhile, the only guard against the same blow landing again, as a monster's blow makes
  its hit afresh each tick of its attack. A guarded hit, or one that would leave no HP, keeps retail's reaction. As with retail's own
  invincibility, a character poisoned to 0 HP falls once the immunity is over.
- **`refill`** `keep` leaves the action gauge as it was, where retail's hit fills it to 100.

```json
{ "schema_version": 2, "kind": "hook_rule", "id": "mypack:hyper_armour", "hook": "vanilla:combat.player_damage",
  "if": { "stance": "armored" }, "set": { "reaction": "none", "refill": "keep", "immunity": 30 } }
```

The windows are the events of the actions whose tracks play: the characters' attacks (each character's attack code plays its own),
read as the next hit check comes. A hit lands as retail's did when no handler of the hook is active (and it isn't a guarded hit with stamina damage: "Guard"): with
one, the landing waits for its answer before breaking off what the character was doing, which changes nothing else of the hit (its damage, the money a drain
takes, its ailments); a script reading the gauge in its handler sees it as it was before the hit, and one setting it is overruled by
retail's refill unless `refill` is `keep`. With `DC_COMBAT_TRACE=1` an armoured hit says so: `player takes 30 of kind 2, open ..., armour 50: no reaction`.

## Guard

The player guards as in retail (locked on, the guard button held): a kind 2 or 4 hit is guarded in any phase of the guard, a kind 3
hit once it's fully raised (docs/HOOKS.md, `player_damage` notes). `vanilla:combat.player_damage` decides, besides the chip a guarded
hit does, what it costs and what it does back:

- **`stamina_cost`** is taken from the action gauge after the refill decides it (so a guard that pays usually wants `refill` `keep`).
  It comes in as a guarded hit's stamina damage, its description's `stamina` ("Hits": an `attack` of `combat/monsters.json`) times
  the guarding weapon's `guard_cost_scale` (docs/ITEM_FRAMEWORK.md, "Weapons in combat"; a scale of 0 makes it a hit with none), else 0,
  and a guarded hit that brings some leaves the gauge unrefilled unless a handler says `full`; with no handler, a hit's stamina damage
  is still paid. An open hit's cost takes what it can, down to 0. **A guarded hit costing more than the gauge holds breaks the guard**:
  the gauge empties (run out, as `player.stamina_set` leaves it at 0), and the hit lands as an open one, with the damage the handlers
  left it as chip, and the flinch of the game's open kind 3 hit, pushed back with its recoil (a kind 2 or 4 hit away from the monster,
  a kind 3 the way its blow throws) and the lock-on let go,
  whatever its kind (a lethal one knocks the character down), and never taken without a reaction.
- **`attacker_poise`** is poise damage dealt back to the monster that landed the hit (a blow's or a shot's, guarded or not), through
  its meter ("Poise"): a species without poise, a monster already downed or staggered, or one a script's `enemies.*` request is
  waiting for, takes none. A break downs or staggers the monster as its species' poise says, as its next tick starts, out of the
  attack it was in.
- **`guard_ticks`** says how long the guard has been up, in ticks from the moment it began to rise (0 with none up); a guarded hit
  breaks the guard off and the character raises it again, which counts on as the same guard. **`guard_timing`** is `perfect` for a
  guarded hit within the rules' `perfect_guard` of the guard rising, `held` for any other guarded hit, `none` for an open one: a word
  rules match, as they don't compare numbers. A kind 3 hit needs the guard fully raised, so a perfect guard against one needs a window
  longer than the raise.

A monster's blow is made afresh each frame of its attack, so a blocked blow lands on several frames running and each asks the hook;
its cost and poise back count once, as its chip does, as the blocked sound plays (at most once per 30 frames of blocking). A guard
that pays stamina, and a perfect guard that staggers the attacker:

```json
{ "schema_version": 2, "kind": "combat_rules", "perfect_guard": 0.2 }
```

```json
{ "schema_version": 2, "kind": "hook_rule", "id": "mypack:guard_cost", "hook": "vanilla:combat.player_damage",
  "if": { "guard": "guarded" }, "set": { "refill": "keep", "stamina_cost": 30 } }
```

```json
{ "schema_version": 2, "kind": "hook_rule", "id": "mypack:perfect_guard", "hook": "vanilla:combat.player_damage",
  "if": { "guard_timing": "perfect" }, "set": { "stamina_cost": 0, "attacker_poise": 60 } }
```

`game.player.hit` (docs/SCRIPTING.md) tells a broken guard's hit with `guard` `broken`, and each hit's `guard_timing`. With
`DC_COMBAT_TRACE=1` the landing says what it took and dealt back: `player takes 0 of kind 2, guarded ..., gauge 40, poise 60 back`
(or `guard broken`), and the monster's meter `monster 3 (e03a) poise 40/40 after 60 back from a hit on the player: broke` (the meter refilled as it broke).

## What a combat mod works with

Every part of combat a pack can change, and where it's described. Documents are read as the game starts (a change takes a
restart); rules and scripts on the hooks decide as the game asks; events tell scripts what happened; calls act.

| Part | Documents | Hooks (docs/HOOKS.md) | Events (docs/SCRIPTING.md) | Calls |
|---|---|---|---|---|
| Hits ("Hits") | `combat_actions` attack and shot events' `poise` and `stamina` (docs/COMBAT_ACTIONS.md); `combat_monsters` attacks' `poise` and `stamina` | | `game.enemy_hit`, `game.player.hit` (`move`, `step`, `action`, `point`, `poise`, `stamina`) | |
| Damage | species' stats (docs/ENEMIES.md, "Stats") | `vanilla:combat.monster_damage`, `vanilla:combat.monster_killed`, `vanilla:combat.player_damage` | `game.enemy_hit`, `game.enemy_defeated`, `game.player.hit`, `game.player.knocked_out` | `player.get`, `player.set`, `player.heal` |
| Enemy control ("Enemy control") | | | `game.enemy_downed`, `game.enemy_staggered`, `game.enemy_recovered` | `enemies.list`, `get`, `down`, `stagger`, `play`, `release` |
| Enemy poise ("Poise") | species' `poise` block; `combat_rules` | `vanilla:combat.enemy_poise` | `game.enemy_downed`, `game.enemy_staggered` | `enemies.get` (`poise`, `max_poise`) |
| Stamina ("Stamina") | items rows' `stamina_cost` (docs/ITEM_FRAMEWORK.md, "Using items") | `vanilla:player.stamina_cost`, `vanilla:player.stamina_regen` | | `player.stamina_get`, `player.stamina_set` |
| Armour and invincibility ("Armour") | `combat_actions` `armor` and `invincible` events | `vanilla:combat.player_damage` (`reaction`, `refill`, `immunity`) | `game.player.hit` | |
| Guard ("Guard") | `combat_rules` `perfect_guard`; `combat_monsters` attacks' `stamina` | `vanilla:combat.player_damage` (`guard_timing`, `stamina_cost`, `attacker_poise`) | `game.player.hit` (`guard`, `guard_timing`) | |
| Weapons | weapons rows' and custom weapons' `poise_scale`, `stamina_scale`, `guard_cost_scale` (docs/ITEM_FRAMEWORK.md, "Weapons in combat"); stats, elements, families, abilities, traits | the `weapon` of `vanilla:combat.monster_damage`, `vanilla:combat.monster_killed`, `vanilla:combat.enemy_poise`, `vanilla:enemy.drops`, `vanilla:player.stamina_cost` and `vanilla:player.stamina_regen` (not `vanilla:combat.player_damage`: the guarding weapon counts through its `guard_cost_scale`) | | `weapons.get`, `weapons.stats_set` |
| Items | items rows; custom items | `vanilla:item.use` (a cancel refuses the use), `vanilla:item.use_amount` | `game.item_used` | `items.give`, `items.remove`, `items.count` |
| Enemies | species' stats and drops; floors' lists; custom species (docs/ENEMIES.md) | `vanilla:enemy.spawn`, `vanilla:enemy.drops` | `game.enemy_spawned` | |
| Money | | `vanilla:economy.gain`, `vanilla:economy.spend` | `game.money.changed`, `game.dungeon.defeated` | `economy.get`, `add`, `spend` |

`tools/datapacks/tests/examples` holds a document of each kind, and rules on the combat hooks that take them (the damage, poise,
stamina and drops hooks; `vanilla:combat.monster_killed`, `vanilla:item.use` and `vanilla:enemy.spawn` are events, for scripts),
as a pack writes them.

## A Dark Souls mod

What each piece of a Dark Souls overhaul is made of, from the parts above alone, with no code of the game's changed:

| It needs | Made with |
|---|---|
| Enemies with poise, staggered or knocked down as it breaks, taking more damage meanwhile; bosses that only stagger | each species' `poise` block (`meter`, `flinch` `heavy` or `never`, `break` `down` or `stagger`, `damage_bonus`); `combat_rules` for the shared numbers |
| Heavy attacks breaking poise sooner; a weapon class hitting harder | `combat_actions` attack events' `poise`; weapons rows' `poise_scale`; a rule or script on `vanilla:combat.enemy_poise` (by `move`, `step`, `weapon`) |
| Attacks costing stamina, a weapon class costing more; a refill that pauses while guarding | `vanilla:player.stamina_cost` (by `move` and `step`) for every cost and need the game has, Toan's and Ungaga's first swings among them ("Stamina": not the start of Osmond's held and alternate guns); weapons rows' `stamina_scale`; `vanilla:player.stamina_regen` (by `guard`) |
| A guard that costs stamina and breaks; a shield-like weapon that blocks cheaply; a perfect guard (a parry's timing) that staggers the attacker | monsters' attacks' `stamina`, scaled by weapons rows' `guard_cost_scale`; `vanilla:combat.player_damage`'s `stamina_cost` (`multiply` keeps the weapon's scale, `set` replaces it), `refill` and `attacker_poise` (by `guard_timing`); `combat_rules`' `perfect_guard` |
| Hyper armour on heavy swings; invincible frames | `combat_actions` `armor` and `invincible` windows; `vanilla:combat.player_damage`'s `reaction` `none` (by `stance`) |
| Enemies hitting harder, tougher enemies, new ones, elites | species' stats; custom species on retail species' models and scripts (docs/ENEMIES.md, "Custom species"), elites standing in for some of a species' spawns ("Elites" there); `vanilla:combat.player_damage`'s `damage`, `vanilla:combat.monster_damage` |
| Healing items with a limit a floor, a cost to use | items rows' `stamina_cost`; a script counting uses on `game.item_used` (kept with `save.set`, reset on `game.dungeon.floor_entered`) and cancelling `vanilla:item.use` past the count (read with `save.get`: a hook's handler may read the store, not write it); `vanilla:item.use_amount` for how much they heal |
| Losing the money carried on falling, and getting it back by reaching the place again | the script below |

Not within reach: a dodge roll or new attacks, which need motions the game doesn't have.

The money, as in Dark Souls: every coin lost where the party falls, back to them if they reach that floor again (as they enter its
front: the events name the floor, not the side, so money lost on a back side comes back there too), lost for good if they fall again first. A script on `vanilla:economy.spend`
takes all the money where the game takes half, and the events keep and return it, 32,767 at a time (`economy.add`'s most); what
a full wallet can't take waits for the next visit (this script is run by the tests, `CombatExamples`, as it's written here):

```lua
--!strict
-- The party falls: all its money is lost, kept for it on that floor.
game.hooks.add("vanilla:economy.spend", function(f: EconomySpendFields)
    if f.source == "defeat" then
        f.amount = f.held
    end
end)
game.events.subscribe("game.dungeon.defeated", function(e: DungeonDefeatedEvent)
    game.save.set("souls:lost", {dungeon = e.dungeon, floor = e.floor, money = e.money - e.money_left})
end)
-- Reaching that floor again gives it back; falling again first replaced it above. What the wallet can't hold yet stays kept.
game.events.subscribe("game.dungeon.floor_entered", function(e: DungeonFloorEnteredEvent)
    local lost = game.save.get("souls:lost")
    if type(lost) ~= "table" or lost.dungeon ~= e.dungeon or lost.floor ~= e.floor then
        return
    end
    local left = lost.money
    while left > 0 do
        local given = game.economy.add({amount = math.min(left, 32767)})
        if not given or given.added <= 0 then
            break
        end
        left -= given.added
    end
    if left < lost.money then
        game.ui.notify({message = "You found what you lost."})
    end
    game.save.set("souls:lost", if left > 0 then {dungeon = lost.dungeon, floor = lost.floor, money = left} else nil)
end)
```
