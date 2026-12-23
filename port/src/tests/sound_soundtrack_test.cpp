// The custom soundtrack's recordings decoded for Noktus (sound/soundtrack.hpp), from files made here.
#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "platform/datapacks.hpp"
#include "platform/mod_report.hpp"
#include "platform/paths.hpp"
#include "platform/settings.hpp"
#include "sound/soundtrack.hpp"

namespace {

// A WAV of 16-bit samples, interleaved over its channels.
std::vector<std::uint8_t> Wav(int rate, int channels, const std::vector<std::int16_t> &values) {
    std::vector<std::uint8_t> out;
    const auto                put = [&](std::uint32_t value, int bytes) {
        for (int i = 0; i < bytes; i++) {
            out.push_back(static_cast<std::uint8_t>(value >> (8 * i)));
        }
    };
    const auto data = static_cast<std::uint32_t>(values.size() * 2);
    out.insert(out.end(), {'R', 'I', 'F', 'F'});
    put(36 + data, 4);
    out.insert(out.end(), {'W', 'A', 'V', 'E', 'f', 'm', 't', ' '});
    put(16, 4);
    put(1, 2);
    put(static_cast<std::uint32_t>(channels), 2);
    put(static_cast<std::uint32_t>(rate), 4);
    put(static_cast<std::uint32_t>(rate * channels * 2), 4);
    put(static_cast<std::uint32_t>(channels * 2), 2);
    put(16, 2);
    out.insert(out.end(), {'d', 'a', 't', 'a'});
    put(data, 4);
    for (const std::int16_t value : values) {
        put(static_cast<std::uint16_t>(value), 2);
    }
    return out;
}

} // namespace

TEST(Soundtrack, OneChannelIsHeardOnBothSides) {
    std::string error;
    const auto  samples = dc::sound::DecodeRecording(Wav(44100, 1, {16384, -8192}), ".WAV", error);
    ASSERT_NE(samples, nullptr) << error;
    EXPECT_EQ(samples->rate, 44100);
    EXPECT_EQ(samples->channels, 2);
    EXPECT_EQ(samples->data, (std::vector<float>{0.5f, 0.5f, -0.25f, -0.25f}));
}

TEST(Soundtrack, MoreThanTwoChannelsKeepTheFrontPair) {
    std::string error;
    const auto  samples = dc::sound::DecodeRecording(Wav(48000, 3, {16384, -16384, 8192}), ".wav", error);
    ASSERT_NE(samples, nullptr) << error;
    EXPECT_EQ(samples->data, (std::vector<float>{0.5f, -0.5f}));
}

TEST(Soundtrack, WhatCannotBeDecodedSaysWhy) {
    std::string error;
    EXPECT_EQ(dc::sound::DecodeRecording(std::vector<std::uint8_t>(16, 0), ".mp3", error), nullptr);
    EXPECT_NE(error.find("unsupported"), std::string::npos);
    EXPECT_EQ(dc::sound::DecodeRecording(std::vector<std::uint8_t>(16, 0), ".ogg", error), nullptr);
    EXPECT_TRUE(error.starts_with("cannot decode the file")) << error;
}

namespace {

// A recording's frames: its file read through its source, as its stream reads it, and decoded whole.
std::size_t FramesOf(const dc::sound::Recording &recording) {
    std::string error;
    const auto  bytes = recording.source.read(error);
    if (bytes == nullptr) {
        return 0;
    }
    const auto samples = dc::sound::DecodeRecording(*bytes, ".wav", error);
    return samples != nullptr ? samples->Frames() : 0;
}

} // namespace

