#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <numbers>
#include <string>
#include <thread>
#include <vector>

#include "noktus/audio.hpp"

// Recordings (AUDIO_PLAN.md slice 6): the custom soundtrack's WAV, FLAC and Ogg Vorbis decoded whole, and played with a loop between its marks
// and from part way in; and streamed, decoded as they play (StartStream).
namespace {

using namespace noktus::audio;

int g_failures = 0;

void Check(const char *what, bool passed) {
    std::printf("%s %s\n", passed ? "ok    " : "FAILED", what);
    g_failures += passed ? 0 : 1;
}

bool Near(float a, float b, float within = 1e-3f) { return std::abs(a - b) <= within; }

// A 16-bit PCM WAV of interleaved values.
std::vector<std::uint8_t> Wav(int rate, int channels, const std::vector<std::int16_t> &values) {
    std::vector<std::uint8_t> out;
    const auto                put = [&](std::uint32_t v, int bytes) {
        for (int i = 0; i < bytes; i++) {
            out.push_back(static_cast<std::uint8_t>(v >> (8 * i)));
        }
    };
    const auto tag = [&](const char *t) { out.insert(out.end(), t, t + 4); };
    tag("RIFF");
    put(36 + static_cast<std::uint32_t>(values.size() * 2), 4);
    tag("WAVE");
    tag("fmt ");
    put(16, 4);
    put(1, 2);
    put(static_cast<std::uint32_t>(channels), 2);
    put(static_cast<std::uint32_t>(rate), 4);
    put(static_cast<std::uint32_t>(rate * channels * 2), 4);
    put(static_cast<std::uint32_t>(channels * 2), 2);
    put(16, 2);
    tag("data");
    put(static_cast<std::uint32_t>(values.size() * 2), 4);
    for (const std::int16_t v : values) {
        put(static_cast<std::uint16_t>(v), 2);
    }
    return out;
}

void Decoding() {
    const auto stereo = DecodeRecording(Wav(44100, 2, {16384, -16384, 8192, 0}));
    Check("a stereo WAV decodes: its rate, channels and values", stereo != nullptr && stereo->rate == 44100 && stereo->channels == 2 && stereo->Frames() == 2 &&
                                                                     Near(stereo->data[0], 0.5f) && Near(stereo->data[1], -0.5f) && Near(stereo->data[2], 0.25f));
    const auto three = DecodeRecording(Wav(48000, 3, {1000, 2000, 3000, 4000, 5000, 6000}));
    Check("more than two channels are cut to the front pair", three != nullptr && three->channels == 2 && three->Frames() == 2 &&
                                                                  Near(three->data[2], 4000.0f / 32768.0f));
    std::string                     error;
    const std::vector<std::uint8_t> junk = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};
    Check("anything else is refused, and said why", DecodeRecording(junk, &error) == nullptr && !error.empty());
    error.clear();
    std::vector<std::uint8_t> cut = Wav(48000, 1, {1, 2, 3});
    cut.resize(30);
    Check("a WAV cut short is refused", DecodeRecording(cut, &error) == nullptr && !error.empty());

    // FLAC and Ogg Vorbis can't be made here: NOKTUS_TEST_RECORDINGS names a folder of recordings of a second of 440 Hz (made with any encoder),
    // each decoded and its pitch counted.
    if (const char *folder = std::getenv("NOKTUS_TEST_RECORDINGS")) {
        for (const auto &entry : std::filesystem::directory_iterator(folder)) {
            std::ifstream                   file(entry.path(), std::ios::binary);
            const std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(file)), {});
            const auto                      samples = DecodeRecording(bytes, &error);
            int                             crossings = 0;
            if (samples != nullptr) {
                for (std::size_t f = 1; f < samples->Frames(); f++) {
                    const float a = samples->data[(f - 1) * static_cast<std::size_t>(samples->channels)];
                    const float b = samples->data[f * static_cast<std::size_t>(samples->channels)];
                    crossings += (a < 0.0f) != (b < 0.0f) ? 1 : 0;
                }
            }
            const double seconds = samples != nullptr ? static_cast<double>(samples->Frames()) / samples->rate : 0.0;
            std::printf("%s: %s, %.3f s, %d crossings\n", entry.path().filename().c_str(), samples != nullptr ? "decoded" : error.c_str(), seconds, crossings);
            Check("a recording of a second of 440 Hz decodes as that", samples != nullptr && std::abs(seconds - 1.0) < 0.06 && std::abs(crossings - 880) < 20);
            // One of three channels (left 440 Hz, centre silent, right 880 Hz, named "three"): its right kept as the right.
            if (samples != nullptr && entry.path().filename().string().find("three") != std::string::npos) {
                int right = 0;
                for (std::size_t f = 1; f < samples->Frames(); f++) {
                    right += (samples->data[(f - 1) * 2 + 1] < 0.0f) != (samples->data[f * 2 + 1] < 0.0f) ? 1 : 0;
                }
                std::printf("  its right: %d crossings\n", right);
                Check("three channels cut to their front pair, the right kept as the right", samples->channels == 2 && std::abs(right - 1760) < 40);
            }
        }
    }
}

