#pragma once

#include "vjjjj/core/mpmc_queue.hpp"
#include "vjjjj/media/audio_file.hpp"

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>

namespace vjjjj::media {

// Plays one music file on the default output device (WASAPI shared mode, ADR-043). Because the
// sound goes out through that device, the loopback audio analysis reacts to it like to any other
// program: there is no second analysis path.
//
// All calls are non-blocking (commands go through a lock-free queue to the player thread), so the
// GUI may call them from the render thread. Decoding and device IO happen on the player thread.
class MusicPlayer {
public:
    enum class State : int { Empty, Loading, Playing, Paused, Ended, Failed };

    MusicPlayer();
    ~MusicPlayer();
    MusicPlayer(const MusicPlayer&) = delete;
    MusicPlayer& operator=(const MusicPlayer&) = delete;

    // Opens `path` (closing the current track) and starts at `start` seconds, playing or paused.
    void open(std::string path_utf8, bool play, double start = 0.0);
    void play();  // from Ended: starts over
    void pause();
    void seek(double seconds);
    void close();

    std::atomic<float> volume{0.8f}; // 0..1, ramped on the player thread

    [[nodiscard]] State state() const; // Loading until the player thread has reached the last open()
    [[nodiscard]] double position() const { return position_.load(std::memory_order_relaxed); } // seconds
    [[nodiscard]] std::uint64_t serial() const { return serial_.load(std::memory_order_acquire); } // bumps per open()

    struct Track {
        std::uint64_t serial = 0;  // the open() / close() it belongs to
        std::uint64_t version = 0; // bumps on every change (also a later error)
        std::string path;
        AudioFileInfo info;
        std::string error; // set when state() is Failed
    };
    // Copies the current track's description if it changed since `have_version` and the lock is
    // free this instant. Never blocks.
    bool poll_track(std::uint64_t have_version, Track& out);

private:
    enum class Op : int { Open, Play, Pause, Seek, Close, Quit };
    struct Command {
        Op op = Op::Close;
        std::string path;
        double value = 0.0;
        bool play = false;
        std::uint64_t serial = 0;
    };
    void post(Command c);
    void thread_main();

    core::MpmcQueue<Command, 64> commands_;
    void* wake_ = nullptr; // auto-reset event: a command is waiting
    std::atomic<std::uint64_t> state_{0}; // (serial << 8) | State
    std::atomic<double> position_{0.0};
    std::atomic<std::uint64_t> serial_{0};
    std::mutex track_mutex_;        // player thread writes, poll_track() try-locks
    Track track_;
    std::thread thread_;
};

} // namespace vjjjj::media
