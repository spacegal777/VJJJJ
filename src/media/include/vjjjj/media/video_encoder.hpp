#pragma once

#include "vjjjj/core/spsc_queue.hpp"

#include <array>
#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include <thread>

namespace vjjjj::media {

struct EncoderConfig {
    std::string path;        // UTF-8; container from extension (.mp4, .mkv, .mov)
    int width = 1920;
    int height = 1080;
    int fps = 60;
    int bitrate_kbps = 40000;
};

// Live output recorder (Recording & Export engine, M4). Frames arrive as RGBA8 rows in
// consumer-owned memory (D3D12 readback buffers); the encoder thread waits for the GPU fence,
// converts and encodes. The render thread never waits: no free slot means the frame is dropped
// and counted.
class VideoEncoder {
public:
    static constexpr int kSlots = 4;
    enum class State : int { Opening, Running, Failed, Finished };

    explicit VideoEncoder(EncoderConfig cfg);
    ~VideoEncoder();
    VideoEncoder(const VideoEncoder&) = delete;
    VideoEncoder& operator=(const VideoEncoder&) = delete;

    void attach_buffers(const std::array<const std::uint8_t*, kSlots>& slots, std::uint32_t pitch,
                        std::function<std::uint64_t()> gpu_completed);

    // --- render thread ---
    [[nodiscard]] int acquire_slot(); // -1 if none free (drop)
    void submit(int slot, std::int64_t frame_index, std::uint64_t fence_value);

    void request_stop() { stop_.store(true, std::memory_order_release); }
    [[nodiscard]] State state() const { return state_.load(std::memory_order_acquire); }
    [[nodiscard]] bool finished() const { return finished_.load(std::memory_order_acquire); }
    [[nodiscard]] const std::string& error() const { return error_; }      // valid when Failed
    [[nodiscard]] const std::string& codec_name() const { return codec_; } // valid when Running
    [[nodiscard]] std::uint64_t frames_written() const { return written_.load(std::memory_order_relaxed); }
    [[nodiscard]] std::uint64_t frames_dropped() const { return dropped_.load(std::memory_order_relaxed); }
    [[nodiscard]] const EncoderConfig& config() const { return cfg_; }

private:
    struct Job {
        int slot = -1;
        std::int64_t index = 0;
        std::uint64_t fence = 0;
    };
    void thread_main();

    EncoderConfig cfg_;
    std::string error_;
    std::string codec_;
    std::atomic<State> state_{State::Opening};
    std::atomic<bool> stop_{false};
    std::atomic<bool> finished_{false};
    std::atomic<bool> attached_{false};
    std::atomic<std::uint64_t> written_{0};
    std::atomic<std::uint64_t> dropped_{0};

    std::array<const std::uint8_t*, kSlots> slots_{};
    std::uint32_t pitch_ = 0;
    std::array<std::atomic<bool>, kSlots> slot_busy_{};
    std::function<std::uint64_t()> gpu_completed_;
    core::SpscQueue<Job, 8> jobs_;
    std::thread thread_;
};

} // namespace vjjjj::media
