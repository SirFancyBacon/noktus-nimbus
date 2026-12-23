#pragma once

// A recording decoded as it plays (AudioEngine::StartStream): its file read and decoded on a thread of its own, resampled to the engine's rate
// there, into a ring a few seconds long that the audio thread reads from. One writer (the stream's thread) and one reader (the audio thread),
// each moving its own counter on; neither waits for the other. Its thread holds the stream too, so letting go of it never waits for the
// thread (which may be reading a file): the last handle let go of asks it to stop, and it ends on its own.

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "noktus/audio.hpp"

namespace noktus::audio::detail {

class Stream;

/** The streams an engine started: stopped together as it closes, and their threads waited for (a while), so none is still decoding through
 *  SDL, or reading through its source, once the engine and what it plays for are gone. */
class Streams {
public:
    /** Stops every stream still running and waits up to `most` for their threads to end. */
    void StopAll(std::chrono::milliseconds most);

private:
    friend class Stream;
    void Began(const std::shared_ptr<Stream> &stream);
    void Ended();

    std::mutex                         mutex_;
    std::condition_variable            ended_;
    std::vector<std::weak_ptr<Stream>> streams_;
    int                                running_ = 0;
};

class Stream {
public:
    /** Frames the ring holds, at the engine's rate: about 2.7 seconds at 48 kHz. */
    static constexpr std::size_t kRing = std::size_t{1} << 17;
    /** Frames kept behind the reader's place, for the frame before it a voice may still read. */
    static constexpr std::size_t kBehind = 8;

    /** Starts it on a thread of its own at once: the file read, the decoder opened, and the ring filled while the start waits its turn on the
     *  audio thread. play's start, loop, loop_start and loop_end count frames at rate. The handle given back asks the thread to stop when
     *  the last copy of it is let go of, from any thread, without waiting. */
    static std::shared_ptr<Stream> Start(StreamSource source, int rate, const Play &play, const std::shared_ptr<Streams> &streams);
    Stream(StreamSource source, int rate, const Play &play);
    Stream(const Stream &) = delete;
    Stream &operator=(const Stream &) = delete;

    // The audio thread's side. Frames are counted in the order they play from the stream's start (a loop's frames again each time round).

    /** Whether it can't be played (and never will). */
    bool Failed() const { return failed_.load(std::memory_order_acquire); }
    /** Whether every frame it will give is decoded: Ready is then its end. Read before Ready. */
    bool Finished() const { return finished_.load(std::memory_order_acquire); }
    /** Frames decoded so far: those before it may be read, back to the place last given to Release less kBehind. */
    std::size_t Ready() const { return written_.load(std::memory_order_acquire); }
    /** A decoded frame's sample, channel 0 left or 1 right. */
    float At(std::size_t frame, std::size_t channel) const { return ring_[(frame % kRing) * 2 + channel]; }
    /** The reader has moved on to frame: those before it, less kBehind, may be decoded over. */
    void Release(std::size_t frame) { read_.store(frame, std::memory_order_release); }

private:
    void Run();
    friend class Streams;
    // Asks its thread to stop; it lets go of the stream as it ends.
    void Stop();
    bool Stopping();
    // Copies frames (interleaved stereo) into the ring after those written; the caller has made sure of the room.
    void Push(const float *frames, std::size_t count);
    // Frames the ring has room for now.
    std::size_t Room() const;
    // Waits up to a few milliseconds for room, or to be stopped; false when stopped.
    bool Wait();
    void Fail(const std::string &why);

    StreamSource             source_;
    int                      rate_;
    Play                     play_;
    std::vector<float>       ring_;
    std::atomic<std::size_t> written_{0};
    std::atomic<std::size_t> read_{0};
    std::atomic<bool>        finished_{false};
    std::atomic<bool>        failed_{false};
    std::mutex               mutex_;
    std::condition_variable  wake_;
    bool                     stopping_ = false;
};

} // namespace noktus::audio::detail
