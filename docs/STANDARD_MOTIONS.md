# Standard motions

Every motion the game plays, as a standard glTF 2.0 animation the game plays word for word. Since data layout 4 (2026-12-06) it is
the only form of a motion the game reads: each motion lives once, as a standard file, where the data used to hold it as
`motion_records.bin`'s words (MODEL_FRAMEWORK.md section 5, C5), again as `retail_channels` and per-action slices in the model documents,
and again as glTF clips cut per action, which export-model now makes from the motion when a modder exports (layout 5, section 5).

Nothing here changes what the game does: the game builds the same key lists, word for word, from the files as it did from the records
(section 4 has what was measured, and how).

## 1. What a motion is

A motion file (`.mot`) is a list of channels, each its frame (the model's frame it moves), a target, a type and a key count, and
then every channel's keys, eight words each (`Mot_Key`: the frame number, three words the game copies but doesn't play, and a
four-float value). `CreateAnimeDataEX` copies them into lists, and `MotionProc` plays them:

| Type | What | How it's played |
|---|---|---|
| 0 | rotation | `QuatSlerp` between the keys either side, the value as (w, -x, -y, -z) |
| 1, 2 | scale, translation | linear |
| 12 | a vertex's position (target - 1 the vertex) | linear |
| 20 | skin weights (in `.wgt` files; three `.mot` files on the PAL disc have such channels too) | not played: key.frame the vertex, value[0] / 100 the weight |
| 30 to 33 | a camera's position, target, roll, field of view | linear |
| 40, 41 | a material's alpha, colour | linear |
| 50, 51 | visibility | stepped |
| 200 | nothing | skipped |

The three words after the frame aren't played; only `morph_draw`'s fingerprint (`port/src/game/visualvu1.cpp`) reads them, so they
are kept exactly too.

## 2. The file

The converter writes each motion once, as `motions/<FNV-1a of its words>-<how many words>.glb`, so a motion the disc holds in several
files is one file. Each motion's entry in `models.json` names it (`"motion"`). `convert/standard_motion.cpp` writes it;
`port/src/data/standard_motions.cpp` reads it.

- **Rotation, scale and translation** are glTF animation channels, on nodes named `frame_<n>` (the motion's frame numbers: a model's
  frames are what it moves). A key's time is its frame / 30 seconds as a float, its interpolation `LINEAR`. Rotations are in glTF's
  order, (x, y, z, w) = (-v1, -v2, -v3, v0), as the model stage already writes them (`StandardRotation`), by flipping sign bits, so
  nothing is rounded. Scale and translation are the value's first three floats; a fourth that isn't zero is kept in `fourths`.
