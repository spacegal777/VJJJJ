#include "vjjjj/app/media_collector.hpp"

#include "vjjjj/core/log.hpp"
#include "vjjjj/core/platform.hpp"

#include "file_copy.hpp"

#include <filesystem>
#include <system_error>

namespace vjjjj::app {
namespace {

namespace fs = std::filesystem;

fs::path utf8_path(const std::string& s) {
    return fs::path(std::u8string(s.begin(), s.end()));
}

} // namespace

MediaCollector::~MediaCollector() {
    cancel();
    if (worker_.joinable()) worker_.join();
}

bool MediaCollector::start(std::vector<std::string> sources, std::string project_path) {
    if (state_.load(std::memory_order_acquire) != State::Idle || project_path.empty()) return false;
    if (worker_.joinable()) worker_.join();
    cancel_.store(false);
    files_done_.store(0);
    files_total_.store(0);
    bytes_done_.store(0);
    bytes_total_.store(0);
    result_ = Result{};
    result_.project_path = std::move(project_path);
    state_.store(State::Running, std::memory_order_release);
    worker_ = std::thread([this, s = std::move(sources)]() mutable { run(std::move(s)); });
    return true;
}

MediaCollector::Status MediaCollector::status() const {
    Status s;
    s.state = state_.load(std::memory_order_acquire);
    s.files_done = files_done_.load(std::memory_order_relaxed);
    s.files_total = files_total_.load(std::memory_order_relaxed);
    s.bytes_done = bytes_done_.load(std::memory_order_relaxed);
    s.bytes_total = bytes_total_.load(std::memory_order_relaxed);
    return s;
}

std::optional<MediaCollector::Result> MediaCollector::take_result() {
    if (state_.load(std::memory_order_acquire) != State::Finished) return std::nullopt;
    if (worker_.joinable()) worker_.join(); // already past its last statement
    Result r = std::move(result_);
    result_ = Result{};
    state_.store(State::Idle, std::memory_order_release);
    return r;
}

void MediaCollector::run(std::vector<std::string> sources) {
    core::platform::set_thread_name("vjjjj.collect");
    result_.plan = doc::plan_collect(sources, result_.project_path);
    const doc::CollectPlan& plan = result_.plan;
    files_total_.store(static_cast<int>(plan.copies.size()), std::memory_order_relaxed);
    bytes_total_.store(plan.bytes_to_copy, std::memory_order_relaxed);

    std::uint64_t base = 0;
    std::error_code ec;
    if (!plan.copies.empty()) fs::create_directories(utf8_path(plan.folder), ec);
    for (const doc::MediaCopy& c : plan.copies) {
        if (cancel_.load(std::memory_order_relaxed)) {
            result_.cancelled = true;
            break;
        }
        if (!c.reuse) {
            const fs::path src = utf8_path(c.source), dest = utf8_path(c.dest);
            const detail::CopyResult r = detail::copy_with_progress(src, dest, cancel_, bytes_done_, base);
            if (r.outcome == detail::CopyOutcome::Cancelled) {
                result_.cancelled = true;
                break;
            }
            if (r.outcome == detail::CopyOutcome::Failed) {
                result_.failed.push_back(c.source + ": " + r.error);
                VJ_LOG_WARN("Collect media: cannot copy {} ({})", c.source, r.error);
                continue;
            }
            base += c.bytes;
            bytes_done_.store(base, std::memory_order_relaxed);
        }
        result_.done.push_back(c);
        files_done_.fetch_add(1, std::memory_order_relaxed);
    }
    state_.store(State::Finished, std::memory_order_release);
}

} // namespace vjjjj::app
