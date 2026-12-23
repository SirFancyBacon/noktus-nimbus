// Recordings decoded with dr_wav, dr_flac and stb_vorbis (third_party, their READMEs), from memory, to floats: whole (DecodeRecording), or as
// they play (detail::Stream, AudioEngine::StartStream).
#include <algorithm>
#include <chrono>
#include <thread>
#include <cstdlib>
#include <cstring>
#include <memory>

#include "audio/stream.hpp"
#include "noktus/audio.hpp"

#include <SDL3/SDL.h>

#define DR_WAV_IMPLEMENTATION
#define DR_WAV_NO_STDIO
#include "dr_wav.h"
#define DR_FLAC_IMPLEMENTATION
#define DR_FLAC_NO_STDIO
#include "dr_flac.h"
#define STB_VORBIS_NO_PUSHDATA_API
#define STB_VORBIS_NO_STDIO
#include "stb_vorbis.c"
#undef L
#undef C
#undef R

namespace noktus::audio {

namespace {

bool Starts(std::span<const std::uint8_t> bytes, std::size_t at, const char *tag) {
    const std::size_t length = std::strlen(tag);
    return bytes.size() >= at + length && std::memcmp(bytes.data() + at, tag, length) == 0;
}

// Interleaved frames of any channel count, one or two kept: the left, and the right where there's more than one (its place in the file's order).
template <typename Value>
std::shared_ptr<Samples> Kept(const Value *data, std::uint64_t frames, unsigned channels, unsigned rate, unsigned right, float scale) {
    auto       samples = std::make_shared<Samples>();
    const auto kept = std::min(channels, 2u);
    samples->rate = static_cast<int>(rate);
    samples->channels = static_cast<int>(kept);
    samples->data.resize(static_cast<std::size_t>(frames) * kept);
    for (std::uint64_t f = 0; f < frames; f++) {
        samples->data[static_cast<std::size_t>(f) * kept] = static_cast<float>(data[f * channels]) * scale;
        if (kept == 2) {
            samples->data[static_cast<std::size_t>(f) * 2 + 1] = static_cast<float>(data[f * channels + right]) * scale;
        }
    }
    return samples;
}

std::shared_ptr<Samples> Fail(std::string *error, const char *why) {
    if (error != nullptr) {
        *error = why;
    }
    return nullptr;
}

// Each decoder's own buffer, let go of by its own free, however the decoding ends.
struct WavFree {
    void operator()(float *data) const { drwav_free(data, nullptr); }
};

struct FlacFree {
    void operator()(float *data) const { drflac_free(data, nullptr); }
};

struct CFree {
    void operator()(short *data) const { std::free(data); }
};

} // namespace

std::shared_ptr<Samples> DecodeRecording(std::span<const std::uint8_t> bytes, std::string *error) {
    // WAV and FLAC order their channels front left, front right, ...: the first two are the front pair.
    if (Starts(bytes, 0, "RIFF") && Starts(bytes, 8, "WAVE")) {
        unsigned int                          channels = 0;
        unsigned int                          rate = 0;
        drwav_uint64                          frames = 0;
        const std::unique_ptr<float, WavFree> data(
            drwav_open_memory_and_read_pcm_frames_f32(bytes.data(), bytes.size(), &channels, &rate, &frames, nullptr));
        if (data == nullptr || channels == 0 || rate == 0 || frames == 0) {
            return Fail(error, "not a WAV this can read");
        }
        return Kept(data.get(), frames, channels, rate, 1, 1.0f);
    }
    if (Starts(bytes, 0, "fLaC")) {
        unsigned int                           channels = 0;
        unsigned int                           rate = 0;
        drflac_uint64                          frames = 0;
        const std::unique_ptr<float, FlacFree> data(
            drflac_open_memory_and_read_pcm_frames_f32(bytes.data(), bytes.size(), &channels, &rate, &frames, nullptr));
        if (data == nullptr || channels == 0 || rate == 0 || frames == 0) {
            return Fail(error, "not a FLAC this can read");
        }
        return Kept(data.get(), frames, channels, rate, 1, 1.0f);
    }
    if (Starts(bytes, 0, "OggS")) {
        int                                 channels = 0;
        int                                 rate = 0;
        short                              *raw = nullptr;
        const int                           frames = stb_vorbis_decode_memory(bytes.data(), static_cast<int>(std::min<std::size_t>(bytes.size(), 0x7FFFFFFF)), &channels, &rate, &raw);
        const std::unique_ptr<short, CFree> data(raw);
        if (frames <= 0 || data == nullptr || channels <= 0 || rate <= 0) {
            return Fail(error, "not an Ogg Vorbis this can read");
        }
        // Vorbis orders three channels and more left, centre, right, ...: its front pair is the first and the third.
        return Kept(data.get(), static_cast<std::uint64_t>(frames), static_cast<unsigned>(channels), static_cast<unsigned>(rate), channels >= 3 ? 2u : 1u,
                    1.0f / 32768.0f);
    }
    return Fail(error, "not a WAV, FLAC or Ogg Vorbis");
}

namespace {

// A file decoded a stretch at a time: its frames, interleaved over its channels, from where it stands; and moved to any frame.
class Decoder {
public:
    virtual ~Decoder() = default;
    unsigned      channels = 0;
    unsigned      rate = 0;
    std::uint64_t frames = 0; // in all; 0 where it can't say
    unsigned      right = 1;  // the channel heard on the right, where there's more than one
    // Up to count frames into out (count * channels floats): how many there were, 0 at its end.
    virtual std::size_t Read(float *out, std::size_t count) = 0;
    virtual bool        Seek(std::uint64_t frame) = 0;
};

class WavDecoder final : public Decoder {
public:
    bool Open(std::span<const std::uint8_t> bytes) {
        open_ = drwav_init_memory(&wav_, bytes.data(), bytes.size(), nullptr);
        if (open_) {
            channels = wav_.channels;
            rate = wav_.sampleRate;
            frames = wav_.totalPCMFrameCount;
        }
        return open_;
    }
    ~WavDecoder() override {
        if (open_) {
            drwav_uninit(&wav_);
        }
    }
    std::size_t Read(float *out, std::size_t count) override { return static_cast<std::size_t>(drwav_read_pcm_frames_f32(&wav_, count, out)); }
    bool        Seek(std::uint64_t frame) override { return drwav_seek_to_pcm_frame(&wav_, frame); }

private:
    drwav wav_{};
    bool  open_ = false;
};

class FlacDecoder final : public Decoder {
public:
    bool Open(std::span<const std::uint8_t> bytes) {
        flac_ = drflac_open_memory(bytes.data(), bytes.size(), nullptr);
        if (flac_ != nullptr) {
            channels = flac_->channels;
            rate = flac_->sampleRate;
            frames = flac_->totalPCMFrameCount;
        }
        return flac_ != nullptr;
    }
    ~FlacDecoder() override {
        if (flac_ != nullptr) {
            drflac_close(flac_);
        }
    }
    std::size_t Read(float *out, std::size_t count) override { return static_cast<std::size_t>(drflac_read_pcm_frames_f32(flac_, count, out)); }
    bool        Seek(std::uint64_t frame) override { return drflac_seek_to_pcm_frame(flac_, frame); }

private:
    drflac *flac_ = nullptr;
};

class VorbisDecoder final : public Decoder {
public:
    bool Open(std::span<const std::uint8_t> bytes) {
        int error = 0;
        vorbis_ = stb_vorbis_open_memory(bytes.data(), static_cast<int>(std::min<std::size_t>(bytes.size(), 0x7FFFFFFF)), &error, nullptr);
        if (vorbis_ == nullptr) {
            return false;
        }
        const stb_vorbis_info info = stb_vorbis_get_info(vorbis_);
        channels = static_cast<unsigned>(std::max(info.channels, 0));
        rate = info.sample_rate;
        frames = stb_vorbis_stream_length_in_samples(vorbis_);
        right = channels >= 3 ? 2 : 1; // Vorbis orders three channels and more left, centre, right, ...
        return channels > 0 && rate > 0;
    }
    ~VorbisDecoder() override {
        if (vorbis_ != nullptr) {
            stb_vorbis_close(vorbis_);
        }
    }
    std::size_t Read(float *out, std::size_t count) override {
        const int got = stb_vorbis_get_samples_float_interleaved(vorbis_, static_cast<int>(channels), out, static_cast<int>(count * channels));
        return static_cast<std::size_t>(std::max(got, 0));
    }
    bool Seek(std::uint64_t frame) override { return stb_vorbis_seek(vorbis_, static_cast<unsigned>(frame)) != 0; }

private:
    stb_vorbis *vorbis_ = nullptr;
};

std::unique_ptr<Decoder> OpenDecoder(std::span<const std::uint8_t> bytes, std::string &error) {
    std::unique_ptr<Decoder> decoder;
    bool                     open = false;
    if (Starts(bytes, 0, "RIFF") && Starts(bytes, 8, "WAVE")) {
        auto wav = std::make_unique<WavDecoder>();
        open = wav->Open(bytes);
        decoder = std::move(wav);
        error = "not a WAV this can read";
    } else if (Starts(bytes, 0, "fLaC")) {
        auto flac = std::make_unique<FlacDecoder>();
        open = flac->Open(bytes);
        decoder = std::move(flac);
        error = "not a FLAC this can read";
    } else if (Starts(bytes, 0, "OggS")) {
        auto vorbis = std::make_unique<VorbisDecoder>();
        open = vorbis->Open(bytes);
        decoder = std::move(vorbis);
        error = "not an Ogg Vorbis this can read";
    } else {
        error = "not a WAV, FLAC or Ogg Vorbis";
    }
    if (!open || decoder->channels == 0 || decoder->rate == 0) {
        return nullptr;
    }
    error.clear();
    return decoder;
}

// SDL's audio stream, freed however the stream's thread ends.
struct ConverterFree {
    void operator()(SDL_AudioStream *converter) const { SDL_DestroyAudioStream(converter); }
};

} // namespace

namespace detail {

Stream::Stream(StreamSource source, int rate, const Play &play)
    : source_(std::move(source)), rate_(std::max(rate, 1)), play_(play), ring_(kRing * 2, 0.0f) {}

void Streams::Began(const std::shared_ptr<Stream> &stream) {
    std::scoped_lock lock(mutex_);
    std::erase_if(streams_, [](const std::weak_ptr<Stream> &kept) { return kept.expired(); });
    streams_.push_back(stream);
    running_++;
}

void Streams::Ended() {
    {
        std::scoped_lock lock(mutex_);
        running_--;
    }
    ended_.notify_all();
}

void Streams::StopAll(std::chrono::milliseconds most) {
    std::unique_lock lock(mutex_);
    for (const std::weak_ptr<Stream> &kept : streams_) {
        if (const std::shared_ptr<Stream> stream = kept.lock()) {
            stream->Stop();
        }
    }
    streams_.clear();
    // Each looks again within milliseconds; one in the middle of reading its file ends once that's done.
    ended_.wait_for(lock, most, [this] { return running_ == 0; });
}

std::shared_ptr<Stream> Stream::Start(StreamSource source, int rate, const Play &play, const std::shared_ptr<Streams> &streams) {
    auto stream = std::make_shared<Stream>(std::move(source), rate, play);
    streams->Began(stream);
    // Its own reference: it lets go of the stream as it ends, and tells the engine's streams.
    std::thread([stream, streams] {
        stream->Run();
        streams->Ended();
    }).detach();
    // The handle: let go of last, it asks the thread to stop, never waiting for it.
    return {stream.get(), [stream](Stream *) { stream->Stop(); }};
}

void Stream::Stop() {
    {
        std::scoped_lock lock(mutex_);
        stopping_ = true;
    }
    wake_.notify_all();
}

bool Stream::Stopping() {
    std::scoped_lock lock(mutex_);
    return stopping_;
}

std::size_t Stream::Room() const {
    // The reader's place less kBehind, plus the ring, is as far as the writer may go.
    const std::size_t read = read_.load(std::memory_order_acquire);
    const std::size_t limit = (read > kBehind ? read - kBehind : 0) + kRing;
    const std::size_t written = written_.load(std::memory_order_relaxed);
    return limit > written ? limit - written : 0;
}

void Stream::Push(const float *frames, std::size_t count) {
    std::size_t written = written_.load(std::memory_order_relaxed);
    for (std::size_t i = 0; i < count; i++, written++) {
        ring_[(written % kRing) * 2] = frames[i * 2];
        ring_[(written % kRing) * 2 + 1] = frames[i * 2 + 1];
    }
    written_.store(written, std::memory_order_release);
}

bool Stream::Wait() {
    // The audio thread never signals (it mustn't wait on a lock): the ring is looked at again every few milliseconds, seconds ahead of it.
    std::unique_lock lock(mutex_);
    wake_.wait_for(lock, std::chrono::milliseconds(10), [this] { return stopping_; });
    return !stopping_;
}

void Stream::Fail(const std::string &why) {
    failed_.store(true, std::memory_order_release);
    if (source_.failed) {
        source_.failed(why);
    }
}

void Stream::Run() {
    std::string                                     error;
    const std::shared_ptr<const std::vector<std::uint8_t>> bytes = source_.read ? source_.read(error) : nullptr;
    if (Stopping()) {
        return; // let go of while its file was read
    }
    if (bytes == nullptr) {
        Fail(error.empty() ? "cannot read the file" : error);
        return;
    }
    const std::unique_ptr<Decoder> decoder = OpenDecoder(*bytes, error);
    if (decoder == nullptr) {
        Fail("cannot decode the file (" + error + ")");
        return;
    }
    if (Stopping()) {
        return;
    }
    // Resampled here, with SDL's resampler, so the voice plays it at the engine's own rate, frame for frame.
    std::unique_ptr<SDL_AudioStream, ConverterFree> converter;
    if (static_cast<int>(decoder->rate) != rate_) {
        const SDL_AudioSpec from = {SDL_AUDIO_F32, 2, static_cast<int>(decoder->rate)};
        const SDL_AudioSpec to = {SDL_AUDIO_F32, 2, rate_};
        converter.reset(SDL_CreateAudioStream(&from, &to));
        if (converter == nullptr) {
            Fail(std::string("cannot resample it (") + SDL_GetError() + ")");
            return;
        }
#ifdef SDL_PROP_AUDIOSTREAM_AUTO_CLEANUP_BOOLEAN
        // Ours to free: SDL frees the streams it made when its audio closes, which could be while this one still runs.
        SDL_SetBooleanProperty(SDL_GetAudioStreamProperties(converter.get()), SDL_PROP_AUDIOSTREAM_AUTO_CLEANUP_BOOLEAN, false);
#endif
    }
    // The marks, given at the engine's rate, as the file's frames.
    const auto     source_frame = [&](std::size_t frame) { return static_cast<std::uint64_t>(frame) * decoder->rate / static_cast<std::uint64_t>(rate_); };
    std::uint64_t  end = decoder->frames != 0 ? decoder->frames : UINT64_MAX;
    if (play_.loop && play_.loop_end > 0) {
        end = std::min(end, source_frame(play_.loop_end));
    }
    // An empty or backward loop goes round the whole of it, from its start.
    const std::uint64_t back = play_.loop && source_frame(play_.loop_start) < end ? source_frame(play_.loop_start) : 0;
    std::uint64_t       at = source_frame(play_.start);
    if (at > 0 && (at >= end || !decoder->Seek(at))) {
        at = 0;
        decoder->Seek(0);
    }
    constexpr std::size_t kStretch = 4096;
    std::vector<float>    decoded(kStretch * decoder->channels);
    std::vector<float>    pair(kStretch * 2);
    bool                  ended = false; // the file's last frame decoded (not looping)
    bool                  rounds = false; // a frame decoded since it last went back to the loop's start
    while (true) {
        std::size_t room = Room();
        if (room == 0) {
            if (!Wait()) {
                return;
            }
            continue;
        }
        // What the resampler has ready first, then more decoded into it.
        if (converter != nullptr) {
            const int ready = SDL_GetAudioStreamAvailable(converter.get()) / static_cast<int>(sizeof(float) * 2);
            if (ready > 0) {
                const std::size_t take = std::min({room, static_cast<std::size_t>(ready), kStretch});
                const int         got = SDL_GetAudioStreamData(converter.get(), pair.data(), static_cast<int>(take * 2 * sizeof(float)));
                if (got > 0) {
                    Push(pair.data(), static_cast<std::size_t>(got) / (sizeof(float) * 2));
                }
                continue;
            }
        }
        if (ended) {
            finished_.store(true, std::memory_order_release); // everything decoded is in the ring
            return;
        }
        if (Stopping()) {
            return;
        }
        const std::size_t want = static_cast<std::size_t>(std::min<std::uint64_t>(converter != nullptr ? kStretch : std::min(room, kStretch), end - at));
        const std::size_t got = want > 0 ? decoder->Read(decoded.data(), want) : 0;
        for (std::size_t i = 0; i < got; i++) {
            const float left = decoded[i * decoder->channels];
            pair[i * 2] = left;
            pair[i * 2 + 1] = decoder->channels > 1 ? decoded[i * decoder->channels + decoder->right] : left;
        }
        at += got;
        if (got > 0) {
            rounds = true;
            if (converter != nullptr) {
                SDL_PutAudioStreamData(converter.get(), pair.data(), static_cast<int>(got * 2 * sizeof(float)));
            } else {
                Push(pair.data(), got);
            }
        }
        if (got < want || at >= end) {
            if (play_.loop && rounds) {
                // Round again from the loop's start: the resampler carries straight on across the join.
                rounds = false;
                at = back;
                if (decoder->Seek(back)) {
                    continue;
                }
                // Can't go round: what's decoded plays out, as at an end, and the file is said.
                if (source_.failed) {
                    source_.failed("cannot seek in the file");
                }
            } else if (play_.loop) {
                Fail("its loop holds no frames");
                return;
            }
            ended = true;
            if (converter != nullptr) {
                SDL_FlushAudioStream(converter.get());
            }
        }
    }
}

} // namespace detail

} // namespace noktus::audio
