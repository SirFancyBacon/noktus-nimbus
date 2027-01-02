# Changelog

What changes for players, release by release. Nightlies list what's under Unreleased so far.

A change players will notice gets a line under Unreleased, in the group it fits (Added, Changed, Fixed), when it's committed. Before a
release, `tools/release/changelog.py release CHANGELOG.md <version> --date <YYYY-MM-DD>` turns Unreleased into that release's section
(docs/BUILDING.md, "Releases").

## Unreleased

### Added

- Mods: scripts lay out the random floors built from now on (`game.dungeons.set_layout`: rooms, the square they're placed in, their
  sizes) and ask for more rooms, monsters and treasure boxes (`game.dungeons.set_modifiers`), within the game's own tables.
  docs/DUNGEON.md, "Random floors".
- Mods: scripts draw a live monster in a colour for a while (`game.entities.tint`) and at half to three times its size
  (`game.entities.scale_set`, the calling pack's until it gives it back). docs/SCRIPTING.md.
- Mods: every call, event, hook and attached script's handler and decision says the game's version it came in (`since`), in
  `game.api.list()` and the dumps; docs/SCRIPT_API.md marks one that came later than 1.0.0.
- Mods: docs/MODDING.md, "What the dumps hold", gives every field of the script API and hooks dumps (`--dump-script-api`,
  `--dump-hooks`) for tool makers, each with a schema the source's copies are checked against.
- Mods: docs/MODDING.md, "A pack's folders", shows what goes where in a pack: its manifest, documents, strings, scripts, files in
  place of the game's and its own, and what a pack can't hold.
- Mods: docs/DOCUMENT_KINDS.md lists every kind of JSON document the game reads, those a pack holds and those it reads outside the
  packs: where its files go, its `kind` and version, how packs' copies of it combine and the doc that describes it, kept current with
  the schemas.
- Mods: a script's text for the player (notices, questions, boss cards, HUD bars, lines and values, actions' labels) may name a
  string of the pack's `lang/` files, shown in the player's language, with a fallback and up to nine values filled in
  (`{key, text, args}`). docs/SCRIPTING.md, "Text the player reads".
- Mods: docs/MODEL_FRAMEWORK.md, "Compressed pictures: the format", says exactly what a tool writes to give a pack's models
  BC7 and BC5 pictures, a quarter of the memory; a pack's picture the game can't read as one says why in the log.
- Mods: a pack's textures at the game's paths and their surface maps may be compressed for the GPU as its models' pictures are
  (BC7, normal maps BC5), a quarter of the memory; a picture `copies.json` lists is found at its copies compressed too.
  docs/MODEL_FRAMEWORK.md, "Compressed pictures: the format".
- Mods: docs/MODDING.md, "Commands", lists the game's exports for mod and tool makers (its tables, monsters' spheres, text, script
  API and hooks) and how to run them on Windows, Linux and the Flatpak.
- Mods: docs/MOONFACTORY.md says what stands here for each of Jeffie's MoonFactory operations: this game's call of the name or
  another, documents or hooks, or nothing in 1.0.
- Mods: scripts ask whether the game offers a call, an event, a hook or an attached script's handler (`game.api.supports`) and
  list all of them (`game.api.list`); docs/MODDING.md's promise of what stays working covers scripts and hooks. docs/SCRIPTING.md.
- Mods: scripts send the player from a town to a town or dungeon the world map offers, as its Move menu does
  (`game.world.transition`). docs/SCRIPTING.md.
- Mods: scripts play the game's own effects at a point in a dungeon: a bomb's blast, healing sparkles, a blow's or a guard's hit
  marks, a bullet's hit (`game.effects.burst`). docs/SCRIPTING.md.
- Mods: scripts deal a monster damage as a hit with no character (`game.combat.damage`), its hit or death handlers running as a blow's,
  and slow or stop it (`game.combat.status_add`). docs/SCRIPTING.md.
- Mods: scripts read the floor's live monsters by handle with their life, stats and position (`game.entities.query`, `get`), set
  their stats, shove them (`set_stats`, `knockback`) and find those within a sphere (`game.physics.query`). docs/SCRIPTING.md.
