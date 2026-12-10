#pragma once

#include <array>
#include <cstdint>
#include <vector>

namespace vjjjj::realtime {

struct FrameSample {
    double interval_ms = 0.0; // time between consecutive frame starts (after the latency wait)
    double cpu_ms = 0.0;      // render-thread CPU time for the frame (excludes the wait)
    double gpu_ms = -1.0;     // GPU time of an earlier frame using the same slot; < 0 if unknown
};

struct IntervalSummary {
    double p50 = 0, p95 = 0, p99 = 0, p999 = 0, max = 0;
    std::uint64_t count = 0;
};

// Frame statistics owned by the render thread. Fixed memory after construction:
// a short history ring for the overlay plus a preallocated whole-run interval log.
class FrameStats {
public:
    static constexpr std::size_t kHistory = 240;

    explicit FrameStats(std::size_t run_capacity);

    void record(const FrameSample& s);
    void add_missed_refreshes(std::uint64_t n) { missed_refreshes_ += n; }
    void set_refresh_period_ms(double ms) { refresh_period_ms_ = ms; }

    [[nodiscard]] const std::array<float, kHistory>& interval_history() const { return interval_hist_; }
    [[nodiscard]] std::size_t history_offset() const { return hist_pos_; }
    [[nodiscard]] const FrameSample& last() const { return last_; }
    [[nodiscard]] std::uint64_t frames() const { return frames_; }
    [[nodiscard]] std::uint64_t missed_refreshes() const { return missed_refreshes_; }
    [[nodiscard]] std::uint64_t slow_intervals() const { return slow_intervals_; }
    [[nodiscard]] double refresh_period_ms() const { return refresh_period_ms_; }
    [[nodiscard]] double gpu_ms_max() const { return gpu_max_; }
    [[nodiscard]] double cpu_ms_max() const { return cpu_max_; }

    // Recent window (history ring). Uses a preallocated scratch buffer; no allocation.
    [[nodiscard]] IntervalSummary recent_summary();
    // Whole run. Allocates; call only when the run is over.
    [[nodiscard]] IntervalSummary run_summary() const;
    [[nodiscard]] bool run_log_truncated() const { return run_truncated_; }

    struct SlowInterval {
        std::uint64_t frame = 0;
        double interval_ms = 0.0;
    };
    // The first kSlowLog slow intervals of the run (frame number + interval), for diagnosis.
    static constexpr std::size_t kSlowLog = 32;
    [[nodiscard]] const std::array<SlowInterval, kSlowLog>& slow_log() const { return slow_log_; }

private:
    std::array<SlowInterval, kSlowLog> slow_log_{};
    std::array<float, kHistory> interval_hist_{};
    std::array<float, kHistory> scratch_{};
    std::size_t hist_pos_ = 0;
    std::size_t hist_count_ = 0;
    std::vector<float> run_intervals_;
    bool run_truncated_ = false;
    FrameSample last_{};
    std::uint64_t frames_ = 0;
    std::uint64_t missed_refreshes_ = 0;
    std::uint64_t slow_intervals_ = 0;
    double refresh_period_ms_ = 0.0;
    double gpu_max_ = 0.0;
    double cpu_max_ = 0.0;
};

} // namespace vjjjj::realtime