std::unique_ptr<AudioEngine> Make() { return AudioEngine::Create({.sample_rate = 48000, .speakers = Speakers::Stereo, .device = false}); }

// Each frame's value its own place: frame f is f / 1000.
std::shared_ptr<Samples> Ramp(std::size_t frames) {
    auto samples = std::make_shared<Samples>();
    for (std::size_t f = 0; f < frames; f++) {
        samples->data.push_back(static_cast<float>(f) / 1000.0f);
    }
    return samples;
}

void Playing() {
    {
        // Looped between 500 and 800: after a long while, only what lies between is heard.
        auto               engine = Make();
        const SoundId      sound = engine->Start(Ramp(1000), {.loop = true, .loop_start = 500, .loop_end = 800});
        std::vector<float> out(48000 * 2);
        engine->Render(out);
        float least = 1e9f;
        float most = -1e9f;
        for (std::size_t n = 24000; n < 48000; n++) {
            least = std::min(least, out[n * 2]);
            most = std::max(most, out[n * 2]);
        }
        std::printf("looped between 500 and 800: heard %.3f to %.3f\n", least, most);
        Check("a recording loops between its marks", engine->Playing(sound) && least >= 0.499f && most < 0.801f);
    }
    {
        // From frame 900 of 1,000, it's heard for 100 frames.
        auto               engine = Make();
        const SoundId      sound = engine->Start(Ramp(1000), {.start = 900});
        std::vector<float> out(2 * 2);
        engine->Render(out);
        const float        first = out[0];
        std::vector<float> rest(98 * 2);
        engine->Render(rest);
        const bool still = engine->Playing(sound);
        engine->Render(rest);
        std::printf("started at 900: first heard %.3f\n", first);
        Check("started part way in, it plays from there", Near(first, 0.9f, 2e-3f) && still && !engine->Playing(sound));
    }
    {
        // Held, a recording is silent and keeps its place; let go, it carries on from there.
        auto               engine = Make();
        const SoundId      sound = engine->Start(Ramp(1000), {});
        std::vector<float> out(100 * 2);
        engine->Render(out);
        engine->Hold(sound, true);
        engine->Render(out);
        const bool silent = Near(out[50 * 2], 0.0f, 1e-6f);
        engine->Hold(sound, false);
        engine->Render(out);
        std::printf("held after 100 frames, then let go: first heard %.3f\n", out[0]);
        Check("held, a recording is silent and keeps its place; let go, it carries on", silent && Near(out[0], 0.1f, 2e-3f) && engine->Playing(sound));
    }
    {
        // Stopped while held, a recording ends without a sound.
        auto               engine = Make();
        const SoundId      sound = engine->Start(Ramp(1000), {});
        std::vector<float> out(100 * 2);
        engine->Render(out);
        engine->Hold(sound, true);
        engine->Render(out);
        engine->Stop(sound);
        engine->Render(out);
        float loudest = 0.0f;
        for (const float sample : out) {
            loudest = std::max(loudest, std::abs(sample));
        }
        std::printf("stopped while held: loudest after %.4f\n", loudest);
        Check("stopped while held, it ends silently", loudest == 0.0f && !engine->Playing(sound));
    }
    {
        // A region that's empty or backward loops from the start to its end.
        auto               engine = Make();
        const SoundId      sound = engine->Start(Ramp(1000), {.loop = true, .loop_start = 900, .loop_end = 300});
        std::vector<float> out(48000 * 2);
        engine->Render(out);
        float least = 1e9f;
        float most = -1e9f;
        for (std::size_t n = 24000; n < 48000; n++) {
            least = std::min(least, out[n * 2]);
            most = std::max(most, out[n * 2]);
        }
        Check("a backward loop region loops from the start to its end", engine->Playing(sound) && least < 0.01f && most > 0.29f && most < 0.301f);
    }
}

// A mono 16-bit WAV whose frame f holds (f % 1000 + 1) * 32: never silent, so a silent frame heard is the stream holding.
std::shared_ptr<const std::vector<std::uint8_t>> Counting(int rate, std::size_t frames) {
    std::vector<std::int16_t> values(frames);
    for (std::size_t f = 0; f < frames; f++) {
        values[f] = static_cast<std::int16_t>((f % 1000 + 1) * 32);
    }
    return std::make_shared<const std::vector<std::uint8_t>>(Wav(rate, 1, values));
}

StreamSource From(std::shared_ptr<const std::vector<std::uint8_t>> bytes, std::string *failed = nullptr) {
    return {.read = [bytes](std::string &) { return bytes; },
            .failed = [failed](const std::string &why) {
                if (failed != nullptr) {
                    *failed = why;
                }
            }};
}

