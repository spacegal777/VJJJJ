#include "vjjjj/media/text_rasterizer.hpp"

#include "text_draw.hpp"

#include "vjjjj/core/platform.hpp"

#include <algorithm>
#include <chrono>
#include <cstring>

namespace vjjjj::media {

TextRasterizer::TextRasterizer(std::uint32_t width, std::uint32_t height, const std::array<Slot, kSlots>& slots,
                               std::function<std::uint64_t()> gpu_completed)
    : width_(width), height_(height), slots_(slots), gpu_completed_(std::move(gpu_completed)) {
    for (auto& s : state_) s.store(Free);
    for (auto& f : fence_) f.store(0);
    thread_ = std::thread([this] { thread_main(); });
}

TextRasterizer::~TextRasterizer() {
    request_stop();
    if (thread_.joinable()) thread_.join();
}

void TextRasterizer::request_stop() {
    stop_.store(true, std::memory_order_release);
    cv_.notify_all();
}

bool TextRasterizer::request(const TextStyle& style) {
    std::unique_lock lock(mutex_, std::try_to_lock);
    if (!lock.owns_lock()) return false;
    pending_ = style;
    has_pending_ = true;
    lock.unlock();
    cv_.notify_one();
    return true;
}

std::optional<int> TextRasterizer::take() {
    int best = -1;
    for (int i = 0; i < kSlots; ++i) {
        if (state_[i].load(std::memory_order_acquire) == Ready && (best < 0 || serial_[i] > serial_[best])) best = i;
    }
    if (best < 0 || serial_[best] <= last_taken_) return std::nullopt;
    for (int i = 0; i < kSlots; ++i) {
        if (i != best && state_[i].load(std::memory_order_acquire) == Ready) state_[i].store(Free, std::memory_order_release);
    }
    last_taken_ = serial_[best];
    return best;
}

void TextRasterizer::release_after(int slot, std::uint64_t fence_value) {
    fence_[slot].store(fence_value, std::memory_order_relaxed);
    state_[slot].store(InUse, std::memory_order_release);
}

std::string TextRasterizer::error() const {
    std::scoped_lock lock(error_mutex_);
    return error_;
}

void TextRasterizer::thread_main() {
    core::platform::set_thread_name("vjjjj.text");
    auto set_error = [this](std::string e) {
        std::scoped_lock lock(error_mutex_);
        error_ = std::move(e);
    };
    {
        detail::TextDrawer drawer(width_, height_); // platform objects live (and die) on this thread
        if (drawer.ok()) {
            run_worker(drawer, set_error);
        } else {
            set_error(drawer.init_error());
        }
    }
    finished_.store(true, std::memory_order_release);
}

void TextRasterizer::run_worker(detail::TextDrawer& drawer, const std::function<void(std::string)>& set_error) {
    while (!stop_.load(std::memory_order_acquire)) {
        TextStyle style;
        {
            std::unique_lock lock(mutex_);
            cv_.wait_for(lock, std::chrono::milliseconds(100), [this] { return has_pending_ || stop_.load(); });
            if (!has_pending_) continue;
            style = pending_;
            has_pending_ = false;
        }
        // Find a slot: free, or in use by the GPU but already completed.
        int slot = -1;
        while (slot < 0 && !stop_.load(std::memory_order_acquire)) {
            const std::uint64_t done = gpu_completed_();
            for (int i = 0; i < kSlots && slot < 0; ++i) {
                int s = state_[i].load(std::memory_order_acquire);
                if (s == InUse && fence_[i].load(std::memory_order_relaxed) <= done) s = Free;
                if (s == Free) slot = i;
            }
            if (slot < 0) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        if (slot < 0) break;
        state_[slot].store(Writing, std::memory_order_release);

        set_error(drawer.draw(style, slots_[slot].data, slots_[slot].pitch));
        serial_[slot] = ++serial_counter_;
        state_[slot].store(Ready, std::memory_order_release);
    }
}

} // namespace vjjjj::media
