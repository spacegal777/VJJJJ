// Music player, macOS part: an AudioQueue plays stereo float frames at the file's sample rate (the
// queue converts to the device). The player thread decodes into a lock-free ring; the AudioQueue
// callback only copies from the ring and counts the frames it played (the clock).
#include "vjjjj/media/music_player.hpp"

#include "vjjjj/core/log.hpp"
#include "vjjjj/core/platform.hpp"
#include "vjjjj/core/spsc_queue.hpp"
#include "vjjjj/media/audio_file.hpp"

#include <AudioToolbox/AudioToolbox.h>
#include <dispatch/dispatch.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <memory>
#include <thread>

namespace vjjjj::media {

namespace {

constexpr std::uint64_t pack(std::uint64_t serial, MusicPlayer::State s) { return (serial << 8) | static_cast<std::uint64_t>(s); }

constexpr UInt32 kBufferFrames = 1024;
constexpr int kBuffers = 3;

// Shared between the player thread (producer) and the AudioQueue callback (consumer).
struct Output {
    core::SpscQueue<float, 1 << 15> ring; // interleaved stereo; ~170 ms at 48 kHz
    std::atomic<std::uint64_t> played{0}; // frames taken from the ring since the last reset
    std::atomic<bool> underrun{false};    // the callback found the ring empty
    AudioQueueRef queue = nullptr;
    std::array<AudioQueueBufferRef, kBuffers> buffers{};
};

void fill_buffer(Output& o, AudioQueueBufferRef buf) {
    auto* out = static_cast<float*>(buf->mAudioData);
    UInt32 frames = 0;
    for (; frames < kBufferFrames; ++frames) {
        auto l = o.ring.try_pop();
        if (!l) break;
        auto r = o.ring.try_pop();
        out[frames * 2] = *l;
        out[frames * 2 + 1] = r ? *r : 0.0f;
    }
    if (frames < kBufferFrames) {
        std::memset(out + frames * 2, 0, (kBufferFrames - frames) * 2 * sizeof(float));
        o.underrun.store(true, std::memory_order_relaxed);
    }
    o.played.fetch_add(frames, std::memory_order_relaxed);
    buf->mAudioDataByteSize = kBufferFrames * 2 * sizeof(float);
}

void on_output(void* user, AudioQueueRef queue, AudioQueueBufferRef buf) {
    fill_buffer(*static_cast<Output*>(user), buf);
    AudioQueueEnqueueBuffer(queue, buf, 0, nullptr);
}

} // namespace

MusicPlayer::MusicPlayer() {
    wake_ = dispatch_semaphore_create(0);
    thread_ = std::thread([this] { thread_main(); });
}

MusicPlayer::~MusicPlayer() {
    Command q;
    q.op = Op::Quit;
    auto wake = static_cast<dispatch_semaphore_t>(wake_);
    while (!commands_.try_push(q)) {
        dispatch_semaphore_signal(wake);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    dispatch_semaphore_signal(wake);
    if (thread_.joinable()) thread_.join();
    dispatch_release(wake);
}

void MusicPlayer::post(Command c) {
    if (!commands_.try_push(std::move(c))) VJ_LOG_WARN("music: command queue full, command dropped");
    dispatch_semaphore_signal(static_cast<dispatch_semaphore_t>(wake_));
}

void MusicPlayer::thread_main() {
    core::platform::set_thread_name("vjjjj.music");
    auto wake = static_cast<dispatch_semaphore_t>(wake_);
    auto out = std::make_unique<Output>();
    std::unique_ptr<AudioFile> file;
    int rate = 0;
    bool playing = false, draining = false;
    bool primed = false; // the queue's buffers are enqueued (false after a stop)
    double base = 0.0, duration = 0.0;
    float gain = -1.0f;
    std::uint64_t serial = 0;
    State st = State::Empty;
    std::vector<float> scratch;
    scratch.reserve(8192 * 2);

    auto set_state = [&](State s) {
        st = s;
        state_.store(pack(serial, s), std::memory_order_release);
    };
    std::uint64_t version = 0;
    auto publish = [&](Track t) {
        std::lock_guard lock(track_mutex_);
        t.version = ++version;
        track_ = std::move(t);
    };
    // Stops the queue at once and empties the ring (the callback no longer runs then).
    auto halt = [&] {
        if (out->queue) AudioQueueStop(out->queue, true);
        while (out->ring.try_pop()) {
        }
        out->played.store(0, std::memory_order_relaxed);
        out->underrun.store(false, std::memory_order_relaxed);
        playing = false;
        primed = false;
    };
    auto release_device = [&] {
        halt();
        if (out->queue) AudioQueueDispose(out->queue, true);
        out->queue = nullptr;
    };
    auto open_device = [&]() -> bool {
        release_device();
        AudioStreamBasicDescription fmt{};
        fmt.mSampleRate = rate;
        fmt.mFormatID = kAudioFormatLinearPCM;
        fmt.mFormatFlags = kAudioFormatFlagIsFloat | kAudioFormatFlagIsPacked;
        fmt.mBytesPerPacket = 8;
        fmt.mFramesPerPacket = 1;
        fmt.mBytesPerFrame = 8;
        fmt.mChannelsPerFrame = 2;
        fmt.mBitsPerChannel = 32;
        if (AudioQueueNewOutput(&fmt, on_output, out.get(), nullptr, nullptr, 0, &out->queue) != noErr) {
            out->queue = nullptr;
            return false;
        }
        for (auto& b : out->buffers) {
            if (AudioQueueAllocateBuffer(out->queue, kBufferFrames * 8, &b) != noErr) {
                release_device();
                return false;
            }
        }
        return true;
    };
    auto update_position = [&] {
        if (rate <= 0) return;
        double t = base + static_cast<double>(out->played.load(std::memory_order_relaxed)) / rate;
        if (duration > 0) t = std::min(t, duration);
        position_.store(t, std::memory_order_relaxed);
    };
    // Decodes into the ring until it holds about 100 ms.
    auto fill = [&] {
        if (draining || !file) return;
        const std::size_t target = static_cast<std::size_t>(rate) / 10;
        for (int guard = 0; guard < 64; ++guard) {
            const std::size_t room_frames = (out->ring.capacity() - out->ring.size_approx()) / 2;
            const std::size_t queued = out->ring.size_approx() / 2;
            if (queued >= target || room_frames < 256) return;
            scratch.clear();
            const std::size_t want = std::min<std::size_t>(room_frames, 2048);
            const std::size_t got = file->read(scratch, want);
            const float v = std::clamp(volume.load(std::memory_order_relaxed), 0.0f, 1.0f);
            const float target_gain = v * v; // closer to how loud it sounds
            if (gain < 0.0f) gain = target_gain;
            const float k = 1.0f - std::exp(-1.0f / (static_cast<float>(rate) * 0.02f)); // ~20 ms ramp
            for (std::size_t i = 0; i < got; ++i) {
                gain += (target_gain - gain) * k;
                (void)out->ring.try_push(scratch[i * 2] * gain);
                (void)out->ring.try_push(scratch[i * 2 + 1] * gain);
            }
            if (got < want) {
                draining = true; // the file ended inside this block
                return;
            }
        }
    };
    auto start = [&] {
        draining = false;
        fill();
        out->underrun.store(false, std::memory_order_relaxed);
        if (!primed) { // after a stop: the callback is not running, so this thread may take from the ring
            for (auto* b : out->buffers) {
                fill_buffer(*out, b);
                AudioQueueEnqueueBuffer(out->queue, b, 0, nullptr);
            }
            primed = true;
        }
        if (AudioQueueStart(out->queue, nullptr) != noErr) {
            set_state(State::Failed);
            return;
        }
        playing = true;
        set_state(State::Playing);
    };
    auto do_seek = [&](double t, bool resume) {
        if (!file || !out->queue) return;
        halt(); // drops queued audio; the clock starts again at 0
        if (!file->seek(t)) t = file->position();
        base = std::max(0.0, duration > 0 ? std::min(t, duration) : t);
        position_.store(base, std::memory_order_relaxed);
        draining = false;
        if (resume) start();
        else set_state(State::Paused);
    };

    for (;;) {
        dispatch_semaphore_wait(wake, playing ? dispatch_time(DISPATCH_TIME_NOW, 10 * NSEC_PER_MSEC) : DISPATCH_TIME_FOREVER);
        bool quit = false;
        while (auto c = commands_.try_pop()) {
            switch (c->op) {
            case Op::Quit: quit = true; break;
            case Op::Close:
                release_device();
                file.reset();
                serial = c->serial;
                publish(Track{serial, 0, {}, {}, {}});
                position_.store(0.0, std::memory_order_relaxed);
                set_state(State::Empty);
                break;
            case Op::Open: {
                release_device();
                file.reset();
                serial = c->serial;
                set_state(State::Loading);
                Track t{serial, 0, c->path, {}, {}};
                auto f = AudioFile::open(c->path);
                if (!f) {
                    t.error = f.error();
                    VJ_LOG_WARN("music: {}", t.error);
                    publish(std::move(t));
                    set_state(State::Failed);
                    break;
                }
                file = std::move(*f);
                t.info = file->info();
                rate = t.info.sample_rate;
                duration = t.info.duration;
                if (!open_device()) {
                    t.error = "no audio output device";
                    file.reset();
                    publish(std::move(t));
                    set_state(State::Failed);
                    break;
                }
                publish(std::move(t));
                gain = -1.0f;
                do_seek(c->value, c->play);
                break;
            }
            case Op::Play:
                if (!file || !out->queue || playing) break;
                if (st == State::Ended) do_seek(0.0, true);
                else start();
                break;
            case Op::Pause:
                if (!playing) break;
                AudioQueuePause(out->queue); // keeps the queued audio and the clock
                playing = false;
                update_position();
                set_state(State::Paused);
                break;
            case Op::Seek: do_seek(c->value, playing); break;
            }
            if (quit) break;
        }
        if (quit) break;
        if (playing) {
            fill();
            update_position();
            if (draining && out->ring.size_approx() == 0 && out->underrun.load(std::memory_order_relaxed)) {
                halt();
                if (duration > 0) position_.store(duration, std::memory_order_relaxed);
                set_state(State::Ended);
            }
        }
    }
    release_device();
}

} // namespace vjjjj::media