// soundtrack.json beside the saves names a recording for a sequence; asked for once the worker has read it, it comes back with its entry's
// settings and a source that reads its file.
TEST(Soundtrack, ARecordingComesFromItsMapping) {
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / "chronicle_soundtrack_test";
    fs::remove_all(dir);
    fs::create_directories(dir / "soundtrack");
    PathsSetSaveRoot(dir / "save");
    ASSERT_TRUE(dc::sound::SoundtrackEnsure()); // there's one already: left as it is
    {
        std::ofstream mapping(dir / "soundtrack" / "soundtrack.json");
        mapping << R"({"version": 1, "overrides": {"bg_001.sq": {"file": "tone.wav", "gain": 0.5, "loop_start": 0.25, "loop_end": 0.75},
                                                   "bg_002.sq": {"file": "missing.wav"}}})";
    }
    {
        const std::vector<std::uint8_t> wav = Wav(1000, 1, std::vector<std::int16_t>(1000, 8192));
        std::ofstream                   file(dir / "soundtrack" / "tone.wav", std::ios::binary);
        file.write(reinterpret_cast<const char *>(wav.data()), static_cast<std::streamsize>(wav.size()));
    }
    HostSettings settings = SettingsGet();
    settings.soundtrack = false;
    SettingsChange(settings);
    EXPECT_EQ(dc::sound::RecordingFor("bg_001.sq"), nullptr) << "the option's PS2";
    settings.soundtrack = true;
    SettingsChange(settings);

    dc::sound::PrefetchRecording("bg_001.sq"); // read ahead, as the game does loading the sequence
    std::shared_ptr<const dc::sound::Recording> recording;
    for (int wait = 0; wait < 500 && recording == nullptr; wait++) {
        recording = dc::sound::RecordingFor("bg_001.sq");
        if (recording == nullptr) {
            std::this_thread::sleep_for(std::chrono::milliseconds(10)); // soundtrack.json read on the worker
        }
    }
    ASSERT_NE(recording, nullptr);
    EXPECT_EQ(FramesOf(*recording), 1000u);
    EXPECT_DOUBLE_EQ(recording->loop_start, 0.25);
    EXPECT_DOUBLE_EQ(recording->loop_end, 0.75);
    EXPECT_TRUE(recording->loop);
    EXPECT_FLOAT_EQ(recording->gain, 0.5f);
    EXPECT_NE(recording->name.find("tone.wav"), std::string::npos);

    // An entry whose file isn't there: given, its file unread when it plays, and from then on its sequence.
    const auto missing = dc::sound::RecordingFor("bg_002.sq");
    ASSERT_NE(missing, nullptr);
    std::string error;
    EXPECT_EQ(missing->source.read(error), nullptr);
    EXPECT_FALSE(error.empty());
    EXPECT_NE(dc::sound::RecordingFor("bg_002.sq"), nullptr) << "nothing said yet";
    missing->source.failed(error); // as its stream says it
    EXPECT_EQ(dc::sound::RecordingFor("bg_002.sq"), nullptr) << "its file couldn't be read";
    EXPECT_EQ(dc::sound::RecordingFor("bg_003.sq"), nullptr) << "no entry";
    settings.soundtrack = false;
    SettingsChange(settings);
    fs::remove_all(dir);
}

namespace {

// A recording asked for again until it's given (Custom's once soundtrack.json is read), or two seconds pass.
std::shared_ptr<const dc::sound::Recording> Await(std::string_view sequence) {
    std::shared_ptr<const dc::sound::Recording> recording;
    for (int wait = 0; wait < 200 && recording == nullptr; wait++) {
        recording = dc::sound::RecordingFor(sequence);
        if (recording == nullptr) {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
    }
    return recording;
}

void Write(const std::filesystem::path &path, const std::vector<std::uint8_t> &bytes) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream file(path, std::ios::binary);
    file.write(reinterpret_cast<const char *>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}

void Write(const std::filesystem::path &path, const std::string &text) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream(path) << text;
}

} // namespace

namespace {

// Packs a, b and c's music in a folder of their own, the saves beside it; all of it undone when the test ends, however it ends.
struct PackMusic {
    std::filesystem::path dir;

    explicit PackMusic(const char *name) : dir(std::filesystem::temp_directory_path() / name) {
        std::filesystem::remove_all(dir);
        std::filesystem::create_directories(dir / "data");
        PathsSetSaveRoot(dir / "save");
        dc::platform::mod_report::Clear();
    }

    ~PackMusic() {
        HostSettings settings = SettingsGet();
        settings.soundtrack = false;
        SettingsChange(settings);
        dc::platform::datapacks::Clear();
        dc::sound::LoadPackMusic();
        dc::platform::mod_report::Clear();
        std::filesystem::remove_all(dir);
    }

    void Music(const std::string &pack, const std::string &overrides) const {
        Write(dir / "datapacks" / pack / "gameplay/audio/music.json",
              R"({"schema_version": 2, "kind": "music", "overrides": )" + overrides + "}");
    }

    void Load(const std::string &order) const {
        Write(dir / "datapacks/datapacks.json", R"({"schema_version":1,"load_order":)" + order + "}");
        dc::platform::datapacks::Load(dir / "data", {});
        dc::sound::LoadPackMusic();
    }

