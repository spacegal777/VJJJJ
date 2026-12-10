#pragma once

#include <cstdint>

namespace vjjjj::core {

// Wall clock based on QueryPerformanceCounter (ARCHITECTURE.md §6).
// Engine time is derived from this in live mode; nodes never read it directly.
[[nodiscard]] std::int64_t qpc_now();
[[nodiscard]] std::int64_t qpc_frequency();

[[nodiscard]] inline double qpc_to_seconds(std::int64_t ticks) {
    return static_cast<double>(ticks) / static_cast<double>(qpc_frequency());
}
[[nodiscard]] inline double qpc_to_ms(std::int64_t ticks) {
    return qpc_to_seconds(ticks) * 1000.0;
}

} // namespace vjjjj::core
