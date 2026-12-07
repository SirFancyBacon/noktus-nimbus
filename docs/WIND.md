# Wind

What moves only for show takes one wind: Enhanced cloth now (docs/MODEL_FRAMEWORK.md, section 8). It is the game's own wind where the game
blows one, tuned for the place, and a wind of the document's where it blows none, lessened where the map shelters the place. Nothing the
wind moves decides an outcome. Code: `port/src/world/wind.cpp` (Chronicle), `Renderer::Shelter` (Noktus).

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
  "dungeons": [{"dungeon": "vanilla:wise_owl_forest", "speed": 0.25, "direction": [0.3, 0.0, 0.1], "gusts": 1.0}]
}
```

- A town's `strength` multiplies the game's wind there (0 to 4, 1 if left out), events' included. A town left out blows as the game does,
  and so do the scenes' own maps (`s01` on), sheltered as anywhere.
- A dungeon's `speed` (0 to 4, as a town map's, whose default is 0.4) and `direction` (x, y, z in the world, any length but none) give it a
  wind; a dungeon left out, or at speed 0, has none. Its gust walks as a town's does, on numbers of its own.
- `gusts` (0 to 1, 1 if left out) is how deep the gusts go: 1 from still to full, as the game's; 0 steady at full.

The game ships: Norune and Yellow Drops as the game blows them, Matataki a little calmer under its trees, Queens by the sea and Muska
Lacka's open sands stronger and steadier; a breeze in Wise Owl Forest and on the Moon Sea; none in the caves, the ship, the temple, the
gallery or the shaft.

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

Indoors and in the dungeons the map covers only up to where it casts the sun's shadows (`SetMapCastsBelow`: in a dungeon 2 m over the
player's feet), so a ceiling or a canopy over every floor doesn't still all wind; a dungeon's wind is the document's.

A town's lee falls along the map's or the event's wind, not the stick-turned one: running doesn't move the wind's shadows.

## Enhanced cloth

`CCloth::Step` takes `world::wind::ClothPush` for its anchor (`last_position`) in place of the game's push, then scales it by the cloth's
`wind_effect` as the game does:

- the town loop's wind (`EdWind`): its own direction, speed and gust, by the town's `strength` and `gusts`, by the shelter;
- another wind the game gives (the title's, the opening's): as the game blows it;
- no wind from the game, in a dungeon: the document's, by the shelter; elsewhere (interiors) none.

Untuned and in the open, the push is the game's own to the float (tested: `WorldWindPush`).

## Checking it

- `DC_WIND_TRACE=1`: once a second, the place, the speed, the gust, the shelter at the first cloth and its push.
- `DC_SHELTER_DUMP=<file>`: once a second, the shelter 30 m round that cloth at its height, a greyscale PGM (white open, black
  sheltered, rows along +z), the wind blowing as it does. Its 14,400 asks a second each take the host's lock, so it stalls the drawing a
  little: for checking only.

Measured 2026-12-07 on the RTX 3070: a field in Matataki fully open; Toan at a cliff's foot downwind 0.75; a house's roof and its lee
downwind as expected; Wise Owl Forest's paths open, the breeze gusting from 0.05 to 1.
