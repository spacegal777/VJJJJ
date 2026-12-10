#pragma once

#include "vjjjj/doc/collect.hpp"

#include <atomic>
#include <cstdint>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace vjjjj::app {

// Collect Media (ADR-039): plans and copies a project's media into "<project>_media" on its own
// worker thread, so neither the render thread nor the control thread waits on file IO. The caller
// polls status() and, once finished, takes the result and relinks with doc::relink_media.
class MediaCollector {
public:
    MediaCollector() = default;
    MediaCollector(const MediaCollector&) = delete;
    MediaCollector& operator=(const MediaCollector&) = delete;
    ~MediaCollector(); // cancels and joins

    // `sources` from doc::referenced_media, `project_path` = the saved project file.
    // Returns false (and does nothing) while a collect is still running or not yet taken.
    bool start(std::vector<std::string> sources, std::string project_path);
    void cancel() { cancel_.store(true, std::memory_order_relaxed); }

    enum class State { Idle, Running, Finished };
    struct Status {
        State state = State::Idle;
        int files_done = 0, files_total = 0;
        std::uint64_t bytes_done = 0, bytes_total = 0;
    };
    [[nodiscard]] Status status() const;

    struct Result {
        std::string project_path;
        doc::CollectPlan plan;
        std::vector<doc::MediaCopy> done;  // copied or reused: relink these
        std::vector<std::string> failed;   // "path: reason"
        bool cancelled = false;
    };
    // Once the state is Finished: hands over the result and returns to Idle.
    [[nodiscard]] std::optional<Result> take_result();

private:
    void run(std::vector<std::string> sources);

    std::thread worker_;
    std::atomic<State> state_{State::Idle};
    std::atomic<bool> cancel_{false};
    std::atomic<int> files_done_{0}, files_total_{0};
    std::atomic<std::uint64_t> bytes_done_{0}, bytes_total_{0};
    Result result_; // written by the worker before state_ becomes Finished (release)
};

} // namespace vjjjj::app