- **A channel is glTF's only where glTF holds it exactly and soundly:** its frames rising, each coming back from its time
  (`llround(float(frame / 30) * 30)`), its values finite, its rotations unit length within 5e-5 (glTF requires unit quaternions; the
  game doesn't normalise, so they aren't normalised here either; the PAL disc's are unit within 7e-7), its frame under 4,096 (a node is
  written for every frame up to the highest; the disc's motions move frames up to 299), and no earlier channel of the motion the same
  frame's same kind (glTF allows one channel a node and path; none on the disc). Any other channel keeps the game's words.
- **Everything else keeps the game's words**, in buffer views named by the document's `extras.dark_cloud_motion` (version 1):
  - `rows`: every channel's four words, in order (a channel without keys is only a row: glTF has no channel without keys);
  - `other`: `[row, frames view, values view]` for each channel that isn't glTF's (cameras, materials, visibility, vertices, weights,
    and any transform channel glTF can't hold exactly);
  - `key_words`: every key's three words after its frame, if any isn't zero;
  - `fourths`: the fourth word of every glTF scale and translation key, if any isn't zero.

The words views have no accessors: an accessor would have to call them floats, and a game's words aren't all numbers (a NaN among
them would be rewritten by any tool that reads them as floats).

A standard tool sees a node per frame and an animation moving them, interpolated as the game interpolates them: `QuatSlerp` takes the
shorter way round as glTF's slerp does (it turns the second key over where the two are more than half a turn apart), and scale and
translation are linear. The game reads the whole file back to the records it played
before, and refuses a file it can't place whole (a view past its buffer, a channel on another frame than its row's, counts that don't
agree, a key count no buffer could hold): its records are played then, and the log says which file and why.

The converter removes a file of its own naming (`motions/<16 hex digits>-<count>.glb`) that no motion, weights file or bind pose names
any more, and nothing else in the folder. The PAL disc has no folder of that name. Two different motions whose words hash alike stop the conversion rather than
share a file.

## 3. Playing it

`CreateAnimeDataEX` takes a motion's lists from `MotionRecordsOf`, which reads its glTF (`data/standard_motions.hpp`, `Find`): the
file its `models.json` entry names, found by the loaded bytes' name as every model is (route C). A file that can't be read whole isn't
played, and the log says which and why (`standard motions: <file> (<source>): <why>; it isn't played`); the setup never writes one.
Weights and bind poses come the same way since data layout 6 (section 5, slice 3): a weights file (`.wgt`) is lists of keys as a motion
is, in the same form, and a bind pose (`.bbp`, each frame's matrix at rest) a MAT4 float accessor its `extras.dark_cloud_bind_pose`
(version 1) names, read back word for word (`convert/standard_motion_read.cpp`, `ReadBindPoseGlb`). One with nothing in it (a motion or weights
file without channels, a bind pose of no matrices) has no file, its entry marked `empty`, and the game makes it empty, as it reads the
disc's (none on the PAL disc).

**Kept.** The motions last read stay in memory, up to 32 MB of keys, the least recently asked for leaving first, so an area loaded
again reads none of its motions again; a file that can't be read is kept as such, said once. They're forgotten when the data is set up
anew.

A motion's file is trusted as the disc's files were: the reader refuses a file it can't place whole, but the frames and targets its
rows name are the game's to index with (`AnimeDataInit`, `MotionProc`), unchecked against the model; a pack's changes are bounded by
construction (section 6).

## 4. Measured

PAL disc, 2026-12-05, commit a7a0de9c with this change, set up by the launcher (`noktus-launcher --setup <disc>`):

- **Every motion, word for word.** All 2,467 `.mot` sources with records (`models.json`'s 1,967 animations and 500 motion channels) name one of
  1,698 files, and each file read by the game's reader is its sources' records in `motion_records.bin`, every channel and key
  (`StandardMotions.EveryMotionInTheDataIsItsRecords`, with `DC_MODEL_DATA` naming a folder holding the data's `models.json`,
  `motion_records.bin` and `motions/`; 10 seconds for all of them). A decoder written apart from the game's, in Python from this
  document alone, agrees.
- **Standard.** fastgltf (the loader the game reads models with) loads every file whole and finds nothing wrong with it against the
  specification (`fastgltf::validate`).
- **What's glTF's.** 54,187 channels are glTF animation channels: every rotation, scale and translation channel on the disc. 17,215
  keep the game's words: 11,709 vertices', 4,891 materials' alphas, 562 cameras' and 53 visibility channels. 57 files keep key words,
  48 fourths.
- **Size.** The files take 166.8 MB (24.4 MB of JSON, 142.4 MB of binary), against 363.0 MB for `motion_records.bin`, which holds
  each source's copy; the data grew by 167 MB, as nothing is removed in slice 1.
- **Nothing reads the copies slice 2 would remove.** `retail_channels` (390 MB of the `.game.json` documents) is written by both
  converters (`convert/models.cpp`, Kazarov's `models.rs`) and read by neither, nor by the game; the game's glTF readers pass animations
  over (`data/model_meshes.cpp`, `data/pack_models.cpp`), so the per-action clips (203 MB of the bundles' buffers) are read only by
  `export-model` (a code search, 2026-12-05).

- **The tour.** All 1,385 shots, records against `DC_GLTF_MOTIONS=1` (seed 1234, 2026-12-06): 1,384 pictures identical. The
  one other, `d5_f006` walking at frame 1,144 (31% of the picture), is that shot's own: it changes by 30 to 52% between runs in five
  earlier tours of changes that don't touch motions, one of them a build against itself with only `DC_ROUTE_C_CHECK=1` added.
- **The check, everywhere.** Every stop of the tour run again with `DC_GLTF_MOTIONS_CHECK=1` (and `DC_GLTF_MOTIONS=1`): every run
  printed its count, and 26,241 motion loads read the same both ways, none different, none without a glTF read; no file was refused.

- **Slice 2, counted** (2026-12-05, the same data). The motions' records take 321.8 MB of `motion_records.bin` (weights and bind poses
  41.3 MB); `retail_channels` 389.8 MB of 1,069 `.game.json` documents; the bundles' per-action clips 202.6 MB of buffer views only
  their accessors use, and about 150.7 MB of JSON (the animations and those accessors, written compactly). Data made from the same
  setup without the first two (the motions' entries without `records`, the weights' and bind poses' moved up; every `.game.json`
  without `retail_channels`) is a 3.85 GB `data.zip` against 4.57 GB, 711 MB less; with the clips too it would be about 1.06 GB less,
  some 0.9 GB under today's data without the motions' files. On it, a build whose `MotionRecordsOf` plays a motion's glTF where its
  entry has no records ran the whole tour (1,385 shots, seed 1234, 2026-12-06) against today's build on today's data: every picture
  identical.

- **Slice 2, built** (PAL disc, 2026-12-06, set up by the launcher into a folder). The data is 3.68 GB in 70,728 files, against 4.55 GB
  for slice 1's data from the same disc (the same files): 871 MB less, about 700 MB under the data before the motions' files. Its
  `motion_records.bin` takes 41.3 MB, the model documents 0.16 GB less besides `retail_channels`' 390 MB (the per-action slices 96 MB, the
  scenes' channels 63 MB). Every motion file is slice 1's, byte for byte; every other file is too but `models.json`, the `.game.json`
  documents and `motion_records.bin`, which are slice 1's but for what's left out (each document compared with slice 1's with those parts
  taken out; every weights' and bind pose's records the same words). The setup took 7 minutes 38 seconds. Every motion read from it is
  slice 1's records word for word (`EveryMotionInTheDataIsItsRecords` with `DC_MOTION_RECORDS` naming slice 1's data).
- **Loading** (sdk-release, a timer around `MotionRecordsOf`, three runs each). The JSON is read with simdjson, as the bundles' is:
  nlohmann's parse was 2.5 ms of the 3.6 ms Norune's motions took. Norune's start (38 motion loads, 14 files read, the rest kept)
  takes 1.1 ms where its records took 0.6 ms; the first dungeon's (15 loads) 0.8 ms where they took 0.4 ms. That half a millisecond
  falls in the tick that loads the area (23 ms in Norune's). An area loaded again reads none of its motions while they're kept.
- **The clips made at export** (the same disc, set up again, 2026-12-06). The data is 3.33 GB, 349 MB less again (about 1.05 GB under
  the data before the motions' files); Toan's bundle is 130 KB of JSON and a 384 KB buffer where it was 8.5 MB and 8.1 MB, and eight
  bundles holding nothing but clips (cameras, stair animations) have no buffer. The 1,453 `.clips.json` take 4.6 MB. Every one of the
  7,410 models export-model writes from it, and its document beside it, is the same file, byte for byte, as from the data that held the
  clips; the export takes 21 s where it took 17 s. The tour on it (393 stops): no findings, every picture the one before but those that
  change from run to run. Norune's start reads its models' meshes in 3.9 ms where it took 5.0 ms (sdk-release, three runs each), the
  characters' bundles no longer mostly clips.
- **The tour** (393 stops, sdk-release, on that data): no findings, no motion refused or without records in any log; 379 pictures the
  same as the layout 3 reference tour's. The 14 others, run again with this build on slice 1's data and twice on this data, change as
  much between two runs on the same data as between the two (`d5_f004_back`, the most, is slice 1's picture exactly when run again):
  run to run, not the data.

## 5. Slices

1. **The files, beside the records** (built 2026-12-05). The converter writes `motions/*.glb` and names them in `models.json`; the game
   played them behind a switch and compared them with the records behind another.
2. **The copies leave** (built 2026-12-06, data layout 4). The game plays every motion from its file, the switches gone;
   `motion_records.bin` keeps weights, bind poses and a motion without a file (one without channels: none on the PAL disc) until slice 3; the model documents keep no motion's keys: no `retail_channels`, no
   per-action slices of the channels clips don't hold, and a scene's document names its motions (`motions`, their sources, which
   `models.json` indexes) in place of its channels. The bundles' per-action clips, which only `export-model` read, leave too (data
   layout 5; the owner, 2026-12-06: made at export, as only modders use them): the model stage still makes each clip, settling the nodes and morph
   targets as before, and writes in its place a stand-in in `<bundle>.clips.json` with what it was made with; `export-model` makes the
   clips again from the motions' files (MODEL_FRAMEWORK.md section 4, "Exported for modders").
3. **Weights and bind poses** (built 2026-12-06, data layout 6). Each a standard file of its own in `motions/` (section 3), read back
   word for word; `motion_records.bin` is gone. Skinning straight from the models' glTF skins (joints, weights, inverse binds) rather
   than the game's walk of the weights' lists is the motion player's (roadmap, "Modern animation").

## 6. From packs

A pack changes the game's animations as it changes a model (MODEL_FRAMEWORK.md section 6): export the model (the launcher's Mods page,
Export models), change its actions in a tool such as Blender, and put the file in a pack at the path it was exported to
(`chara/c01d/c01d.glb` for Toan). The model's clips are the game's motions cut by action, so the game takes each action of the file back
into its motion (`convert/pack_motion.hpp`, `port/src/data/pack_motions.hpp`):

- **What's an edit.** Each animation of the file named as one of the model's actions (as export-model names them: `walk`,
  `c01dhashigo/climb_up_start`; names match exactly) is compared with the clip export-model makes from the game's motion, channel by
  channel at every frame of the action, within 1e-4. A frame whose channels all agree keeps the game's keys word for word, so a file
  exported and put back unchanged changes nothing. A frame two actions share (one's last, the next one's first) isn't an edit of either
  on its own. A channel the file leaves out is the game's (not the node's own resting value in the file).
- **What an edit becomes.** An edited frame gets a key at every frame of its action from the file's pose: its translation, and its basis
  (the node's rotation and scale, times its shear helper's, `<frame>.rotation`) split into the game's scale after rotation. A pose the
  game can't hold (glTF stretching along a turned axis, a helped frame's own node turned) is the nearest it can, and said. The game's
  value is kept as a key a frame either side of the action, so the actions beside it play as before; a frame the motion didn't move gets
  a list of its own, resting either side.
- **What isn't.** Only frames' rotation, scale and translation: shape keys (morph weights), cameras, materials and visibility stay the
  game's. A node that isn't one of the model's frames (by its whole name, else its name before its codes, ASCII case aside) is said and
  left out: new bones and new actions come later. A frame higher than any the motion moves isn't given a list (a model the motion plays on
  may not have it), nor the turn of a frame scaled at rest whose scale keys lean on its resting basis.
- **Which models.** A pack's file stands for the model at its path and every model of the same bytes (a character's copies in the
  dungeons' packs), as for drawing, and its edits are for those models alone: as a character's motions are built (its configuration's
  `MOTION` and `SHADOW_MOTION`, a motion model's pack), the game knows the model they're for (`pack_motions::ForModel`), and a motion
  another model plays (on the PAL disc 253 of the 2,420 motions with clips play on more than one model: Toan's event motions on his town,
  fishing and dungeon models, one villager's on 23) keeps the game's keys there. A character's shadow model plays its body's motions as
  edited for the body. To change another model's too, a pack holds that model's file as well. A motion built outside such a scope gets
  the game's keys. Where two files change one motion for one model (copies of it in two bundles), each changes it in turn.
- **When.** Read only while a pack holds a model. As the game starts, a thread of its own works out every such motion (Toan's 196 in
  1.1 s on the desktop, 2026-12-06), so a load finds it ready; a load before it's done works its motion out itself (about 3 ms a motion,
  and longer the first time, as it reads the packed models' bundles' clips, which the thread may be reading already). Pack files are read
  apart from that, and let go once the thread is done. A file that can't be read whole (a chunk or an accessor past its bytes, a
  `.gltf`'s buffer that isn't in its pack, over 256 MB with its buffers) changes nothing, and the log says so (`datapacks: <file>: ...`), as it says
  each motion a file changes; a `.gltf`'s buffers are read much as drawing reads them (escaped names, `data:` URIs; never above the data's root). The thread is stopped
  as the game exits.
- **Tools.** A tool should keep the action's key times: Blender's glTF exporter samples at the scene's frame rate (24 by default), so set
  it to 30, or turn sampling off, or an unedited action reads as edited (posed the same, its keys no longer the game's).
- **Checked** (PAL disc, 2026-12-06): every one of the 2,107 models with clips export-model writes, read back as a pack's, leaves every
  motion it plays word for word (6,744 motions, 28,999 clips; `PackMotion.EveryExportReadBackChangesNothing`, with `DC_MODEL_DATA` and
  `DC_MODEL_EXPORT`). Toan's export in a pack changes nothing; with his `ctr` raised in `idle`, Norune shows him standing above the
  ground and his other actions as before.

## 7. To verify

- **glTF validity.** fastgltf's validation passes on every file (section 4); the Khronos validator hasn't been run on them.
- **Tools.** Whether Blender imports a motion's `.glb` usefully on its own (nodes without meshes) hasn't been tried.
- **Datapacks.** A pack's own `.mot` (not the bytes converted) is read by name as before (`model_index::ByName` says so): the game plays
  the converted motion; a pack changes motions through a model's file (section 6). Blender's round trip (its importer and exporter on an
  exported model, node names and local transforms kept) hasn't been tried.
