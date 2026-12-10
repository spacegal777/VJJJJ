#pragma once
// Metal render loop. Include "vjjjj/realtime/render_loop.hpp", not this file.

#include "vjjjj/realtime/frame_stats.hpp"
#include "vjjjj/rhi/device.hpp"
#include "vjjjj/rhi/swapchain.hpp"

#include <array>
#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <thread>

namespace vjjjj::realtime {

// Everything a renderer needs to record one frame. Valid only during record().
struct FrameContext {
    rhi::CommandList* cmd = nullptr;
    rhi::ObjRef back_buffer; // id<MTLTexture> of the window's drawable; empty if none was available
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    double engine_time = 0.0; // seconds since loop start (live mode)
    double delta_time = 0.0;  // seconds since previous frame
    std::uint64_t frame_number = 0;
    std::uint32_t frame_slot = 0;
    FrameStats* stats = nullptr;

    // Optional projector output (second layer). Empty when no output window is open.
    rhi::ObjRef output_buffer; // id<MTLTexture>
    std::uint32_t output_width = 0;
    std::uint32_t output_height = 0;
};

struct RendererInit {
    rhi::Device* device = nullptr;
    std::uint32_t back_buffer_format = 0; // MTLPixelFormat
    std::uint32_t frames_in_flight = 0;
};

// Implemented by whatever produces frame content. All methods are called on the render thread.
class IFrameRenderer {
public:
    virtual ~IFrameRenderer() = default;
    virtual bool on_start(const RendererInit& init) = 0;
    virtual void record(FrameContext& ctx) = 0;
    virtual void on_stop() = 0;
};

struct RenderLoopDesc {
    std::uint32_t frames_in_flight = 2;
    bool vsync = true;
    double run_seconds = 0.0; // > 0: stop automatically after this long (benchmark/verification runs)
};

enum class LoopExit { Running, Requested, TimeElapsed, Error };

// Projector output: the CAMetalLayer* of its window's view.
using OutputHandle = void*;

// The render thread. Paces frames by the layer's drawables and the frames-in-flight fences,
// applies resize requests at frame boundaries.
class RenderLoop {
public:
    static constexpr std::uint32_t kMaxFramesInFlight = 3;

    RenderLoop(rhi::Device& device, rhi::Swapchain& swapchain, IFrameRenderer& renderer, const RenderLoopDesc& desc);
    ~RenderLoop();

    RenderLoop(const RenderLoop&) = delete;
    RenderLoop& operator=(const RenderLoop&) = delete;

    void start();
    void request_stop();
    void join();

    // Callable from any thread; applied at the next frame boundary (drawable size in pixels).
    void request_resize(std::uint32_t width, std::uint32_t height);

    // Projector output. Any thread. Opening creates a swapchain for the layer at the next frame
    // boundary; closing calls `on_output_closed(layer)` on the render thread once it is gone.
    void request_output(OutputHandle layer, std::uint32_t width, std::uint32_t height);
    void request_output_close();
    std::function<void(OutputHandle)> on_output_closed;
    [[nodiscard]] bool output_open() const { return output_open_.load(std::memory_order_acquire); }

    [[nodiscard]] bool running() const { return exit_.load(std::memory_order_acquire) == LoopExit::Running; }
    [[nodiscard]] LoopExit exit_reason() const { return exit_.load(std::memory_order_acquire); }

    // Only valid after join().
    [[nodiscard]] FrameStats& stats() { return stats_; }
    [[nodiscard]] const std::string& error() const { return error_; }

private:
    void thread_main();
    void apply_pending_resize();
    void apply_output_request();

    struct OutputRequest {
        OutputHandle layer = nullptr;
        std::uint32_t width = 0, height = 0;
    };
    std::atomic<int> output_request_{0}; // 0 none, 1 open (data in output_req_), 2 close
    OutputRequest output_req_;
    std::unique_ptr<rhi::Swapchain> output_;
    OutputHandle output_layer_ = nullptr;
    std::atomic<bool> output_open_{false};
    double main_refresh_ms_ = 0.0;

    rhi::Device& device_;
    rhi::Swapchain& swapchain_;
    IFrameRenderer& renderer_;
    RenderLoopDesc desc_;

    std::thread thread_;
    std::atomic<bool> stop_requested_{false};
    std::atomic<LoopExit> exit_{LoopExit::Running};
    std::atomic<std::uint64_t> pending_resize_{0}; // (w << 32 | h), 0 = none
    std::string error_;

    std::uint64_t slot_fence_[kMaxFramesInFlight] = {};
    // GPU milliseconds per slot, written by command-buffer completion handlers.
    std::shared_ptr<std::array<std::atomic<double>, kMaxFramesInFlight>> gpu_ms_ =
        std::make_shared<std::array<std::atomic<double>, kMaxFramesInFlight>>();

    FrameStats stats_;
};

} // namespace vjjjj::realtime
