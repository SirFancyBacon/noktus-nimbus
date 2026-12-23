#pragma once

// The custom soundtrack (docs/SOUNDTRACK.md): recordings played in place of the game's sequences, the player's own while Audio > Soundtrack is
// Custom, and packs' (music.json) whatever it says.
// soundtrack/soundtrack.json, beside save/ and data/, names them by the sequences' own file names (DC_AUDIO_TRACE=1 prints them), times in
// seconds:
//   {"version": 1, "overrides": {"e01a_a.sq": {"file": "norune.ogg", "gain": 1.0, "loop": true, "loop_start": 12.5, "loop_end": 150.0}}}
// A recording is played as it's decoded, on a thread of its own (noktus::audio::AudioEngine::StartStream): its file is read there, or ahead on a
// worker when the game loads the sequence, so neither a tick nor the sound waits for it, and it plays from its first time.

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>

#include "noktus/audio.hpp"

namespace dc::sound {

/** A recording to play in a sequence's place: its file, read and decoded as it plays (source), and how it plays, its loop's marks in seconds
 *  (loop_end 0, its end). */
struct Recording {
    noktus::audio::StreamSource source;
    std::string                 name; /**< Its file, as the log names it. */
    double                      loop_start = 0.0;
    double                      loop_end = 0.0;
    bool                        loop = true;
    float                       gain = 1.0f;
};

/** Reads the packs' music (gameplay/audio/music.json, kind music, docs/SOUNDTRACK.md "From packs"): recordings in place of sequences, every
 *  pack's, a later pack's entry for a sequence winning (said as a conflict). They play whatever the option says; Custom's own recordings win
 *  where they name the same sequence. Called as the game starts, with the other documents. */
void LoadPackMusic();

/** Makes soundtrack/ and an empty soundtrack.json beside the saves where there's none; false if it can't. */
bool SoundtrackEnsure();

/** The recording for a sequence, or null: the player's own while the option is Custom and it names one, else a pack's; none, or one whose file
 *  couldn't be read or decoded before (said once, the sequence played from then on). Under Custom, null until soundtrack.json is read, a
 *  moment after the packs' music is (LoadPackMusic). One recording for a sequence, whichever the option where both give the pack's. */
std::shared_ptr<const Recording> RecordingFor(std::string_view sequence);

/** Reads the recording's file for a sequence ahead, on a worker, as the game loads the sequence: so its stream starts from bytes in memory.
 *  Eight files are kept, at most 64 MiB of them. */
void PrefetchRecording(std::string_view sequence);

/** A WAV, FLAC or Ogg Vorbis file's bytes (its extension one of theirs, ".ogg"), decoded by Noktus's audio as stereo: one channel doubled, more
 *  than two cut to the front pair. Null, with why in error, where they can't be decoded. */
std::shared_ptr<noktus::audio::Samples> DecodeRecording(std::span<const std::uint8_t> bytes, std::string_view extension, std::string &error);

} // namespace dc::sound