    static long Reported(dc::platform::mod_report::Kind kind, const std::string &part = {}) {
        return std::ranges::count_if(dc::platform::mod_report::Entries(), [&](const auto &entry) {
            return entry.kind == kind && (part.empty() || entry.part == part);
        });
    }
};

// Asked again and again for a while, a recording that never comes.
bool StaysAbsent(std::string_view sequence) {
    for (int wait = 0; wait < 30; wait++) {
        if (dc::sound::RecordingFor(sequence) != nullptr) {
            return false;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return true;
}

void Option(bool custom) {
    HostSettings settings = SettingsGet();
    settings.soundtrack = custom;
    SettingsChange(settings);
}

} // namespace

// Packs' music (gameplay/audio/music.json): every pack's, a later pack's entry for a sequence winning, said as a conflict; played whatever the
// option says, the player's own recording winning where Custom names the same sequence.
TEST(Soundtrack, PacksMusicPlaysAndThePlayersOwnWinsUnderCustom) {
    const PackMusic test("chronicle_pack_music_test");
    Write(test.dir / "soundtrack" / "soundtrack.json", std::string(R"({"version": 1, "overrides": {"bg_103.sq": {"file": "own.wav"}}})"));
    Write(test.dir / "soundtrack" / "own.wav", Wav(1000, 1, std::vector<std::int16_t>(300, 100)));
    test.Music("a", R"({"bg_101.sq": {"file": "music/a.wav", "loop": false}, "bg_102.sq": {"file": "music/a.wav"},
                        "bg_105.sq": {"file": "music/a.wav"}, "bg_106.sq": {"file": "music/a.wav"}})");
    Write(test.dir / "datapacks/a/music/a.wav", Wav(1000, 1, std::vector<std::int16_t>(400, 100)));
    test.Music("b", R"({"bg_102.sq": {"file": "music/b.wav", "gain": 0.5}, "bg_103.sq": {"file": "music/b.wav"},
                        "bg_105.sq": {"file": "music/a.wav", "gain": 0.5}, "bg_106.sq": {"file": "music/a.wav"}})");
    Write(test.dir / "datapacks/b/music/b.wav", Wav(1000, 1, std::vector<std::int16_t>(500, 100)));
    test.Load(R"(["a", "b"])");

    using dc::platform::mod_report::Kind;
    EXPECT_EQ(PackMusic::Reported(Kind::Conflict, "bg_102.sq"), 1) << "pack b's bg_102.sq replaces pack a's";
    EXPECT_EQ(PackMusic::Reported(Kind::Conflict, "bg_105.sq"), 1) << "the same file, another gain";
    EXPECT_EQ(PackMusic::Reported(Kind::Conflict, "bg_106.sq"), 0) << "the same entry";
    EXPECT_EQ(PackMusic::Reported(Kind::Conflict), 2) << "nor the file two packs hold: music.json is read from each";

    Option(false);
    auto recording = Await("bg_101.sq");
    ASSERT_NE(recording, nullptr) << "a pack's plays under PS2";
    EXPECT_EQ(FramesOf(*recording), 400u);
    EXPECT_FALSE(recording->loop);
    recording = Await("bg_102.sq");
    ASSERT_NE(recording, nullptr);
    EXPECT_EQ(FramesOf(*recording), 500u) << "the later pack's";
    EXPECT_FLOAT_EQ(recording->gain, 0.5f);
    recording = Await("bg_103.sq");
    ASSERT_NE(recording, nullptr);
    EXPECT_EQ(FramesOf(*recording), 500u) << "the pack's under PS2";

    Option(true);
    recording = Await("bg_103.sq");
    ASSERT_NE(recording, nullptr);
    EXPECT_EQ(FramesOf(*recording), 300u) << "the player's own under Custom";
    const auto pack_one = Await("bg_101.sq");
    ASSERT_NE(pack_one, nullptr) << "a pack's under Custom where the player names none";
    EXPECT_EQ(FramesOf(*pack_one), 400u);
    Option(false);
    EXPECT_EQ(Await("bg_101.sq"), pack_one) << "one recording for both settings, loaded once";

    dc::platform::datapacks::Clear();
    dc::sound::LoadPackMusic();
    EXPECT_TRUE(StaysAbsent("bg_104.sq")) << "no packs, the option PS2";
}

TEST(Soundtrack, APacksMusicThatCantBeUsedIsRefusedWholeTheEarlierKept) {
    const PackMusic test("chronicle_pack_music_refused_test");
    test.Music("a", R"({"bg_111.sq": {"file": "music/a.wav"}})");
    Write(test.dir / "datapacks/a/music/a.wav", Wav(1000, 1, std::vector<std::int16_t>(400, 100)));
    test.Music("b", R"({"bg_111.sq": {"file": "music/b.wav"}, "bg_112.sq": {"file": "music/none.wav"}})");
    Write(test.dir / "datapacks/b/music/b.wav", Wav(1000, 1, std::vector<std::int16_t>(500, 100)));
    test.Music("c", R"({"bg_113.sq": {"file": "music/c.mp3"}})");
    Write(test.dir / "datapacks/c/music/c.mp3", std::string("not music"));
    test.Load(R"(["a", "b", "c"])");
    using dc::platform::mod_report::Kind;
    EXPECT_EQ(PackMusic::Reported(Kind::Problem), 2) << "b names a file no pack holds; c a type the game can't play";
    EXPECT_EQ(PackMusic::Reported(Kind::Conflict), 0) << "b's refused: nothing replaced";
    Option(false);
    const auto recording = Await("bg_111.sq");
    ASSERT_NE(recording, nullptr);
    EXPECT_EQ(FramesOf(*recording), 400u) << "pack a's, b's whole document refused";
    EXPECT_TRUE(StaysAbsent("bg_112.sq"));
    EXPECT_TRUE(StaysAbsent("bg_113.sq"));
}
