#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <type_traits>

namespace vjjjj::core {

// "Latest value wins" hand-off between exactly one writer and one reader thread.
// Lock-free and wait-free; neither side ever blocks. Used for audio analysis results,
// parameter value blocks and frame statistics.
template <typename T>
class TripleBuffer {
    static_assert(std::is_copy_assignable_v<T>);

public:
    TripleBuffer() = default;
    explicit TripleBuffer(const T& initial) { buffers_.fill(initial); }

    // Writer: fill the back buffer, then publish().
    T& write_buffer() noexcept { return buffers_[back_]; }

    void publish() noexcept {
        const std::uint8_t prev = middle_.exchange(static_cast<std::uint8_t>(back_ | kDirty), std::memory_order_acq_rel);
        back_ = prev & kIndexMask;
    }

    // Reader: returns true if a newer value was published since the last read.
    bool update() noexcept {
        if ((middle_.load(std::memory_order_relaxed) & kDirty) == 0) {
            return false;
        }
        const std::uint8_t prev = middle_.exchange(front_, std::memory_order_acq_rel);
        front_ = prev & kIndexMask;
        return true;
    }

    [[nodiscard]] const T& read_buffer() const noexcept { return buffers_[front_]; }

private:
    static constexpr std::uint8_t kDirty = 0x4;
    static constexpr std::uint8_t kIndexMask = 0x3;

    std::array<T, 3> buffers_{};
    std::uint8_t back_ = 0;                  // writer-owned
    std::atomic<std::uint8_t> middle_{1};    // shared: index | dirty flag
    std::uint8_t front_ = 2;                 // reader-owned
};

} // namespace vjjjj::core
