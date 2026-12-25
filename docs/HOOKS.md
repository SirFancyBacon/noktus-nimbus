# Hooks

Named places where the game makes a decision and lets mods take part (`port/src/hooks/`), after Jeffie's proposal 01. Each hook
declares what a handler sees and what it may change. The game computes its result as it always has, then the handlers adjust it,
and the game checks what they leave. With no handler a hook costs one check, so the game plays exactly as retail.

Handlers come from a pack's `hook_rule` documents: a fixed adjustment, no script. Scripts will add handlers of their own.

## Rules

`gameplay/hooks/<namespace>.<name>.json`, kind `hook_rule`, one rule a file, named for its ID (`:` as `.`):

```json
{ "schema_version": 2, "kind": "hook_rule", "id": "mypack:holy_vs_undead", "hook": "vanilla:combat.monster_damage",
  "if": { "element": "holy", "species": "#mypack:undead" },
  "condition": { "game_flag": 120 },
  "multiply": { "damage": 2 } }
```

- **`hook`**: which hook (below). A hook no build has refuses the rule.
- **`if`**: the hook's inputs a hit must have, each a value or a list of values; where the field's values are items or species, a
  tag (`#namespace:name`) stands for its members (docs/DOCUMENTS.md, "Tags"). Left out, it applies to every one. A value the field
  never holds (`"Toan"`, `"cold"`, an item that isn't a weapon, a species the game lacks: packs add none) refuses the rule; an
  item ID nothing loaded has is said and left out, so a rule can name another pack's items, and one left with no value at all is
  refused.
- **`condition`**: a condition in the quests' vocabulary (docs/DOCUMENTS.md, "Conditions"), checked each time the hook runs. (A
  `when` beside `kind` is every document's own: packs loaded, checked at start-up.)
- **`set`, `multiply`, `add`**: the outputs it changes, applied in that order on what the rule before it left.
- **`priority`**: -1000 to 1000, 0 if left out. Rules run highest first, then in the packs' load order.
- **Checked by the game afterwards**: each hook says what it keeps in range (`monster_damage` never below 0; a number that isn't one
  leaves the game's).
- A rule that can't be used (no such hook, a field the hook can't match on or let change, a tag where the field takes none, a rule
  changing nothing, a `vanilla:` ID, a file not named for its ID) is reported and left out. A later pack's file of the same rule
  replaces an earlier pack's.
- A handler that fails while the game runs is switched off for the session and reported, never stopping the game. One added while
  the hook runs waits for its next run, and a handler running the same hook again reaches no handler.

## The hooks

`darkcloud --dump-hooks FILE` writes every hook's declaration (kind `hook_points`): its ID, kind, inputs, outputs and the version
it came in. `tools/datapacks/hooks.json` is that file, kept in step by a test; the validator's schema is built from it.

| Hook | Kind | Where | Inputs | Outputs |
|---|---|---|---|---|
| `vanilla:combat.monster_damage` | value | every hit on a monster, after the game's formula (`CMonstorUnit::CheckDmg`), before it's rounded up and taken from its HP | `character` (`toan` to `osmond`, or `item` for a thrown item's hit), `weapon` (the character's weapon's ID, or a tag), `element` (`fire`, `ice`, `thunder`, `wind`, `holy`, `none`), `species` (the monster's ID, or a tag), `hp`, `max_hp`, `damage` | `damage`, never below 0 |

`monster_damage` notes: the rounding up and the Drain ability read the damage the rules leave; the Critical ability's one-in-a-hundred
blow still takes the monster's whole HP. A hit the rules bring to 0 shows the game's "no damage" mark, and one they lift from 0 loses
it.
