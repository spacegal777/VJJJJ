#include "vjjjj/realtime/frame_stats.hpp"

#include <algorithm>
#include <cmath>
#include <span>

namespace vjjjj::realtime {
namespace {

IntervalSummary summarize(std::span<float> values) {
    IntervalSummary s;
    s.count = values.size();
    if (values.empty()) {
        return s;
    }
    std::sort(values.begin(), values.end());
    auto pct = [&](double p) {
        const auto idx = static_cast<std::size_t>(std::ceil(p * static_cast<double>(values.size()))) - 1;
        return static_cast<double>(values[std::min(idx, values.size() - 1)]);
    };
    s.p50 = pct(0.50);
    s.p95 = pct(0.95);
    s.p99 = pct(0.99);
    s.p999 = pct(0.999);
    s.max = values.back();
    return s;
}

} // namespace

FrameStats::FrameStats(std::size_t run_capacity) {
    run_intervals_.reserve(run_capacity);
}

void FrameStats::record(const FrameSample& s) {
    last_ = s;
    ++frames_;
    if (frames_ == 1) {
        return; // first interval is meaningless (no previous frame)
    }
    interval_hist_[hist_pos_] = static_cast<float>(s.interval_ms);
    hist_pos_ = (hist_pos_ + 1) % kHistory;
    hist_count_ = std::min(hist_count_ + 1, kHistory);

    if (run_intervals_.size() < run_intervals_.capacity()) {
        run_intervals_.push_back(static_cast<float>(s.interval_ms));
    } else {
        run_truncated_ = true;
    }
    if (refresh_period_ms_ > 0.0 && s.interval_ms > refresh_period_ms_ * 1.5) {
        if (slow_intervals_ < slow_log_.size()) {
            slow_log_[slow_intervals_] = {frames_ - 1, s.interval_ms};
        }
        ++slow_intervals_;
    }
    gpu_max_ = std::max(gpu_max_, s.gpu_ms);
    cpu_max_ = std::max(cpu_max_, s.cpu_ms);
}

IntervalSummary FrameStats::recent_summary() {
    std::copy_n(interval_hist_.begin(), hist_count_, scratch_.begin());
    return summarize(std::span(scratch_.data(), hist_count_));
}

IntervalSummary FrameStats::run_summary() const {
    std::vector<float> copy = run_intervals_;
    return summarize(copy);
}

} // namespace vjjjj::realtime