// The left channel rendered in stretches, a little time between for the stream's thread, until the sound ends or `frames` are rendered.
std::vector<float> Rendered(AudioEngine &engine, SoundId sound, std::size_t frames, std::size_t stretch = 4800) {
    std::vector<float> left;
    std::vector<float> out(stretch * 2);
    while (left.size() < frames && engine.Playing(sound)) {
        engine.Render(out);
        for (std::size_t n = 0; n < stretch; n++) {
            left.push_back(out[n * 2]);
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    return left;
}

// The counting file's frames heard (silent frames, the stream holding, left out), as their place in its count of 1,000, from the gain the
// first frame heard shows.
std::vector<int> Heard(const std::vector<float> &left) {
    std::vector<int> heard;
    float            gain = 0.0f;
    for (const float value : left) {
        if (value == 0.0f) {
            continue;
        }
        if (gain == 0.0f) {
            gain = value * 1024.0f; // the first heard is a 1
        }
        heard.push_back(static_cast<int>(std::lround(value * 1024.0f / gain)) - 1);
    }
    return heard;
}

void Streaming() {
    {
        // Longer than its ring, rendered faster than real time: every frame heard once, in order, the stream holding where it fell behind.
        auto                   engine = Make();
        constexpr std::size_t  kFrames = 200000;
        const SoundId          sound = engine->StartStream(From(Counting(48000, kFrames)), {});
        const std::vector<int> heard = Heard(Rendered(*engine, sound, kFrames * 4));
        bool                   in_order = heard.size() == kFrames;
        for (std::size_t i = 0; in_order && i < heard.size(); i++) {
            in_order = heard[i] == static_cast<int>(i % 1000);
        }
        std::printf("streamed %zu frames: heard %zu\n", kFrames, heard.size());
        Check("a stream longer than its ring plays every frame once, in order, then ends", in_order && !engine->Playing(sound));
    }
    {
        // Looped between 500 and 800 (frames at the engine's rate): after a while, only what lies between is heard.
        auto                   engine = Make();
        const SoundId          sound = engine->StartStream(From(Counting(48000, 1000)), {.loop = true, .loop_start = 500, .loop_end = 800});
        const std::vector<int> heard = Heard(Rendered(*engine, sound, 48000));
        const bool             between = heard.size() > 3000 && std::all_of(heard.begin() + 1000, heard.end(), [](int f) { return f >= 500 && f < 800; });
        Check("a stream loops between its marks", engine->Playing(sound) && between);
    }
    {
        // From frame 900 of 1,000: 100 frames heard, the first 900's.
        auto                   engine = Make();
        const SoundId          sound = engine->StartStream(From(Counting(48000, 1000)), {.start = 900});
        const std::vector<float> left = Rendered(*engine, sound, 48000);
        std::size_t              count = 0;
        float                    first = 0.0f;
        for (const float value : left) {
            first = first == 0.0f ? value : first;
            count += value != 0.0f ? 1 : 0;
        }
        const float step = first / 901.0f; // the 900th frame holds 901 steps
        const float last = count > 0 ? *std::find_if(left.rbegin(), left.rend(), [](float v) { return v != 0.0f; }) : 0.0f;
        std::printf("streamed from 900: %zu heard, first %.5f, last %.5f steps\n", count, first, step != 0.0f ? last / step : 0.0f);
        Check("a stream started part way in plays from there", count == 100 && Near(last / step, 1000.0f, 0.5f) && !engine->Playing(sound));
    }
    {
        // A file at half the engine's rate, resampled: twice as many frames heard.
        auto                     engine = Make();
        const SoundId            sound = engine->StartStream(From(Counting(24000, 1000)), {});
        const std::vector<float> left = Rendered(*engine, sound, 48000);
        const auto               count = static_cast<long>(std::count_if(left.begin(), left.end(), [](float v) { return std::abs(v) > 1e-4f; }));
        std::printf("1,000 frames at 24 kHz: %ld heard at 48 kHz\n", count);
        Check("a stream at another rate is resampled to the engine's", std::abs(count - 2000) < 60);
    }
    {
        // Held, it's silent and keeps its place; let go, it carries on from there.
        auto          engine = Make();
        const SoundId sound = engine->StartStream(From(Counting(48000, 1000)), {});
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        std::vector<float> out(100 * 2);
        engine->Render(out);
        const float step = out[0]; // the first frame holds one step
        engine->Hold(sound, true);
        engine->Render(out);
        const bool silent = out[50 * 2] == 0.0f;
        engine->Hold(sound, false);
        engine->Render(out);
        Check("a held stream is silent and keeps its place", step != 0.0f && silent && Near(out[0] / step, 101.0f, 0.01f));
    }
    {
        // What can't be decoded ends, and its source is told why.
        auto          engine = Make();
        std::string   why;
        const SoundId sound = engine->StartStream(From(std::make_shared<const std::vector<std::uint8_t>>(16, 0), &why), {});
        Rendered(*engine, sound, 48000);
        Check("a stream that can't be decoded ends, and says why", !engine->Playing(sound) && !why.empty());
    }
}

} // namespace

int main() {
    Decoding();
    Playing();
    Streaming();
    std::printf("%s\n", g_failures == 0 ? "all passed" : "FAILURES");
    return g_failures == 0 ? 0 : 1;
}
