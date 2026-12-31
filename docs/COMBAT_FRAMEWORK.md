# Combat framework

The combat framework (`port/src/combat/`, `dc::combat`) is what packs build combat changes from, beside the weapon and item frameworks:
the actions' event tracks (docs/COMBAT_ACTIONS.md), the monsters' spheres, the damage hooks (docs/HOOKS.md), and what this page
describes. With no pack, the game plays as retail.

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
| Characters' attacks | their action tracks' `attack` events (`action_events.cpp`) | the character, the move (the event's, or retail's for the action), its action, event and point, the event's `poise` and `stamina` |
| Characters' shots | the `shot` events (Xiao's pebble, Ruby's spell, Goro's shockwave) | the event's, carried by the shot to each record it makes as it flies |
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
`stamina`. `vanilla:combat.monster_damage` takes its `move` and `step`, and `vanilla:combat.player_damage` its `move`, `action` and
`point` (docs/HOOKS.md), each of which a rule can match: a move, a combo's step, one monster's attack. So a rule can make a move hit
harder:

```json
{ "schema_version": 2, "kind": "hook_rule", "id": "mypack:heavy_charges", "hook": "vanilla:combat.monster_damage",
  "if": { "move": ["charged", "finisher"] }, "multiply": { "damage": 1.3 } }
```

**Trace.** With `DC_COMBAT_TRACE=1` each hit that lands on a monster or on the player is named, as `Toan finisher 5 (action 40, dcol1)`
or `monster 3 attack (action 12, dcol0)`, with its values where it has any.
