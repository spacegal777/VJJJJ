#include "vjjjj/core/clock.hpp"

#include <mach/mach_time.h>

namespace vjjjj::core {

// mach_absolute_time ticks stand in for QPC ticks on macOS (ARCHITECTURE.md §6).
std::int64_t qpc_now() { return static_cast<std::int64_t>(mach_absolute_time()); }

std::int64_t qpc_frequency() {
    static const std::int64_t freq = [] {
        mach_timebase_info_data_t tb{};
        mach_timebase_info(&tb);
        // ticks * numer / denom = nanoseconds  =>  ticks per second = 1e9 * denom / numer.
        return static_cast<std::int64_t>(1'000'000'000.0 * tb.denom / tb.numer + 0.5);
    }();
    return freq;
}

} // namespace vjjjj::core
