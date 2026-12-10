#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <new>
#include <optional>
#include <type_traits>

namespace vjjjj::core {

inline constexpr std::size_t kCacheLine = 64;

// Bounded, lock-free, wait-free single-producer / single-consumer ring buffer.
// No allocation after construction. Capacity must be a power of two.
// Used for audio capture, decode->render and render->encoder hand-off.
template <typename T, std::size_t Capacity>
class SpscQueue {
    static_assert(Capacity >= 2 && (Capacity & (Capacity - 1)) == 0, "Capacity must be a power of two");
    static_assert(std::is_nothrow_move_constructible_v<T> && std::is_nothrow_move_assignable_v<T>);

public:
    // Producer thread only.
    bool try_push(T value) noexcept {
        const std::size_t head = head_.load(std::memory_order_relaxed);
        if (head - tail_cache_ == Capacity) {
            tail_cache_ = tail_.load(std::memory_order_acquire);
            if (head - tail_cache_ == Capacity) {
                return false;
            }
        }
        slots_[head & kMask] = std::move(value);
        head_.store(head + 1, std::memory_order_release);
        return true;
    }

    // Consumer thread only.
    std::optional<T> try_pop() noexcept {
        const std::size_t tail = tail_.load(std::memory_order_relaxed);
        if (tail == head_cache_) {
            head_cache_ = head_.load(std::memory_order_acquire);
            if (tail == head_cache_) {
                return std::nullopt;
            }
        }
        std::optional<T> out(std::move(slots_[tail & kMask]));
        tail_.store(tail + 1, std::memory_order_release);
        return out;
    }

    // Approximate; exact only when called from either endpoint with the other idle.
    [[nodiscard]] std::size_t size_approx() const noexcept {
        return head_.load(std::memory_order_acquire) - tail_.load(std::memory_order_acquire);
    }

    static constexpr std::size_t capacity() noexcept { return Capacity; }

private:
    static constexpr std::size_t kMask = Capacity - 1;

    alignas(kCacheLine) std::atomic<std::size_t> head_{0}; // written by producer
    alignas(kCacheLine) std::size_t tail_cache_ = 0;       // producer-local
    alignas(kCacheLine) std::atomic<std::size_t> tail_{0}; // written by consumer
    alignas(kCacheLine) std::size_t head_cache_ = 0;       // consumer-local
    alignas(kCacheLine) std::array<T, Capacity> slots_{};
};

} // namespace vjjjj::core
