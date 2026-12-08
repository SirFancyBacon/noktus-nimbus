# Wind

What moves only for show takes one wind: Enhanced cloth (docs/MODEL_FRAMEWORK.md, section 8), ground grass (docs/GRASS.md) and generated trees' crowns
(docs/VEGETATION.md, "Swaying"). It is the game's own wind where the game blows one, tuned for the place, and a wind of the document's where it blows
none, lessened where the map shelters the place. Nothing the wind moves decides an outcome. Code: `port/src/world/wind.cpp` (Chronicle),
`Renderer::Shelter` (Noktus).

## The game's wind

Each town map's script may set a wind (`WIND x, y, z, speed` in its `mapinfo.cfg`); none of the five towns' does, so each gets the game's
default, blowing along (0.3, 0, 0.1) at 0.4. An event can set its own for as long as it runs. Each tick the town loop points the wind
along the map's (or the event's), turned by the way the left stick pushes, and walks its gust, a share of the speed from none to all, by
a tenth at most, on the game's random numbers (`CWind::Step`). The player's cloth takes it, scaled by each cloth's own `WINDEFFECT`.
Interiors give the player no wind, and the dungeons none at all (a `kaze` is declared and never used).

The game's wind is only read, never stepped: its random numbers, and Original cloth, stay as they were.

## The document

`gameplay/visuals/wind.json`, kind `wind` (schema `tools/datapacks/schema/wind.schema.json`). A pack replaces it whole.

```json
{
  "schema_version": 2,
  "kind": "wind",
  "towns": [{"town": "vanilla:queens", "strength": 1.3, "gusts": 0.8}],
  "dungeons": [{"dungeon": "vanilla:wise_owl_forest", "speed": 0.12, "direction": [0.3, 0.0, 0.1], "gusts": 0.0}]
}
```

- A town's `strength` multiplies the game's wind there (0 to 4, 1 if left out), events' included. A town left out blows as the game does,
  and so do the scenes' own maps (`s01` on), sheltered as anywhere.
- A dungeon's `speed` (0 to 4, as a town map's, whose default is 0.4) and `direction` (x, y, z in the world, any length but none) give it a
  wind; a dungeon left out, or at speed 0, has none. Its gust walks as a town's does, on numbers of its own.
- `gusts` (0 to 1, 1 if left out) is how gusty: for cloth how deep the game's gusts go (1 from still to full, as the game's; 0 steady at
  full); for grass how strong Noktus's own gusts are (below).

The game ships: Norune as the game blows it, Matataki a little calmer under its trees, Queens by the sea and Muska Lacka's open sands stronger
and steadier; a light, steady breeze in Wise Owl Forest, under its canopy (no gusts sweeping through: the owner, 2026-12-08, the waves didn't
look right in the forest); none on the moon (Yellow Drops, whose own map blows none either, and the Moon Sea), nor in the
caves, the ship, the temple, the gallery or the shaft.

## Shelter

Noktus keeps a map of what stands over the world round its camera (`RenderShelter`): the map's own surfaces (`MeshDraw::shelters`, set by
Chronicle on the world's ground pass) drawn from straight above as depth, 64 m across at half a metre a texel, the highest surface at each
texel, again when the camera has gone 8 m, at a cut, or every 30 ticks, so a town Georama has changed shows within half a second; a tick
with no world forgets it (everywhere open), and a map overtaken by a later one is never used. It's read back
(two or three ticks late), and the CPU asks it how open a place is to a wind blowing one way (`Renderer::Shelter`):

- **Over the place:** of the texels within 2 m, the share whose highest surface stands half a metre to 25 m over it, the nearer counting
  more. Under a roof, none of the wind; at its edge, or under a canopy with gaps, part.
- **Upwind:** what stands higher than the place, up the wind, casts a lee behind it, out to five times its height over the place (3 m
  counted at most), taking up to 85% of the wind, less the further it is. In a wall's or a cliff's lee the wind drops; beside a wall it
  blows along, it doesn't.
- A tenth of the wind always reaches the place: the air moves under a roof too.

The map is drawn from what the game draws, which is only what's in view: a roof out of the camera's sight shelters nothing until it's seen.

Indoors and in the dungeons the map covers only up to where it casts the sun's shadows (`SetMapCastsBelow`: in a dungeon 2 m over the
player's feet), so a ceiling or a canopy over every floor doesn't still all wind; a dungeon's wind is the document's.

A town's lee falls along the map's or the event's wind, not the stick-turned one: running doesn't move the wind's shadows.

## Gusts, for the grass

The grass takes the mean wind (Chronicle's `world::wind::SceneWind`, the game's speed and the town's strength, along the map's or the event's
direction, without the game's gust, whose random walk jitters each tick) and gusts of Noktus's own: a field made at start as wind engineers make
synthetic turbulence (random phases under a von Karman spectrum, eddies to 25 m, an inverse Fourier transform; 256 m square, tiling). It's
carried across the world by the mean wind (7 m/s at the game's default speed; Taylor's frozen turbulence), stretched 1.6 times along it (gusts
streak downwind), a second copy drifting a little slower so the gusts change shape as they travel, and a third the size, quicker, for the
flurries inside them. The strength is the mean times 1 plus the place's gustiness (0.2 to 0.5 of a standard deviation, by `gusts`) times the
field, never under a fifth: gust fronts sweeping the field, lulls between, never a repeating beat. The gusts' clock is the ticks the game has
described (each tick's `wind_time`), so the grass and Enhanced cloth, which asks for the same gusts on the CPU, keep together. Paused (a
town's pause and its menus, a dungeon's pause and its battle menu: `world::wind::Held`), the clock stands still, between ticks too (`Wind::held`),
so the grass and plants hold where they are and go on from there, with no jump.

## Enhanced cloth

`CCloth::Step` takes `world::wind::ClothPush` for its anchor (`last_position`) in place of the game's push, then scales it by the cloth's
`wind_effect` as the game does:

- the town loop's wind (`EdWind`): its own direction and speed, by the town's `strength` and `gusts`, by the shelter;
- another wind the game gives (the title's, the opening's): as the game blows it;
- no wind from the game, in a dungeon: the document's, by the shelter; elsewhere (interiors) none.

In a town or a dungeon its gust is the grass's: Noktus's gust field where the anchor hangs, at the tick's time, as the grass there bends to
it (`Renderer::Gust`, the scene's wind as the grass takes it), as the game's own gust: its mean at a half and spread about as widely as the
game's walk from still to full, at most full. So a gust sweeping across a field lifts the laundry and the cloaks it passes as it bends the grass, and a lull stills
them together. Without Noktus, or where the scene blows no wind of its own, the game's gust (a town's) or a walk of the same kind (a dungeon's).

Untuned, in the open and with the game's gust, the push is the game's own to the float (tested: `WorldWindPush`).

## Checking it

- `DC_WIND_TRACE=1`: once a second, the place, the speed, the gust, the shelter at the first cloth and its push.
- `DC_SHELTER_DUMP=<file>`: once a second, the shelter 30 m round that cloth at its height, a greyscale PGM (white open, black
  sheltered, rows along +z), the wind blowing as it does. Its 14,400 asks a second each take the host's lock, so it stalls the drawing a
  little: for checking only.

Measured 2026-12-07 on the RTX 3070: a field in Matataki fully open; Toan at a cliff's foot downwind 0.75; a house's roof and its lee
downwind as expected; Wise Owl Forest's paths open, the breeze gusting from 0.05 to 1.
