#pragma once

#include <array>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace vjjjj::media {

// Small still images of video/image clips for the clip browser. A worker thread opens each file,
// seeks to ~10% of its length, decodes one frame and scales it to kWidth x kHeight RGBA8 (cropped
// to fill). Requests never block the caller; results are collected with poll().
class ThumbnailCache {
public:
    static constexpr int kWidth = 160;
    static constexpr int kHeight = 90;

    struct Result {
        std::string path;
        bool ok = false;
        std::string error;
        std::vector<std::uint8_t> rgba; // kWidth * kHeight * 4 when ok
        double duration = 0.0;          // seconds (0 for images / unknown)
    };

    ThumbnailCache();
    ~ThumbnailCache();
    ThumbnailCache(const ThumbnailCache&) = delete;
    ThumbnailCache& operator=(const ThumbnailCache&) = delete;

    // Queues `path` unless it was requested before. Never blocks (drops the request if the queue
    // is busy this instant; the caller asks again next frame).
    void request(const std::string& path_utf8);
    // Moves finished thumbnails into `out` if the lock is free. Never blocks.
    void poll(std::vector<Result>& out);

    // Decodes one thumbnail synchronously (used by the worker and by tests).
    [[nodiscard]] static Result make(const std::string& path_utf8);

private:
    void worker();
    std::mutex mutex_;
    std::condition_variable cv_;
    std::deque<std::string> queue_;
    std::vector<std::string> requested_;
    std::vector<Result> done_;
    bool stop_ = false;
    std::thread thread_;
};

} // namespace vjjjj::media