- Mods: Toan's and Ungaga's first swing of a combo can cost stamina and need it too: `vanilla:player.stamina_cost` is asked as it
  starts while a handler is active (retail's 0 each; nothing asked without one). docs/COMBAT_FRAMEWORK.md, "Stamina".
- Mods: elites: a custom species can stand in for some of another species' spawns (`elite_of`, `chance`), loaded beside it on its
  floors; floors without one play as retail. docs/ENEMIES.md, "Elites".
- Mods: packs can add monster species of their own (gameplay/enemies/custom/): each plays as a retail species' model, script and
  attacks with its own stats, poise and name in each language (and, if it likes, its own model on its base's skeleton), goes on
  floors by its ID, and has its own bestiary entry, kept in saves by ID. docs/ENEMIES.md, "Custom species".
- Mods: docs/COMBAT_FRAMEWORK.md lists everything a combat mod works with (documents, hooks, events, calls) and how a Dark Souls
  overhaul is built from them, with a script for losing the party's money at a fall and getting it back; the examples hold a
  document and a rule of each combat kind.
- Mods: weapons and items in combat: a `weapons` row (or a custom weapon) scales the poise damage its hits deal, what its attacks cost
  the action gauge and what a guarded hit costs (`poise_scale`, `stamina_scale`, `guard_cost_scale`), and an `items` row can make a
  quick slot's use cost stamina (`stamina_cost`), refused when the gauge can't pay. docs/ITEM_FRAMEWORK.md, "Weapons in combat" and
  "Using items".
- Mods: hyper armour and invincibility: an action's `armor` and `invincible` windows (gameplay/combat/actions.json), and
  `vanilla:combat.player_damage` can take an armoured hit without a reaction, keep the action gauge, and give a moment's immunity.
  docs/COMBAT_FRAMEWORK.md, "Armour".
- Mods: a guard that costs stamina and can break, and a perfect guard: `vanilla:combat.player_damage` takes a guarded hit's cost from
  the action gauge (more than is left breaks the guard into a flinch) and can deal poise damage back to the monster, with the
  rules' `perfect_guard` window for timing. docs/COMBAT_FRAMEWORK.md, "Guard".
- Mods: the action gauge is stamina packs can change: what each attack needs and costs (`vanilla:player.stamina_cost`) and how fast it
  refills (`vanilla:player.stamina_regen`), and scripts read and set it (`game.player.stamina_get`, `stamina_set`).
  docs/COMBAT_FRAMEWORK.md, "Stamina".
- Mods: monsters can have poise (gameplay/enemies/species.json's `poise`): a meter that attacks' poise damage empties, which hits make
  them flinch (every, heavy or none), and a knockdown or stagger as it breaks, downed and staggered monsters taking more damage. The
  shared numbers are a document of their own (gameplay/combat/rules.json), and `vanilla:combat.enemy_poise` lets rules and scripts change
  a hit's poise damage. docs/COMBAT_FRAMEWORK.md, "Poise".
- Mods: scripts can knock a monster down, stagger it, or have it play its own motions by name, then give it back to its script
  (`game.enemies.down`, `stagger`, `play`, `release`, `list`, `get`); a downed monster lies where it fell and can be hit there. Enemy
  events carry a handle for the monster; `game.enemy_downed`, `game.enemy_staggered` and `game.enemy_recovered` tell its state. docs/COMBAT_FRAMEWORK.md.
- Mods: every hit knows what made it: the move (combo, finisher, charged, shot, a monster's attack by its action and point...), its step,
  and the poise and stamina damage an action's or a monster's attack gives it. Hit events and the damage hooks carry it, so a rule can make
  charged attacks hit harder. docs/COMBAT_FRAMEWORK.md.
- Mods: each monster's stats as a document packs can patch (gameplay/enemies/species.json): life, defence, hardness, experience,
  money, stolen and rare items, family, damage taken by element and by character, and knockback. docs/ENEMIES.md.
- Mods: `game.dungeon.door_opened` and `game.dungeon.door_locked`, a locked room door opened with its key or tried and left shut.
  `game.item_removed` now also tells items sold to a shop (`sold`) or thrown in the bin (`discarded`). docs/SCRIPTING.md.
- With Physics on Enhanced, your character's feet stand on slopes and stairs, and so do the villagers' in town, indoors, in the Sun and Moon
  Temple's courtyard and in the story scenes, and most two- and four-legged monsters' in the dungeons: each foot is set on the ground under
  it, the knee bending to suit and the sole tilting to the slope, the body lowered to the lower foot, and a stepping foot keeps its stride;
  the dragons, Dran and the Black Knight's mount, on four legs, tip their bodies to the slope. Original keeps the PS2's straight legs. Packs
  can name a monster's legs where the game can't find them (gameplay/visuals/legs.json).
- With Physics on Enhanced, your character takes a door's handle as the door opens, where a pack's remade house marks it (`door_handle`
  markers in its model): stood at the handle, the hand reaching onto it. Original keeps the PS2's motion.
- New Game asks for the new game's own options right after you name the hero: Element Quick Select, the Button Layout, the Camera, the
  Quality of Life switches and the Weapon Tablet. They belong to that game, and Options changes them for the game you're playing.
  A mod can hold one of them at the value it needs while it's on: the row shows greyed with the mod's name, and switching the mod off
  gives your choice back (`"holds"`, docs/DOCUMENTS.md).
- Character saves: each game you begin at New Game keeps its saves together. Load opens at your characters, each a card with its
  number and its newest save's name, town, play time and party, and choosing one opens its saves; each character has its own
  autosave. Your saves so far become your first character.
- Improved Weapon UI, a built-in pack: the Customize screen's weapon board as one chiselled stone tablet, the weapon's slots, WHp, Abs and
  stats, elements and strength against each monster on it together, in sharp lettering in every language, the bars cut into the stone and
  each row's attachment set in a socket. Off until you switch it on in Options, Mods, Improved Weapon UI, which takes effect at once. Packs
  can stand in for the game's screens the same way, and put the same carved bars on any panel.
- The game's own packs (High Detail Meshes) draw their pictures compressed for the GPU, in about a quarter of the memory, looking as before;
  packs' remade models can be compressed the same way (`noktus-convert compress-pack`).
- With the Modern camera, lock-on keeps the camera smoothly behind you facing the target (the right stick leaves it be), and your
  character turns smoothly as you walk and runs by how far you push the stick in any direction, rather than sooner on the diagonals.
  Original keeps the PS2's.
- Options, Controls, Controller Layout: a picture of the controller you use, with its own button symbols, showing what each button
  does in Type A or Type B (left and right to compare); the keyboard's keys as a list.
- A second button layout (Options, Controls, Button Layout: Type B), as in modern action games: R1 attacks, L1 guards, Cross opens
  and talks, R3 locks on (or turns the camera behind you), flicking the right stick changes target, and L2 looks in first person.
  Type A, the default, is the PS2's layout. Menus keep Cross to confirm and Circle to go back. On the keyboard and mouse, Type B
  attacks with R1's key (F or X), and a left click opens and talks.
- A modern camera (Options, Controls, Camera: Modern, the default): the right stick turns and tilts the camera smoothly at a speed
  you set (Camera Speed X and Y), the stick up looking up (in first person too), and the camera stays where you put it (Camera
  Auto-Turn brings back the swing behind you as you walk). Original keeps the PS2's camera. If you had Invert Stick Y or Invert Gyro Y
  on to look up with the stick up, it's switched off once, as Modern already does that.
- Every number the game shows (the HUD's, the hit numbers, the floor plate, the menus' counts, money and weapon values) is drawn
  from a smooth font of its own, Chronicle Digits, at the screen's detail, each set in its painted colours, outline and slant; the
  money in its lit metal, the hit numbers on their drop.

- High Detail Meshes: Norune's entrance gate is remade: timber posts and lintel, riveted iron collars with their fire cups, the low
  gate, and the village sign repainted at high resolution.
- Mods: a pack can run Luau scripts. Its `scripts/main.luau` runs as the game starts, sandboxed, and can subscribe to events (the game
  starting and closing, so far) and wait some ticks; each pack has a budget of time a tick and of memory, and a script's error is
  reported without stopping the game. docs/SCRIPTING.md.
- Mods: scripts read and change the save: money, items, the party's life and water, story and map flags and the game's numbers
  (`game.economy`, `game.items`, `game.party`, `game.player`, `game.world`), as a quest's steps do. docs/SCRIPTING.md, "Calls".
- Mods: scripts read and change the party's weapons: a weapon's stats and every copy held (`game.weapons.get`), give one to its
  owner as a treasure box does (`give`), and set a held copy's durability, ABS and stats within the game's own caps
  (`durability_set`, `abs_add`, `stats_set`). docs/SCRIPTING.md, "Calls".
- Mods: scripts cure a character's ailments as a cure item does (`game.player.status_remove`), set or top up water
  (`thirst_set`), read a playable character (`game.characters.get`), and change the character being played in a dungeon where the
  party ring would allow it (`game.party.set_active`); `game.party.active_changed` says when the party ring, the menu, a knock-out or
  a script changes the character being played.
  docs/SCRIPTING.md, "Calls".
- Mods: scripts read a shop's goods and prices (`game.shops.get`), a dungeon's floors and the deepest reached
  (`game.dungeons.get`) and the numbered save and character being played (`game.save.slot_id`, and `game.save.loaded`'s
  `character`); start and advance their pack's quest documents
  (`game.quests.start`, `advance`) and read any quest (`get`); and play one of the game's sound effects (`game.audio.se_play`).
  docs/SCRIPTING.md, "Calls".
- Mods: scripts show the player a notice in the game's own message window (`game.ui.notify`): a dungeon's at the bottom right, where
  its hints show, a town's at the bottom, where "Got the Bread" shows; one at a time, while no menu, talk, event or message of the
  game's has the window. docs/SCRIPTING.md, "Calls".
- Mods: scripts put bars and lines of text on the HUD (`game.render.bar_register`, `layer_register`): at the top left, under the
  dungeon's status and in towns too, each bar the HUD's own gauge with its label and how full it is, and one boss bar wide at the
  bottom. A pack's own HUD scene can show values its script sets (`game.ui.hud_set`). docs/SCRIPTING.md, "Calls".
- Mods: scripts ask the player a question in the game's own window (`game.ui.choice_open`): a title over up to six options, the hand
  on one, its details in the help window, in towns and dungeons, play held while it's up; the answer is `game.ui.choice_made`.
  docs/SCRIPTING.md, "Calls".
- Mods: scripts bind keys of their own (`game.input.bind`, `state`, `consume`, with contexts) and read the sticks (`input.axis`). A
  pack's keys are listed on the Options' Mods page under the pack, where the player can rebind them; a pack can't take a key the game
  already uses, and its keys only count while walking freely. docs/SCRIPTING.md, "Calls".
- Mods: scripts hear the game's events: a monster hit, killed or placed, an item picked up or used, a treasure box opened, a villager's talk,
  a town's event, a floor built or begun, a fish caught or lost, a map left or entered, a day passed, a save loaded, a new game, a quest's
  stage changed. An event no script listens for costs nothing. docs/SCRIPTING.md, "Events".
- Mods: scripts attached to things, as Papyrus attaches them in Skyrim: a `script_attach` document gives a pack's script to items, monster
  species, dungeons, towns or fish (by ID or tag), with values for the properties it declares; each thing gets its own instance, and the
  script's handlers (`on_used`, `on_defeated`, `on_entered`...) hear that thing's events. docs/SCRIPTING.md, "Scripts attached to things".
- Mods: scripts keep values for the player across every save (`game.save.profile_get`, `profile_set`), in the save folder's
  `script_profile.json`. docs/SCRIPTING.md, "State in saves".
- Mods: a script's handler on `vanilla:shop.stock` changes what a shop sells: the goods as a list of `{item, price}`, which it may
  change, add to or take from. docs/SCRIPTING.md, "Hooks".
- Mods: an attached script takes part in the game's decisions about its thing with `decide_` handlers: an item's price
  (`decide_price`), a species' damage (`decide_monster_damage`), a villager's talk (`decide_talk`)...; and scripts attach to
  villagers, by their town and number (`vanilla:norune/3`). docs/SCRIPTING.md, "Scripts attached to things".
- Mods: scripts take part in the game's decisions: `game.hooks.add` gives a hook (a hit's damage, a death's drops, a box's item, a
  price...) a handler that sees its fields and changes what it decides, as a rule would, with code; on an event (a monster's death, a
  spawn, a pickup, a talk, a map change...) it can cancel it or change what it allows before it happens. docs/SCRIPTING.md, "Hooks".
- Mods: scripts hear the time of day turn as the player walks a town (`game.time.period_changed`: morning, day, evening, night), a
  save written (`game.save.written`), a character join the party (`game.party.joined`), a Georama part's copies gained
  (`game.georama.part_obtained`), a part set down (`game.georama.piece_placed`), a new deepest dungeon floor
  (`game.dungeon.floor_reached`), a knock-out (`game.player.knocked_out`) and a building gone into and left
  (`game.world.interior_entered`, `interior_left`), a Revival Powder bringing a character back (`game.player.revived`) and a
  weapon breaking (`game.weapon.broken`), and the story's flags and numbers and a map's flags changing
  (`game.story_flag_changed`, `story_value_changed`, `map_flag_changed`), items given and taken by a town, a quest or a script
  (`game.item_given`, `item_removed`), a shop left (`game.shop.closed`), the thirst warnings (`game.player.thirst_changed`) and
  a party sent back to town (`game.dungeon.defeated`), a dungeon's program ending (`game.dungeon.event_ended`) and a weapon
  levelled up or turned into a Synthesis Sphere (`game.weapon.upgraded`, `synthesized`), a town's program ending
  (`game.town.event_ended`), a floor's back side gone into or left (`game.dungeon.back_floor`), a mode about to start
  (`game.scene.will_enter`), a boss or story floor cleared (`game.dungeon.floor_cleared`), an Atla part's board filled
  (`game.georama.part_completed`), a fishing prize taken (`game.fishing.exchanged`), ABS a weapon gains from a
  kill or a dungeon circle (`game.weapon.abs_gained`), an item sold to a shop (`game.shop.sold`),
  a weapon equipped (`game.weapon.equipped`), the party's place changing (`game.world.location_changed`) and the party's money changing, with what changed it
  (`game.money.changed`), a Georama part put away or picked up (`game.georama.piece_removed`), an Atla board's element set or
  taken off (`game.georama.element_changed`), an Atla collected in a dungeon (`game.georama.atla_collected`), a hit on the
  player once its damage is taken (`game.player.hit`), a villager's request met or no longer (`game.georama.request_changed`),
  an item bought from a shop (`game.shop.purchased`) and a weapon built up into its next form (`game.weapon.built_up`). docs/SCRIPTING.md.
- Mods: a script can stop the player setting a part down in the Georama, or hear it set down (`vanilla:georama.place`), and a
  pack's rule or script can keep a part off places the game would allow, the cursor showing it can't stand there
  (`vanilla:georama.part_allowed`). docs/HOOKS.md.
- Mods: a pack's rule or script can lift a dungeon floor's limit on the party, or give it one of no weapon change or thirst, as the
  floor starts (`vanilla:dungeon.floor_limit`); the floor select warns of it. docs/HOOKS.md.
- Mods: a pack's rule or script can change money the game gives the party: picked up in a dungeon, paid for a sale or a deal,
  given by the money circle or a quest (`vanilla:economy.gain`), and money it takes: a purchase or deal, the escape fee, a thief's
  hit, the money circle, defeat, a quest (`vanilla:economy.spend`). docs/HOOKS.md.
- Mods: a pack's rule or script can allow or refuse each of a weapon's build-ups (`vanilla:weapon.can_build_up`). docs/HOOKS.md.
- Mods: a script can show a boss's card in a dungeon, lettered as the game's boss captions are, play held while it shows
  (`game.ui.boss_card`). docs/SCRIPTING.md.
- Mods: a scene document can letter one line fitted to its room (`caption_line`, docs/UI_FRAMEWORK.md).
- Mods: a scene document can letter its text in the bosses' name font, Cinzel's weight 500 (`"boss"` among its fonts).
  docs/UI_FRAMEWORK.md.
- Mods: a script can keep a seed for the next random floor built, which builds it once (`game.dungeons.set_seed`). docs/SCRIPTING.md.
- Mods: a pack written for MoonFactory says so in its manifest (`"compat": "moonfactory"`), and its scripts hear the three events whose
  MoonFactory meaning differs from ours by that meaning. docs/SCRIPTING.md.
- Mods: a pack's rule or script can change how fast thirst drains in a dungeon (`vanilla:player.thirst_drain`), asked only as the
  character, the floor or the weapon changes. docs/HOOKS.md.
- Mods: scripts keep state in the save: each pack a store of its own (`game.save.get`, `set`, `migrate`), written as the game saves and
  read back as a save loads. docs/SCRIPTING.md, "State in saves".
- Mods: `DC_PERF_SCRIPTS=1` puts the scripts' time a tick in the log every 300 ticks, its mean and worst, and of it the packs' own
  turns, their hook handlers and the events' payloads. docs/SCRIPTING.md, "Time and memory".
- Mods: docs/SCRIPT_API.md lists every call, event (with its payload) and hook scripts can use, and `tools/datapacks/noktus.d.luau`
  declares them for luau-lsp, so an editor checks a script as it's written. docs/SCRIPTING.md, "Checking scripts in an editor".
- Mods: hooks, places where the game makes a decision and a pack takes part. The first is a hit's damage on a monster: a pack's rule can
  multiply, add to or set it, for a character, a weapon (or a tag of weapons), an element, a monster (or a tag of monsters), and only while
  a condition holds (`gameplay/hooks/`). docs/HOOKS.md.
- Mods: a pack's rule can change what an item costs or fetches in a shop: by shop, keeper, item (or a tag of items) and buying or
  selling (`vanilla:shop.price`). docs/HOOKS.md.
- Mods: a pack's rule can change what a treasure box holds and its trap once the game has filled it: by dungeon, front or back
  floor, box size and item (or a tag of items). A weapon makes the box large; only large boxes have traps
  (`vanilla:dungeon.chest_fill`). docs/HOOKS.md.
- Mods: a pack's rule can give a random floor its seed, so the floor's rooms, stairs and boxes come out the same each visit while the
  party, the weapons held and the packs' box lists and chest rules are the same (`vanilla:dungeon.floor_generating`). docs/DUNGEON.md, "Random floors".
- Mods: what a monster's death drops: a pack's rule can give another item (or none) and more or less money, by the monster (or a tag of
  monsters), by what the game dropped, by who made the kill and with what weapon (`vanilla:enemy.drops`). The game's own rolls stay as
  they were, and no rule can take away a floor's key. docs/HOOKS.md.
- Mods: a pack's rule can change how much an item gives as it's used from the item menu or a quick slot: the HP it heals, the
  water, the max HP, max water, defense or bag places it adds, by item (or a tag of items), effect, character and menu or quick
  slot (`vanilla:item.use_amount`). No rule can turn a gain into a loss or make a loss larger; the game's caps stay. docs/HOOKS.md.
- Mods: a pack's rule can change what a hit on the player does: by character, monster (or a tag of monsters), a blow, a shot or
  anything else, the kind of hit, whether it was guarded and whether it takes half the HP (`vanilla:combat.player_damage`). A guarded
  hit can be given chip damage through the guard. The game's own roll for ailments and drained money stays as it was. docs/HOOKS.md.
- Mods: a pack's rule can change what a villager says: another line of the town's message file, or one the pack adds in its language
  files in every language it gives, by town, villager, the line the game would show and whether it answers a choice, and only while
  a condition holds (`vanilla:dialog.talk_line`). The talk itself still happens as the game has it. docs/HOOKS.md.
- Mods: a quest can count the monsters the player kills, of the species it names (or a tag of them), into its own numbers: its
  `monsters_killed` counter. docs/QUEST_FRAMEWORK.md.
- Mods: a quest can count the items the player picks up from the world (off a dungeon floor, stolen from a monster, out of a
  treasure box or a town's item box), of the items it names (or a tag of them), into its own numbers: its `items_picked_up`
  counter, the first use of the new `vanilla:item.pickup` hook. docs/QUEST_FRAMEWORK.md, docs/HOOKS.md.
- Mods: a quest can count the items the player uses (from the item menu, the weapon menu or a dungeon quick slot: eaten, drunk,
  thrown, a powder on a weapon), of the items it names (or a tag of them), into its own numbers: its `items_used` counter, the first
  use of the new `vanilla:item.use` hook. docs/QUEST_FRAMEWORK.md, docs/HOOKS.md.
- Mods: how many of an item a quick slot's stack holds: `quick_slot_max` on an item's row (1 to 99; retail's 9 without it), honoured by
  the item menu wherever it stacked to 9. docs/ITEM_FRAMEWORK.md, "Quick slots".
- Mods: a pack can add a bag item to the game's groups of items that can't be thrown away or sold, that are thrown, and that are eaten or
  drunk (`#vanilla:trait/kept`, `throwable`, `consumable`), and the game treats it so: a quest item of its own the trash refuses and
  shops won't buy, say. docs/DOCUMENTS.md, "Tags".
- Mods: shops' stock as documents. A pack can add its items and weapons to a shop (up to 60 goods; past 20, the shop board grows and scrolls), take goods out or replace a shop's list, give an
  entry its own price in that shop, sell it only once a condition holds (a floor reached, an event done) or only while the party doesn't
  have one, and make a shop of its own that a quest opens and other packs can add to. Several packs adding to one shop all keep theirs.
  The game's shops sell what they always did. docs/SHOPS.md.

### Changed

- Mods: a tag's or a script attachment's `of` takes `species` and `monster` alike, one kind; the docs and the current examples say
  `species`.
- Mods: a pack whose ID is `vanilla` or `game`, the game's own namespaces, isn't loaded; the launcher and the log say why.
- High Detail Meshes: Wise Owl Forest's repainted bark and its surface maps are held compressed on the GPU as the pack's models'
  pictures are, about 36 MB less video memory, drawn the same.
- The bosses' names, as each fight begins, are lettered sharp at any screen size in the bosses' name font (Cinzel's weight 500), in
  place of the disc's pictures, in every language, over a soft shadow that fades out from the letters, its strength still Boss
  Name Shadow's.
- The weapon menu's build-up page no longer draws random numbers as it shows a weapon's build-ups; what it shows is unchanged.
- The game reacts to the pad, the keyboard and the mouse a tick sooner (about 16 ms at the default 60 ticks a second): it reads
  them right after they are polled, where the PS2 read them a tick late.
- The launcher's Mods page also shows what went wrong with packs while the game ran (a script's errors, a hook's refusals), written as
  the game closes; before, only what the game found as it started.
- Mods: a pack's model now replaces only the parts of the game's model it names; the rest stay the game's own. A model that left a
  part out to hide it needs an empty object of that part's name instead. docs/MODEL_FRAMEWORK.md, "Only the frames it names".

### Fixed

- Mods: the mod report no longer says one pack's scripts, combat rules, monsters' spheres or legs are used instead of another's:
  the game reads every pack's (each pack's scripts from that pack); a monster species two packs' spheres or legs give otherwise is
  reported as a conflict.
- Mods: a picture compressed by `noktus-convert compress-pack` that was opaque no longer comes out a level short of whole in many of
  its texels, which made a texture drawn from it see-through and cast no shadow.
- Mods: when a weapon wears out and the starting weapon takes its place, `game.weapon.broken` is now heard before
  `game.weapon.equipped`, not after.
- Houses in Norune, Matataki and Muska (and their sub maps) no longer keep the game's painted shade over their walls and at their foot,
  in town and in Georama, where the real sun shadows fall instead.
- In the Wise Owl Forest, a thin dark line no longer runs across the ground where two parts of the floor meet, and the soil's soft edge
  there is as wide all along it.

## 1.0.0-rc.6 (2026-12-24)

### Added

- Mods: a pack can be shared as a ZIP and used as it is: put `<name>.zip` in the Mods folder, or use the launcher's new Add a pack (ZIP)
  button, and turn it on in the Mods page. docs/DOCUMENTS.md, "Packs".
- Options, Mods: the packs' own settings. Each pack with settings is listed; choose one to open its page, where its settings are
  and Reset Page resets that pack only. Quality of Life's four changes can each be turned off there: Party Healing, Bag Auto Repair,
  Steady Favourite Food and Repair Powder Slot. A pack declares switches, choices and numbers in its manifest, and the choices apply at
  the next start. docs/DOCUMENTS.md, "Pack settings".
- Mods: conditions beyond quests. Any document can say when it applies (`"when": {"pack_loaded": "otherpack"}`), and a dungeon's box
  list entry can be drawn only while a condition holds (a game flag, a floor, a dungeon, the party's size, the items carried). Quests gain
  `pack_loaded`, `party_size_at_least`, `in_dungeon` and `floor_between`. docs/DOCUMENTS.md, "Conditions".
- Mods: tags, groups of items, monsters or fish that any pack can add to (`gameplay/tags/`), named in loot and enemy floor lists and in
  a quest's `has_item_with` as `#mypack:name`; the game's item traits are tags too (`#vanilla:trait/fish`). docs/DOCUMENTS.md, "Tags".
- Mods: a pack can bring its own music: recordings (WAV, FLAC or Ogg Vorbis) that play in place of the game's songs, named in
  `gameplay/audio/music.json`, whatever Audio, Soundtrack says; under Custom the player's own recordings still win. Two packs giving the
  same song are reported in the launcher's Mods page. docs/SOUNDTRACK.md, "From packs".
- Mods: a quest can show a pack's own UI scene in a conversation (a notice board, a menu), drawn in the game's own look, chosen with
  the pad or the mouse; its buttons and lists can move quests on, set flags, play sounds and open other scenes, and a UI theme of the
  pack's own can restyle its scenes. A pack's scene can also sit over play in towns and dungeons as part of the HUD (a quest tracker,
  a counter), showing live values such as a quest's progress, the money or an item's count, or be a page of the Journal of its
  own. A scene can show the pack's own pictures (PNG or KTX2). docs/UI_FRAMEWORK.md, "Scenes from packs".
- Mods: models from packs are drawn with every map a standard glTF material has: normal, occlusion, roughness, metal
  (which reflects its surroundings in its own colour) and light of its own, in the world and in the weapon menu, with
  highlights from fires and lamps as well as the sun. The maps may be inside the `.glb`, as Blender exports it, or
  files beside it; before, those inside were ignored. A material that leaves its metallic factor out is now metal, as
  glTF says: write 0 for one that isn't.
- Mods: a pack model's glow can move: its emissive texture's place (`KHR_texture_transform`), animated with its colour and
  strength through `KHR_animation_pointer`, as Blender exports an animated Mapping node and Emission, repeating. A material
  that's blended by its alpha and has a finish is drawn as clear glass, its reflections kept whole over what's seen through
  it. docs/MODEL_FRAMEWORK.md, "Moving light" and "Glass".
- Mods: a pack model's pictures may be KTX2 (one level of RGBA8, as the game's own data holds its textures), inside the `.glb` or
  beside it; the game's textures unpack about six times faster as KTX2 than as PNG. A picture the model names as a PNG is found as the
  KTX2 of that name beside it, so a pack can ship its pictures as KTX2 without changing the model. docs/MODEL_FRAMEWORK.md, "Checks".
- Mods: a pack model's skinned mesh can be bound where the game's own joints rest: mark its node `"game_rest": true` in its extras
  (a Boolean custom property in Blender), give its vertices in its node's space as for a rigid mesh, shaped as the game's model rests,
  and weigh them to the game's joints by name; the game works out the binds. A slingshot's band can stretch as the game's own does
  when the character draws it. docs/MODEL_FRAMEWORK.md, "Datapacks".
- The Georama menu's Journal takes the mouse, as the battle menu's does: click a category, a topic or a page, turn the Bestiary's and
  the Fish page's pages with their arrows, and go back with the right button. The mouse wheel moves through the Journal's categories.

### Changed

- Custom soundtrack and packs' music: a recording now plays from the first time its song starts, however long it is, where before the
  game's own song played that first time (and again after two others, or after one long one). Recordings are decoded as they play and
  resampled to 48 kHz with a better filter, and Ogg Vorbis files are no longer cut to 16 bits first. docs/SOUNDTRACK.md.
- Menus: metal on a pack's models, such as weapons in the weapon menu, reflects a soft studio of lights rather than a plain sky and
  ground, so a blade shows light and dark bands that move along it as it turns. Rougher metal shows them blurred.
- Ambient occlusion: something standing in front of a wall or the floor, such as a lamp, a person or a step, no longer leaves a dark
  halo on what's behind it. The shade stays where things meet.
- Rivers and lakes no longer show the old water texture's tiles and seams on their surface: they keep its colour, with the new water's own
  waves and reflections. Waterfalls keep it as before.
- The load and save screens' single-digit file numbers sit centred in their tab, rather than leaving a gap after "FILE".
- The Generated Vegetation pack is now High Detail Meshes, as it will hold more than plants, and Options, Display, Vegetation is now
  High Detail Meshes, On or Off. Your choices carry over.
- Mods: a pack list naming `generated_vegetation` reads as naming `high_detail_meshes`, in its place.
- High Detail Meshes in Wise Owl Forest is lighter on the GPU: the canopy overhead, the ivy on the trunks and the moss garlands are built
  from fewer, larger painted leaf clusters, and leaves are lit once where they overlap rather than once a leaf, for about half the frame's
  GPU time there (looking the same). The ivy's leaves sit a little flatter on the bark than before.
- High Detail Meshes reaches the title screen's demo, which showed the game's flat plants: Wise Owl Forest's ferns, canopy and vines,
  and the tree house's ferns and canopy, are the new ones there too, and so are the forest's last floor's. The tree house's canopy and
  ferns keep its own colours, greyer overhead and a brighter green below.
- High Detail Meshes: Matataki's trees have whole crowns of real leaves, shaped as the game's, and ferns at their feet, and the single
  trees it drew as flat pictures (seen from Georama) are whole trees with trunks.
- High Detail Meshes: the Treant's grove has the new plants, green while it lives and withered, dry and brown before.
- High Detail Meshes: Matataki's rope handrails are real ropes, sagging between their posts, rather than flat pictures.
- High Detail Meshes: the iron chains hanging at the Dark Genie's castle, in the story and in the title screen's demo, are chains of
  real links rather than flat pictures.
- High Detail Meshes: Norune's fences round its houses are split-rail fences of rough round logs, lashed with rope at their posts,
  rather than flat boards, and so are the fences it drew as flat pictures, along the windmill's hill and round the mayor's grounds.
- High Detail Meshes: Norune's and Matataki's tree trunks are round, Matataki's branches too, rather than a few flat sides, in a bark of
  our own with deep winding furrows, laid at its real size, the branches inside their crowns in the same bark (Matataki's distant single
  trees' trunks too), and moss climbing their feet as the originals' do, a carpet of cushions with the bark showing through.
- High Detail Meshes: Norune's and Matataki's trees' leaves (the tree house's distant trees too) are a little brighter, and Wise Owl Forest's
  hanging moss a little darker, nearer the original's.
- High Detail Meshes: Wise Owl Forest's great trees have bark painted anew at four times the detail, deep-fissured, with its bands and
  strips of moss where the original's are, and the planks, log ends and bark beside it too.
- High Detail Meshes: moss grows over the tops of Matataki's signs, their boards and lettering as the original's.
- High Detail Meshes: Queens' and Muska Lacka's palm trunks are round, rather than a few flat sides, in a photographed palm's bark, ringed
  where their old leaves were; their harbour and desert scenes' too.
- High Detail Meshes reaches Muska Lacka's desert scene's palms.
- High Detail Meshes: the palms' crowns are broad drooping umbrellas as the originals are, rather than small thin stars.
- Ground grass grows in the story's grassy places outside the towns too: round the tree house, in the Treant's grove, on the hillside road,
  in the temple's courtyard and by Muska Lacka's desert oasis.
- High Detail Meshes: lichen grows over the painted growth at the feet of the Demon Shaft's walls and pillars.
- High Detail Meshes: plants out of view aren't drawn (their shadows still fall), about a tenth less GPU time in Wise Owl Forest.
- High Detail Meshes: the yellow moss over Matataki's eaves and down its walls is a carpet of moss, not round leafy bushes sitting on the
  roofs.
- High Detail Meshes: ivy leaves (Wise Owl Forest's trunks, Matataki's eaves) all grow from their vines, none with its stalk in the air.
- High Detail Meshes: Matataki's ivy and creepers hang from its eaves, fences, houses and wells as strands of real leaves rather than flat
  cards.
- High Detail Meshes: Matataki's tufts of yellow grass on its roofs, rocks and ledges are real tufts of blades rather than flat cards.
- High Detail Meshes reaches the opening's Norune, Queens' harbour scenes, Muska Lacka's desert scene (its agaves) and the ending's hillside
  road, which still showed the game's flat plants.
- High Detail Meshes reaches Wise Owl Forest's story scenes and its boss's clearing, which still showed the forest's flat plants.
- High Detail Meshes: Wise Owl Forest's great trees' trunks and branches are smoothly rounded rather than a few flat sides, in a bark of
  our own laid at its real size, with the original's moss as a layer of its own round their feet and along their branches.
- High Detail Meshes: Wise Owl Forest's rock piles are made of finer, rugged boulders that keep the original's faces, in a newly painted
  mossy stone, each where the game's rock was; the boss floor's and its clearing's piles too.
- For modders: a pack's `copies.json` has one file of the pack also stand at other paths (the same picture in other areas' folders), so a
  pack holds a replaced picture once.

### Fixed

- Black specks no longer show on the ground between a fern's fronds, and the shade under fronds lying close over a bank is softer.
- The launcher no longer lists a second, switched-off Generated Vegetation pack when this version is unpacked over rc.5's folder: the old
  pack left behind is High Detail Meshes under its old name, and isn't listed.
- The game no longer writes the original's debug lines to its log on every hit on a monster and every kill, and as a floor's key and
  its bees are set up.
- A motion that jumps or loops to a frame its keys don't reach no longer reads past the end of its keys, and one jumping back to its
  first frame no longer risks a crash; the game's own motions pose as before.
- Mods: a pack's model of the Tall Hammer, whose file has two frames named alike, is drawn the right way up; before, it was upside
  down. A pack's skinned model listing a joint before its parent (the game's own Flamingo and Matador, exported) is drawn; before, it
  was left out.
- With the mouse on the save and load lists, the save under the pointer is the one chosen, wherever the list has scrolled, rather than one
  further down the list.
- Mods: a quest document's page followed by `"back"` now shows, over the page it goes back to; it was dropped as the conversation went
  back.
- High Detail Meshes: Muska Lacka's palms that stand close together are each a palm on its own trunk, rather than two or three taken as
  one wide crown.
- The autosave's tab on the save and load screens says AUTO, rather than "Auto" written over the painted FILE.
- In Spanish, the name screen has its title, REGISTRAR NOMBRE; the game's own Spanish picture has none.
- The question whether to throw away an item dropped with the mouse is in your language, in a window wide enough for it.
- The title's flying light no longer leaves a last spark of random brightness behind it.
- An event's colour over the picture in a dungeon reaches the bottom of the screen, rather than leaving a strip there untinted.
- High Detail Meshes: Wise Owl Forest's ivy no longer sinks into the trunks it climbs.
- The lamps on Gaffer's wagons in Norune no longer show their flames through the canvas when seen from behind.
- Towns no longer pop parts of themselves in as you walk and turn: the whole town is always drawn, Matataki's far side and Queens'
  other districts included.
- Seen from below, the flames in Norune's sconces and on the pillars at its cave's entrance no longer show through the front of what
  holds them.
- The Generated Vegetation pack, now High Detail Meshes, is turned on for players who had saved their packs in the launcher's Mods
  page, once, as it is for everyone else: the setting for it did nothing without it. If you turned it off there in rc.5, it comes
  back on: turn it off again in the Mods page, or set Options, Display, High Detail Meshes to Off. Without the pack, that row now
  says Pack Off. A pack the game newly ships turned on is now turned on the same way, below your own packs, and one you then turn off
  in the Mods page stays off.
- Windows: the game started from the launcher opens in front, taking the keyboard and controllers, rather than behind until clicked.
- Opening the menu with too many weapons, after leaving it last on the active items, no longer starts with the cursor off their slots: it
  starts on the weapons' board.

## 1.0.0-rc.5 (2026-12-09)

### Added

- A Generated Vegetation pack: Norune's trees get crowns of real leaves on branches grown from the trees' own trunks, its shrubs cones
  of real leaves, Matataki's bushes and hedges domes of real leaves, Queens' and Muska Lacka's palms crowns of feathered fronds on
  their trunks, Muska Lacka's spiky plants rosettes of stiff blades, and Wise Owl Forest's grass tufts, ferns, broad-leaved plants,
  bushes, moss garlands, vines, ivy and the canopy overhead real leaves too, in place of the game's flat cutouts, lit as leaves
  (shading each other deep in a crown, glowing with the sun behind them through their thin blades but not their stalks and twigs,
  catching the light's highlights), swaying in the wind's gusts with the grass, their large leaves leaf by leaf, the forest's vines,
  moss, ivy and canopy each leaf of itself, their stems still, and casting their shadows. On by default (if you've chosen packs in the
  launcher's Mods page before, turn it on there); Options, Display, Vegetation switches back to the game's own plants.
- The launcher's Mods page says what's wrong with the packs switched on, as you switch and order them: a pack that needs
  one that isn't on, or can't run with one that is, isn't loaded, and one that should come after another, or was made for
  a later version of the game, is pointed out. The game does and says the same as it starts.
- The launcher's Mods page shows what the game found in the packs the last time it started: what couldn't be used, packs
  it didn't load, and where two packs change the same thing (the later one wins).
- Mods can change animations: export a character, change its actions in Blender (a walk, an idle, a swing) and put the file in a mod
  as for models; the game plays the changed actions and keeps the rest as they were. Only bones' turns, moves and scales for now.
- Mods can change every character's attacks: which frames of an action hit, the reach of each hit, its damage and knockback, when
  Xiao's, Ruby's and Goro's shots leave, and the sounds, weapon trails, lunges, camera shakes and weapon wear its timing brings, in a
  document of each action's events (docs/COMBAT_ACTIONS.md), and each character's body as a target (how tall, how wide). The game's own
  plays exactly as before.
- Mods can change monsters' attacks and where they can be hit: each sphere's place, size, frames, damage and kind, their guard frames,
  and how much of each character's damage they take, species by species; `darkcloud --export-monster-combat` writes the game's own to
  start from.
- Mods can give characters' and monsters' attacks, and monsters' bodies, capsules as well as spheres: a hit along a blade or a limb,
  between two of its model's points.
- Real grass on the towns' fields: thin blades round you, a field of it out to the horizon, swaying in gusts that sweep across it and
  parting where you, the villagers and monsters walk and where a sword swings through it (none in Georama for now), a soft sheen where
  the light catches it. Dirt, paths and stone stay bare. Display: Grass and
  Grass Distance, set by the Quality presets (off on Low). Mods can set how tall it grows in each town (docs/GRASS.md).
- Roads placed in Georama lie on the ground with the grass on, as a layer of earth: no longer a flat piece hovering over it, they follow
  the ground's rises and dips, their banks have a shadowed foot and a lit lip, their ruts and stones lie lower, and their ragged cut
  edges fade into the grass ground; the grass thins and leans over every verge. Set the data up again in the launcher to get it.
- Enhanced cloth blows in each place's own wind: the towns' as before, Queens and Muska Lacka windier and Matataki calmer, a
  light, steady breeze in Wise Owl Forest, where cloth hung still; none on the moon. Under a roof, or in the lee of a house, a
  wall or a cliff, it barely stirs. Original cloth is as it was. Mods can set each place's wind (docs/WIND.md).
- Mods: a pack model's material can be marked foliage (`"extras": {"foliage": true}`), lit as a plant's leaves: the sky's and the sun's
  light wrap round them and come through from behind, and they don't shade themselves black.
- Dead Zone Size (Options, Input): how far a stick tilts before your character moves or the camera turns.
- Locked on, Toan, Goro and Ungaga lean up or down toward a monster standing higher or lower, and their swings follow it.
- FSR (Display, Anti-Aliasing): AMD's FSR 3.1 anti-aliasing over frames, on any recent graphics card, as smooth and steady as TAA and
  much sharper (faces, eyes, textures, grass), for about a millisecond more a frame.

### Changed

- Wise Owl Forest's ground: where its grass meets the dirt of its paths, the two meet along a ragged line instead of a straight one
  along the floor's tiles.
- Options, Display: Cloth is now Physics (it covers how cloth moves in the wind too), and Vegetation's choices are Original and Enhanced.
- For modders: in a mod model's leaf material (`extras.foliage`), the blue of its occlusion-roughness-metal picture is now the leaf's
  thickness, how little light passes through it (0 thin, 1 none), in place of its metal, which leaves were never drawn with.
- Enhanced cloth sways in the same gusts as the grass: a gust sweeping across a field lifts the laundry and the cloaks it passes as it
  bends the grass, and a lull stills them together, in place of the gusts flickering on their own.
- Textures seen from afar shimmer less: the game's textures get mip levels, kept up as they animate. Leaves, grass and fences keep
  their shape at a distance instead of thinning away, in their shadows too.
- Toan's sword hits along its blade, from the hilt to the tip, where it hit only at the tip before: a swing hits monsters the
  blade passes through close in, and still reaches as far as it did.
- The sticks' dead zone is smaller by default (15% of the stick's travel, where the game's own was about 29%): your character starts
  walking and the camera turns with a lighter touch. Dead Zone Size in Options, Input sets it.
- Mods: a gameplay document's warnings now name the pack file they came from, Georama's and the fishing tables' unread fields are
  reported too, and a document made for a later version of the game says so.
- Mods: a patch can add to and take from a dungeon's monster lists, box lists and clown offers instead of replacing them, so packs
  that add to the same list all keep theirs; box lists can be changed floor by floor (docs/DOCUMENTS.md).
- Mods: documents name dungeons and towns by ID (`vanilla:shipwreck`, `vanilla:norune`) and item table rows by item ID
  (`vanilla:repair_powder`), as they name items and monsters; numbers and bare names still read.
- Mods: where two packs change the same thing, the game says so, the later still winning: a file both hold, an item's field
  their patches set otherwise, a list one replaces after the other changed it, a build-up link. It's all written to
  `mod_report.json` in the save folder as the game starts (docs/DOCUMENTS.md, "What is reported").
- Mods: JSON Schemas for every document a pack can hold, and a validator for what a schema can't check, in
  `tools/datapacks` (by Jeffiest): an editor completes and checks a pack's files as they're typed.
- Mods: a pack's `modpack.json` (version 2) gives its ID, the mod API and game versions it was made for, its dependencies
  (with version ranges, optional or incompatible) and the packs it loads after (docs/DOCUMENTS.md, "Packs"); version 1
  still reads.
- The game's data is about 1 GB smaller: each animation is kept once, as a standard glTF file (thanks to Jeffiest), and the
  animations of exported models are made from it as you export them. After updating, the launcher sets the game up from your disc
  again, once.

### Fixed

- Small shadows (the forest's ivy's) no longer pop in as you come near: the sun's sharper near shadows fade in over a stretch.
- Generated plants standing in for the game's billboards (the forest's grass tufts) no longer turn to face the camera as you walk round
  them; and the forest's vines, moss and ivy no longer darken the rock behind them in blocky smudges (ambient occlusion took the thin
  vines for walls).
- In Wise Owl Forest the trees' trunks cast their whole shadows, a little shorter, rather than shadows cut off square partway up; the
  canopy still leaves the floor its sun.
- In the dungeons, plants' shadows no longer show on the faces of ledges they stand behind, as stripes running down into the floor (Wise
  Owl Forest's vines, the game's own and the Generated Vegetation pack's).
- Grass no longer shines pale in the colour of the sky under a low sun (Matataki's misty dusk): its sheen keeps the blades' colour and
  barely rises at a glancing look. It also stands twice as far round you before thinning out, so it no longer pops in close where it's
  sparse.
- Surface Detail's relief is no longer drawn inside out: stones, boards and plaster now stand out where their pictures are bright and sink
  where dark, catching the light on the sunny side, as do the bumps of mods' models' normal maps.
- The grass and plants no longer blow in the wind while the game is paused or in its menus; they go on from where they stopped.
- Mods: a model's normal map is drawn as strong as its maker set it (glTF's scale), no longer at half strength.
- Mods: a dungeon's map pieces replaced by a pack's models draw as the game's own: they kept losing Wise Owl Forest's ground transitions
  and borders, which showed as seams.
- Ambient Occlusion no longer leaves black specks and blotches on the ground where grass and leaves dip into it (Wise Owl Forest's
  ledges): see-through cutouts (plants, and fences and grates) no longer count as walls to it.

## 1.0.0-rc.4 (2026-12-06)

### Added

- Surface Detail (Options, Quality, on by default): towns, interiors and dungeons catch the light with bumps and creases worked out
  from the game's own textures, and their crevices take less of the ambient light. Mods can replace any surface's maps, at any
  detail.
- Ambient Occlusion (Options, Quality) now shades characters, monsters and townspeople from their own shape too: under a hat's brim,
  a scarf or a poncho, in folds and creases, where before only the world around them darkened them.
- The launcher finds your Dark Cloud disc by itself: a disc in the drive, a disc image you've mounted, or an `.iso` in the game's
  folder. On a first start it sets the game up from it straight away.
- Mods can replace the game's textures, at the game's size or with up to 8 times the detail. Options, Display, Pack Textures shows them
  at the game's size instead, for less GPU memory, from the next area you enter.
- Mods can replace the game's models: export a model, change it in Blender (its shape, materials and pictures, a hat on a character's
  head) and put it in a mod at the same path. The game moves it with its own animations; a model it can't use is left out, with the
  reason in the log. Cloth (Toan's poncho and turban) can be reshaped and repainted too, keeping its grid of points, and still moves
  as cloth.
- Mods can add weapons: each from a document naming a vanilla weapon of the same character as its base (its motions, and its model
  and icon unless it has its own), with its own name and description, stats, holes, elements, abilities (by name: drain, steal,
  critical...) and what it builds up from and into. It has its base's special behaviours (Steve's talk, the Lamb's Sword's last
  stand, a gun's firing...) unless it gives its own; these stay with the weapon, while abilities move to others through synthesis
  spheres. A save keeps a mod's weapon as its base for the game itself, and it comes back as itself when the mod is on; without the
  mod it plays as its base.
- Mods can add attachments: each from a document naming a vanilla attachment as its base (its kind, and its icon unless it has its
  own), with its own name, stats, elements, monster bonuses, abilities, and a stat it rolls a bonus into as the stat attachments do.
  They come from dungeon chests, fishing prizes and quests, and a save keeps them as their base for the game itself.
- Mods can add to the weapons' build-up chart without undoing each other: each mod adds, changes or removes single links (this weapon
  builds up into that one, needing these stats), so mods whose weapons build from or into the same weapon all keep theirs. A weapon
  may have any number of targets, and the build-up list scrolls past five. A link that would let a weapon build back into itself is
  left out, with the reason in the log.
- Mods' items, weapons and attachments can have icons of their own: a PNG or KTX2 picture in the mod, up to eight times the
  game's detail, in every menu and the dungeon's HUD.
- Mods' weapons can have models of their own, made from the base weapon's exported model: in hand and in the weapon menu, with
  the hit line and swing trail following the new blade's length. Attachments can have their own model in chests.
- For modders: the launcher's Mods page can export each model as a `.glb` file of its own for Blender (For mod makers, Export
  models), its textures inside, with a small file beside it of its actions' frames and what the game does with each frame. Converted
  models' materials say how the game draws them (cut-out, one-sided, self-lit and glowing parts), and their shape keys are one a pose
  rather than one a vertex.

### Changed

- The game data is set up again once after this update: the game needs it, and the launcher sets it up on the next start. Converted
  models are now laid out as the game draws them, which modders' tools read as ordinary glTF, skinned meshes in their model's space.
  The game then reads its models only in their converted form, and the data takes about half a gigabyte less. A mod's models in the
  disc's own formats, replacing the game's or adding new ones, are no longer read (the log says so); mods bring models as glTF.
- Cloth is Enhanced by default: Toan's poncho and turban no longer pass through his arms and body. Your settings switch to it once
  with this version; choose Original again in Options, Display, Cloth and it stays.
- Faster drawing: the game's models now live in the graphics card's own memory, with or without resizable BAR (Smart Access Memory),
  up to a quarter less GPU time a frame.
- Models are drawn from their converted glTF, welded into fewer vertices, and characters are posed on the GPU: up to a sixth less GPU
  time a frame in towns and fights. Lighting on models is a touch smoother, from their normals made exact.
- Starting the game before it's set up opens the launcher, rather than asking first.

### Fixed

- On a Wayland desktop (SteamOS's Desktop Mode, for example), the Linux download's launcher opens through
  XWayland, where it works; on a scaled Wayland desktop it was drawn in a corner and couldn't be clicked. The Flatpak's still
  needs starting from a terminal there (docs/PLAYING.md).
- In the Flatpak, the launcher's Play no longer ends the game it has just started as the launcher closes.
- For modders: converted models open in Blender with their bones in the game's bind pose (they were placed wrongly, issue #6).

## 1.0.0-rc.3 (2026-11-29)

### Added

- The Journal has a Bestiary: each monster you've seen, with its HP, defence, ABS, gilda, what weapon stat it's weak to,
  the floors it lives on, how much each element and party member hurts it, and, once you've defeated one, what it can be
  robbed of and its rare drop.
- Mod makers can change which monsters each dungeon floor holds, front and back: `gameplay/enemies/floors.json`.
- Quest documents can set the game's flags, numbers and map flags, and have an NPC say one of their own lines.
- A weapons document that moves a weapon's holes or gives it more than three build-up targets has that weapon set back and reported,
  as saved attachments and the build-up screen depend on them.
- The Journal has a Fish page: each fish you've caught, with your largest and smallest, your best and total fishing
  points, where it bites and how often at each time of day, and the baits it likes best.
- The title screen shows the game's version under the copyright lines, and the game's log starts with it.
- The launcher offers to copy your saves from Chronicle, from where Chronicle keeps them or from a folder you choose.
- A game started from the launcher writes its log to `chronicle.log` in the save folder; the run before is kept as
  `chronicle.previous.log`. The Play page's button opens that folder.
- Mod makers can export the game's textures as PNG: Mods page, For mod makers.
- Every release comes with a Flatpak, `noktus-<version>-x86_64.flatpak`.
- A player guide, [docs/PLAYING.md](https://github.com/SirFancyBacon/noktus-nimbus/blob/main/docs/PLAYING.md): controls, options, HDR and logs.

### Changed

- The release is called Noktus Nimbus, and its Flatpak is now `io.github.sirfancybacon.noktus-nimbus`.
- The Quality of Life pack is on by default. Enhanced Fishing stays off.
- Volume at 100% is now 80% of the sound's full level, which was too loud.
- With V-Sync on, Frame Limit's default reads Refresh Rate, since frames wait for the display.
- About fifty fixes to the German, French, Spanish and Italian text, checked against the English and the disc's own words.
- The launcher won't set up an NTSC disc: only the PAL release is supported, as NTSC lacks some of the assets the game needs.

### Fixed

- The Genie's worshippers' claws flickered for a frame in the opening with Smooth Motion on.
- In towns, the modern shadows turned back into the game's own while paused, in the menu, as a door opened or as the time of day changed.
- In a wide window, the sides of the opening's Atla explanation and its pictures of the ruined village were black or showed stars past
  the picture.
- Cloth on a distant character didn't fade into the fog.
- The debug floor select crashed on a floor that brings out a character who hasn't joined yet, and that character's weapon warning beeped
  without stopping.
- The floor select showed no limit, or the wrong one, on nine floors that always call one character: Shipwreck 5 and 12, Moon Sea 4 and
  11, and the Gallery of Time's 300 to 356 Years Ago.

## 1.0.0-rc.1 (2026-11-29)

The first release candidate. Needs your own copy of Dark Cloud (PAL), as an ISO or the disc.
