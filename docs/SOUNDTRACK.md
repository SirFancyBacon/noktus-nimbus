# `soundtrack.json` specification

The PC port creates `soundtrack/soundtrack.json` on startup if it is missing and leaves an existing file untouched. The `soundtrack/` directory sits beside `save/` and `data/`. If `--save DIR` or `DC_SAVE` selects a save directory, `soundtrack/` is beside that directory. The file maps the game's original sequence filenames to user supplied WAV, FLAC, or Ogg Vorbis recordings. The mapping is used when `audio.soundtrack` is `"custom"` in `save/config.json` or Audio > Soundtrack is set to Custom.

```json
{
  "version": 1,
  "overrides": {
    "e01a_a.sq": {
      "file": "norune.ogg",
      "gain": 1.0,
      "loop": true,
      "loop_start": 12.5,
      "loop_end": 150.0
    }
  }
}
```

| Field | Type | Meaning |
| --- | --- | --- |
| `version` | integer | Required; must be `1`. |
| `overrides` | object | Required; keys are original game sequence filenames such as `e01a_a.sq`. |
| `file` | string | Required for each override; recording path relative to `soundtrack/`. |
| `gain` | number | Optional volume multiplier, default `1.0`, applied along with the game's sequence volume. |
| `loop` | boolean | Optional, default `true`; `false` plays the recording once. |
| `loop_start` | number | Optional start of the repeating section in seconds, default `0`. |
| `loop_end` | number | Optional end of the repeating section in seconds; `0` or omission means the end of the recording. |

An override takes effect the next time its sequence starts. A sequence without an override, an invalid override, or a recording that cannot be decoded plays through the game's synthesizer. A recording is decoded as it plays, on a thread of its own a few seconds ahead, and resampled there to the game's 48 kHz with SDL's resampler, so it plays from its first time, however long it is; the file itself (compressed as it is) is read ahead on a worker as the game loads the area's songs, eight files and 64 MiB kept. Where the next stretch isn't decoded in time it falls silent where it stands and carries on, never skipping. A file that can't be read or decoded is said in the log, silent that once, and its sequence plays from then on. `DC_AUDIO_TRACE=1` prints the original sequence filenames as they play.

## From packs

A pack can bring recordings of its own (2026-12-22): `gameplay/audio/music.json`, kind `music` (schema
`tools/datapacks/schema/music.schema.json`), with the same `overrides` as above, each `file` a path in the packs (the
highest-priority pack's file, as for every pack file), WAV, FLAC or Ogg Vorbis:

```json
{
  "schema_version": 2,
  "kind": "music",
  "overrides": {
    "e01a_a.sq": { "file": "music/norune.ogg", "loop_start": 12.5 }
  }
}
```

- Every pack's is read as the game starts (`sound::LoadPackMusic`), the lowest priority's first. A later pack's entry for a sequence
  replaces an earlier one's, said as a conflict in the mod report (docs/DOCUMENTS.md, "What is reported").
- A document with an entry that can't be used (a file no pack holds, a setting that isn't a number) is refused whole and said.
- A pack's recordings play whatever Audio > Soundtrack says, as a pack's textures and models do: turning the pack off in the
  launcher brings the game's music back. Under Custom, the player's own `soundtrack.json` wins wherever it names the same sequence.
- They play as the player's do, decoded as they play, never on a tick, and share the eight files kept. A pack's recording is read once,
  whichever the option.

