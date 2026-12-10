#pragma once

#include <array>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

namespace vjjjj::media {

namespace detail {
class TextDrawer;
}

struct TextStyle {
    std::string text;              // UTF-8, may contain newlines
    std::string font = "Segoe UI"; // family name
    float size = 120.0f;           // pixels
    bool bold = false;
    bool italic = false;
    int align = 1;                 // 0 left, 1 center, 2 right
    float wrap = 0.9f;             // layout width as a fraction of the image width
    friend bool operator==(const TextStyle&, const TextStyle&) = default;
};

// Renders text on its own thread (DirectWrite on Windows, CoreText on macOS) into consumer-owned memory
// (premultiplied BGRA8, white glyphs; colour is applied on the GPU). Same slot protocol as
// VideoDecoder: the render thread never waits. Only the newest request is rendered.
class TextRasterizer {
public:
    static constexpr int kSlots = 2;
    struct Slot {
        std::uint8_t* data = nullptr;
        std::uint32_t pitch = 0;
    };

    TextRasterizer(std::uint32_t width, std::uint32_t height, const std::array<Slot, kSlots>& slots,
                   std::function<std::uint64_t()> gpu_completed);
    ~TextRasterizer();
    TextRasterizer(const TextRasterizer&) = delete;
    TextRasterizer& operator=(const TextRasterizer&) = delete;

    // --- render thread ---
    // Non-blocking (try-lock); returns false if the worker is busy picking up the previous
    // request — call again next frame. Replaces any request not yet started.
    bool request(const TextStyle& style);
    [[nodiscard]] std::optional<int> take(); // newest finished image, if any
    void release_after(int slot, std::uint64_t fence_value);
    [[nodiscard]] std::uint32_t width() const { return width_; }
    [[nodiscard]] std::uint32_t height() const { return height_; }
    [[nodiscard]] std::string error() const; // last rendering problem (e.g. unknown font), UI only

    void request_stop();
    [[nodiscard]] bool finished() const { return finished_.load(std::memory_order_acquire); }

private:
    enum SlotState : int { Free = 0, Writing = 1, Ready = 2, InUse = 3 };
    void thread_main();
    void run_worker(detail::TextDrawer& drawer, const std::function<void(std::string)>& set_error);

    std::uint32_t width_, height_;
    std::array<Slot, kSlots> slots_;
    std::array<std::atomic<int>, kSlots> state_{};
    std::array<std::atomic<std::uint64_t>, kSlots> fence_{};
    std::array<std::uint64_t, kSlots> serial_{};
    std::function<std::uint64_t()> gpu_completed_;

    std::mutex mutex_; // guards pending_ between render thread (try_lock only) and worker
    std::condition_variable cv_;
    TextStyle pending_;
    bool has_pending_ = false;
    std::uint64_t serial_counter_ = 0;
    std::uint64_t last_taken_ = 0;
    mutable std::mutex error_mutex_;
    std::string error_;

    std::atomic<bool> stop_{false};
    std::atomic<bool> finished_{false};
    std::thread thread_;
};

} // namespace vjjjj::media
