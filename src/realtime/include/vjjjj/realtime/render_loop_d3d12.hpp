#pragma once
// Direct3D 12 render loop. Include "vjjjj/realtime/render_loop.hpp", not this file.

#include "vjjjj/realtime/frame_stats.hpp"
#include "vjjjj/rhi/device.hpp"
#include "vjjjj/rhi/swapchain.hpp"

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <thread>

namespace vjjjj::realtime {

// Everything a renderer needs to record one frame. Valid only during record().
struct FrameContext {
    ID3D12GraphicsCommandList* cmd = nullptr;
    ID3D12Resource* back_buffer = nullptr; // in RENDER_TARGET state during record()
    D3D12_CPU_DESCRIPTOR_HANDLE rtv{};
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    double engine_time = 0.0; // seconds since loop start (live mode)
    double delta_time = 0.0;  // seconds since previous frame
    std::uint64_t frame_number = 0;
    std::uint32_t frame_slot = 0;
    FrameStats* stats = nullptr;

    // Optional projector output (second swapchain). Null when no output window is open.
    ID3D12Resource* output_buffer = nullptr; // in RENDER_TARGET state during record()
    D3D12_CPU_DESCRIPTOR_HANDLE output_rtv{};
    std::uint32_t output_width = 0;
    std::uint32_t output_height = 0;
};

struct RendererInit {
    rhi::Device* device = nullptr;
    DXGI_FORMAT back_buffer_format = DXGI_FORMAT_UNKNOWN;
    std::uint32_t frames_in_flight = 0;
};

// Implemented by whatever produces frame content. In M0 that is the dev shell; from M1 the
// compiled render plan. All methods are called on the render thread.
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

// The render thread (REALTIME_ENGINE.md §2). Owns per-frame command allocators and fences,
// waits on the swapchain's latency object, applies resize requests at frame boundaries.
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

    // Callable from any thread; applied at the next frame boundary.
    void request_resize(std::uint32_t width, std::uint32_t height);

    // Projector output. Any thread. Opening creates a swapchain for `hwnd` at the next frame
    // boundary; while it is open the loop is paced by the output's vsync and the GUI window is
    // presented without waiting. Closing calls `on_output_closed(hwnd)` on the render thread once
    // the swapchain is gone, so the window can then be destroyed by its owner.
    void request_output(HWND hwnd, std::uint32_t width, std::uint32_t height);
    void request_output_close();
    std::function<void(HWND)> on_output_closed;
    [[nodiscard]] bool output_open() const { return output_open_.load(std::memory_order_acquire); }

    [[nodiscard]] bool running() const { return exit_.load(std::memory_order_acquire) == LoopExit::Running; }
    [[nodiscard]] LoopExit exit_reason() const { return exit_.load(std::memory_order_acquire); }

    // Only valid after join().
    [[nodiscard]] FrameStats& stats() { return stats_; }
    [[nodiscard]] const std::string& error() const { return error_; }

private:
    void thread_main();
    bool init_frame_resources();
    bool apply_pending_resize();
    void apply_output_request();
    void query_present_statistics(rhi::Swapchain& sc);

    struct OutputRequest {
        HWND hwnd = nullptr;
        std::uint32_t width = 0, height = 0;
    };
    std::atomic<int> output_request_{0}; // 0 none, 1 open (data in output_req_), 2 close
    OutputRequest output_req_;
    std::unique_ptr<rhi::Swapchain> output_;
    HWND output_hwnd_ = nullptr;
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

    rhi::ComPtr<ID3D12CommandAllocator> allocators_[kMaxFramesInFlight];
    rhi::ComPtr<ID3D12GraphicsCommandList> cmd_;
    std::uint64_t slot_fence_[kMaxFramesInFlight] = {};

    FrameStats stats_;
    UINT last_present_count_ = 0;
    UINT last_sync_refresh_ = 0;
    bool have_present_stats_ = false;
};

} // namespace vjjjj::realtime
