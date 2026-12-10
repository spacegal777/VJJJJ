#pragma once

#include "vjjjj/core/mpmc_queue.hpp"
#include "vjjjj/core/spsc_queue.hpp"
#include "vjjjj/doc/commands.hpp"
#include "vjjjj/doc/history.hpp"

#include <atomic>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

namespace vjjjj::app {

struct SessionStatus {
    bool can_undo = false;
    bool can_redo = false;
    std::string undo_label;
    std::string redo_label;
    std::string message; // last save/load result or error
    bool dirty = false;
    std::uint64_t commands = 0;
};

// The control thread (ARCHITECTURE.md §5): owns the authoritative Document and its undo history.
// Any thread submits commands; the control thread applies them to a copy and publishes the new
// immutable snapshot. The render thread picks up the latest snapshot each frame and hands old
// snapshots back so their memory is freed here, not on the render thread.
class Session {
public:
    Session() = default;
    ~Session();
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;

    // `dirty`: the document has changes that are not in its project file (a restored session).
    void start(doc::Document initial, bool dirty = false);
    void stop();

    // Any thread. False if the queue is full (the command is dropped).
    bool submit(doc::CommandPtr cmd);
    // Any thread: the latest published snapshot.
    [[nodiscard]] doc::DocPtr latest() const { return current_.load(std::memory_order_acquire); }
    // Render thread only: return a snapshot it no longer uses.
    void retire(doc::DocPtr doc);
    [[nodiscard]] std::shared_ptr<const SessionStatus> status() const { return status_.load(std::memory_order_acquire); }

private:
    void thread_main();
    void handle(doc::Command& cmd);
    void publish(doc::DocPtr next);
    void publish_status(std::string message = {});
    void wake();

    std::atomic<doc::DocPtr> current_;
    std::atomic<std::shared_ptr<const SessionStatus>> status_;
    doc::History history_;
    std::string last_message_;
    std::uint64_t saved_structure_ = 0, saved_value_ = 0;
    std::uint64_t applied_ = 0;

    core::MpmcQueue<doc::Command*, 4096> commands_;
    core::SpscQueue<doc::DocPtr, 256> retired_;
    std::atomic<bool> running_{false};
    std::mutex mutex_;
    std::condition_variable cv_;
    std::atomic<bool> pending_{false};
    std::thread thread_;
};

} // namespace vjjjj::app
