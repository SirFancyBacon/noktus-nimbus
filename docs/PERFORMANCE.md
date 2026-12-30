# Performance baseline

Chronicle with Kazarov before Noktus changes anything: the budget Low has to beat. Measured 2026-11-03 on the owner's RTX 3070,
driver 595.99.02, Release build of `noktus` at `e75b2097`, 1920x1080, offscreen, by `tools/harness/perf.py` (which measured Kazarov's renderer and left with it at step 13), two runs. Times are mean ms per
tick: `game` is the tick's work, `render` the CPU side of drawing it, `gpu` the GPU's time. A 60 fps tick has 16.67 ms.

Offscreen has no presenting, no display frames between ticks and no real-time pacing, so this measures the cost of a tick, not the frame rate a player sees.
Run-to-run spread: GPU median 0.4%, game median 1.6%.

| Scene | game | render | gpu |
|---|---|---|---|
| attract | 0.60 | 0.15 | 0.21 |
| back_wof | 0.42 | 0.18 | 0.09 |
| cutscene_dbc | 0.37 | 0.23 | 0.53 |
| dungeon_gallery | 0.57 | 0.22 | 0.23 |
| dungeon_moon_sea | 0.70 | 0.26 | 0.13 |
| dungeon_shaft | 0.43 | 0.16 | 0.16 |
| dungeon_shipwreck | 0.58 | 0.22 | 0.28 |
| dungeon_sun_moon | 0.61 | 0.26 | 0.25 |
| dungeon_wof | 0.58 | 0.22 | 0.15 |
| e02_day | 0.50 | 0.26 | 0.34 |
| e02_evening | 0.49 | 0.25 | 0.33 |
| e02_morning | 0.49 | 0.27 | 0.34 |
| e02_night | 0.53 | 0.28 | 0.33 |
| fishing_sign | 0.46 | 0.26 | 0.34 |
| georama | 0.21 | 0.15 | 0.15 |
| interior_i02h01 | 0.21 | 0.08 | 0.10 |
| main_menu | 0.46 | 0.26 | 0.35 |
| norune_day | 0.42 | 0.17 | 0.30 |
| norune_evening | 0.42 | 0.17 | 0.30 |
| norune_night | 0.42 | 0.18 | 0.31 |
| opening | 0.34 | 0.21 | 0.23 |
| title | 0.36 | 0.17 | 0.26 |
| town_map4 | 0.32 | 0.12 | 0.22 |
| town_matataki | 0.25 | 0.16 | 0.35 |
| town_muska | 0.57 | 0.29 | 0.40 |
| town_queens | 0.63 | 0.32 | 0.41 |

No data, since the log printed too little for them: floor_select, bait_board, interior_i01h01_day, interior_i01h01_evening, interior_i01h01_night.

## Noktus before step 12's optimisation

The same machine, 2026-11-21, Release at Chronicle `28ae9680` with Noktus's step 12 spans, 1920x1080, offscreen, by `build/shift/perf_set.sh`
(`perf.py`, one scene at a time), SMAA, defaults otherwise. GPU milliseconds a frame (each one a tick's first playing, offscreen): the whole, and
the work before the scene's first pass. Kazarov's GPU time above was 0.1 to 0.4 ms; Noktus's whole is the real light, shadows, water,
occlusion and post it adds.

| Scene | whole | worst | shadows | occlusion | reflection |
|---|---|---|---|---|---|
| title | 1.96 | 2.53 | 0 | 0.34 | 0 |
| attract | 1.84 | 2.59 | 0 | 0.34 | 0 |
| norune_day | 2.39 | 2.97 | 0.15 | 0.34 | 0.13 |
| norune_night | 2.48 | 3.15 | 0.14 | 0.32 | 0.14 |
| norune_hill (the whole town from the Mayor's hill) | 4.49 | 5.26 | 1.16 | 0.32 | 0.18 |
| matataki | 2.80 | 3.38 | 0.36 | 0.30 | 0 |
| queens_night | 3.94 | 4.60 | 0.73 | 0.52 | 0.20 |
| muska | 3.94 | 5.96 | 1.11 | 0.48 | 0.44 |
| interior (i01h01) | 2.14 | 2.71 | 0.08 | 0.42 | 0 |
| dungeon_dbc (the boss floor, its map casting) | 1.54 | 2.63 | 0.10 | 0.22 | 0 |
| dungeon_wof | 2.69 | 3.28 | 0.67 | 0.26 | 0 |
| dungeon_shipwreck | 2.41 | 3.13 | 0.43 | 0.31 | 0 |

Windowed (`perf_win.py`, immediate, 1080p), the hill: frames 2.7 to 4.7 ms on average, the slowest 1% 8.2 ms. The slowest are a tick's first
playing, 3.6 ms of the render thread's work (recording the tick) before its GPU work, the two in series with one frame ahead.

## Step 12's presets

The same machine, 2026-11-23, Release (Noktus `6cb97f9`), 1920x1080, offscreen (`build/shift/slice4_matrix.sh`, `perf_q.py`: every frame a tick's
first playing, drawn whole), one run each, the mean GPU ms a frame over each run but its first 300 frames. Two runs of one build differ by about
0.05 ms, but the GPU's clocks drift between batches by up to 0.5 ms (on the hill), so each batch is compared within itself.

What each setting costs against High (`runs/step12-slice4`), over the title, Norune from the hill, Queens at night, Muska, Matataki, a house and
the Wise Owl Forest:

| Changed from High | ms |
|---|---|
| Ambient occlusion off | -0.3 to -0.55, everywhere |
| Anti-aliasing off (TAA costs as SMAA does) | -0.4 to -0.6 |
| Glow off | -0.1 to -0.3 |
| Water as the game drew it | -0.2 to -0.37 where there's water |
| Shadows Low (a 1024 map) | -0.3 to -0.45 in the towns |
| Shadows Ultra (a 4096 map) | +0.25 to +0.5 |
| Reflections from the screen | up to -0.1 |
| Lights 32, 64 or 128; anisotropic filtering any | about 0 |

The sun's map against its reach (`runs/step12-slice4-shadows`): the map's size is what costs, the reach next to nothing (a 1024 map 0.1 to 0.4 ms
less than a 2048 one, a 4096 one 0.4 to 0.5 more).

The presets as built (`runs/step12-slice4-final`, against a second High run of the batch):

| Scene | Low | Medium | High | Ultra |
|---|---|---|---|---|
| title | 1.24 | 2.26 | 2.61 | 2.61 |
| norune_hill | 2.63 | 4.21 | 4.81 | 5.26 |
| queens_night | 2.43 | 3.76 | 4.35 | 4.64 |
| muska | 2.49 | 3.62 | 4.27 | 4.60 |
| matataki | 1.67 | 2.56 | 2.88 | 3.18 |
| interior | 1.30 | 2.06 | 2.53 | 2.55 |
| dungeon_wof | 1.53 | 2.72 | 3.08 | 3.38 |

Low is about half of High; Kazarov's GPU time was 0.1 to 0.4 ms, so what Low keeps (the scene lit, the finish) is still several times that.

## Plants off the screen

The screen's passes leave a plant undrawn there when it's wholly off the screen (2026-12-13, the owner's): a draw of foliage, a volume or a
thin strand carries its mesh's box (`Tick::MeshRecord::plant_low`, `plant_high`), and as its object is filled the box, grown each way by a
fifth of its size for its sway, is tested against the clip volume its matrix projects into (`OutsideView`: every corner past one side, or
behind the eye). Its draw and its share of the foliage's depth pre-pass are skipped; the sun's shadow passes don't ask, so a plant off the
screen still casts onto it. What's on the screen is unchanged, pixel for pixel. The GPU already clipped what was off the screen, so what's
saved is vertex work and draws: Wise Owl Forest's floor 1, its walk, from about 3.7 ms to 3.3 at 1080p on the RTX 3070; Matataki from 5.29
to 5.27.

## Casters by cascade

Each of the sun's three cascades leaves out the casters wholly outside its square (2026-12-30): a mesh draw carries its mesh's box
(`Tick::MeshRecord::box_low`, `box_high`), every point the mesh has held (its poses' boxes included, as the joints carry its rest box), or an
immediate's own points, taken as the tick ends; placed by the cascade's clip, a box every corner of which is past one side of the square
(`OutsideView`) writes none of the cascade's texels, and isn't drawn there. A swaying caster's box is grown by the most its sway can move a
point (its bend, and its flutter times the most the leaf's motion or the wave reaches, as `sway.glsl` moves it). A draw without a box is drawn
into every cascade: so is a skinned mesh with a weight below 0 or weights summing past 1, and, on a frame between ticks, an immediate or a mesh
the tick posed or wrote, which may be drawn blended with the tick before's, or one written or posed between ticks without pacing (offscreen). What the shadow maps hold is unchanged, so the picture is the same pixel for pixel
(`DC_NOKTUS_CASCADE_CULL=0` draws every caster into every cascade, to compare). On the RTX 3070 at 1080p, High, alternating runs: Wise Owl
Forest's sun shadows from 0.59 to 0.43 ms; the towns, where most casters reach every cascade, unchanged.

The work timed as the sun's shadows before the scene (`GpuTimes::mean_shadows`) holds more than the shadows: the wind's shelter map, the
ground map, the trail and the ground grass's blades, made anew each frame. In the towns the grass is about half of it (0.3 ms of 0.4 to 0.6
on the 3070, the same day, `DC_GRASS=0` against the Grass row on).

## Solid surfaces in the depth pre-pass

Solid surfaces join foliage's depth pre-pass (2026-12-30, the owner's): a run of solid surfaces and foliage's cut-outs one after another in a
pass lays all their depth first, then lights each against it (EQUAL), so a pixel behind nearer walls is lit once. The game's big meshes (a
room's walls, Queens' streets) hold the eye inside their boxes and so go in the game's order, often far before near: measured by fragment
shader invocations, the house i01h01's solid surfaces were lit 2.25 times a pixel, Queens' twice. A solid surface the game blends
(`ClassRule::SolidBlended`) keeps every fragment at full alpha, which `draw2d.frag` writes as 1, so it joins too; a surface whose alpha test
throws nothing away lays its depth without a fragment shader (`Prepass::DepthSolid`). Left out, as for foliage: immediates, grass, water,
paths, shadow volumes, the interface, surfaces without depth writes, and solid surfaces tested other than nearer or nearer-or-equal.

What it changes: of two solid surfaces at one depth whose material tests only nearer, the later now shows where the earlier did (the owner
allowed it where the game doesn't rely on it), and the lit colour can differ by a level where the early-tested shader rounds otherwise. On the
RTX 3070 at 1080p, High, alternating runs, the Ground pass: the house 0.80 to 0.39 ms (the frame 3.38 to 2.61), the shipwreck 1.25 to 0.73,
Queens at night 1.29 to 0.94, Muska 1.05 to 0.83; Norune, Matataki and Wise Owl Forest within noise. `DC_NOKTUS_SOLID_PREPASS=0` leaves solid
surfaces out, to compare.

## Ground grass

Measured on the RTX 3070 (2026-12-30), the ground grass's work before the scene: its blades made each frame (`grass.comp`) 0.10 to 0.30 ms
in the towns, the ground map it grows from 0.03 to 0.21 ms. The wind is nearly free there (taking it out changed nothing measurable): finding
the blades is the cost, so it stays where it is, worked out once a blade; a vertex shader would work it out at each of a blade's corners.

- `grass.comp` makes each blade once: a pass that counted the group's blades and a second that wrote them made each twice. Each time through
  a texel's blades, the group's take their room in the mesh together (one atomic a group). A texel with no grass's height or no ground goes no
  further than its first two reads, and a group none of whose texels grows anything stops there (Muska's sand).
- The ground map is made again only when what it's made from changes (`RenderGroundLevel`): its draws, as they'd be made, are hashed with its
  place, and a tick with the same hash, nothing those draws read written since (textures, meshes, gathered across ticks until a map is made)
  and no immediate among them keeps the map it has. Its heights are kept from the camera's to the metre, so a camera bobbing or walking a slope
  doesn't move it.

Together, alternating with the build before, the work before the scene: Matataki 0.49 to 0.39 ms, Muska 0.36 to 0.25, Queens at night 0.30
to 0.22, a walk in Norune 0.28 to 0.20, Norune from the hill 0.72 to 0.64. The picture is the same but for a blade's edge moving a pixel here
and there.
