#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <thread>

namespace vjjjj::media {

struct VideoInfo {
    int width = 0;
    int height = 0;
    double duration = 0.0; // seconds, 0 if unknown
    double fps = 0.0;
    std::string codec;
};

// Memory the decoder writes RGBA8 frames into. Owned by the consumer (in VJJJJ: persistently
// mapped D3D12 upload buffers, so decoded pixels go straight into GPU-visible memory).
struct FrameSlot {
    std::uint8_t* data = nullptr;
    std::uint32_t pitch = 0; // bytes per row, >= width * 4
};

// Decodes one video or image file on its own thread (REALTIME_ENGINE.md §7).
// The consumer never blocks: it picks the newest ready frame for its playback time.
//
// Slot life cycle: Free -> Writing (decoder) -> Ready (decoder) -> InUse (consumer, until the GPU
// fence it names has completed) -> Free (reclaimed by the decoder).
class VideoDecoder {
public:
    static constexpr int kSlots = 4;
    enum class State : int { Opening, WaitingForBuffers, Running, Ended, Failed };

    explicit VideoDecoder(std::string path_utf8);
    ~VideoDecoder();
    VideoDecoder(const VideoDecoder&) = delete;
    VideoDecoder& operator=(const VideoDecoder&) = delete;

    [[nodiscard]] State state() const { return state_.load(std::memory_order_acquire); }
    // Valid once state() is past Opening (and not Failed).
    [[nodiscard]] const VideoInfo& info() const { return info_; }
    // Valid once state() == Failed.
    [[nodiscard]] const std::string& error() const { return error_; }
    [[nodiscard]] const std::string& path() const { return path_; }

    // Call once, after info() is valid. `gpu_completed` returns the completed GPU fence value.
    void attach_buffers(const std::array<FrameSlot, kSlots>& slots, std::function<std::uint64_t()> gpu_completed);

    // --- consumer (render thread) ---
    // Newest ready slot with pts <= t (stale ready slots are released). nullopt: nothing new.
    [[nodiscard]] std::optional<int> pick(double t);
    // The slot's pixels are being copied by GPU work that completes at `fence_value`.
    void release_after(int slot, std::uint64_t fence_value);
    void set_loop(bool loop) { loop_.store(loop, std::memory_order_relaxed); }
    // Playback time hint so a decoder that falls behind skips frames instead of lagging.
    void set_consumer_time(double t) { consumer_time_.store(t, std::memory_order_relaxed); }
    [[nodiscard]] std::uint64_t frames_decoded() const { return frames_decoded_.load(std::memory_order_relaxed); }
    [[nodiscard]] std::uint64_t frames_skipped() const { return frames_skipped_.load(std::memory_order_relaxed); }

    void request_stop() { stop_.store(true, std::memory_order_release); }
    // True when the decoder thread has exited; destruction is then non-blocking.
    [[nodiscard]] bool finished() const { return finished_.load(std::memory_order_acquire); }

private:
    enum SlotState : int { Free = 0, Writing = 1, Ready = 2, InUse = 3 };
    void thread_main();

    std::string path_;
    VideoInfo info_;
    std::string error_;
    std::atomic<State> state_{State::Opening};
    std::atomic<bool> stop_{false};
    std::atomic<bool> finished_{false};
    std::atomic<bool> loop_{true};
    std::atomic<bool> attached_{false};
    std::atomic<double> consumer_time_{0.0};
    std::atomic<std::uint64_t> frames_decoded_{0};
    std::atomic<std::uint64_t> frames_skipped_{0};

    std::array<FrameSlot, kSlots> slots_{};
    std::array<std::atomic<int>, kSlots> slot_state_{};
    std::array<double, kSlots> slot_pts_{};
    std::array<std::atomic<std::uint64_t>, kSlots> slot_fence_{};
    std::function<std::uint64_t()> gpu_completed_;
    bool shown_any_ = false; // consumer-side
    double last_shown_pts_ = -1.0; // consumer-side

    std::thread thread_;
};

} // namespace vjjjj::media
