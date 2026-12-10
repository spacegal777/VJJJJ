// Metal render loop: one command buffer per frame, paced by the layer's drawables and the
// frames-in-flight fences.
#include "vjjjj/realtime/render_loop.hpp"

#include "vjjjj/core/clock.hpp"
#include "vjjjj/core/log.hpp"
#include "vjjjj/core/platform.hpp"

#import <Metal/Metal.h>

#include <pthread.h>

#include <algorithm>

namespace vjjjj::realtime {
namespace {

// Whole-run interval log capacity: 1 hour at 240 Hz.
constexpr std::size_t kRunLogCapacity = 240 * 60 * 60;

} // namespace

RenderLoop::RenderLoop(rhi::Device& device, rhi::Swapchain& swapchain, IFrameRenderer& renderer, const RenderLoopDesc& desc)
    : device_(device), swapchain_(swapchain), renderer_(renderer), desc_(desc), stats_(kRunLogCapacity) {
    desc_.frames_in_flight = std::clamp(desc_.frames_in_flight, 1u, kMaxFramesInFlight);
    for (auto& ms : *gpu_ms_) ms.store(-1.0);
}

RenderLoop::~RenderLoop() {
    request_stop();
    join();
}

void RenderLoop::start() {
    thread_ = std::thread([this] { thread_main(); });
}

void RenderLoop::request_stop() {
    stop_requested_.store(true, std::memory_order_release);
}

void RenderLoop::join() {
    if (thread_.joinable()) thread_.join();
}

void RenderLoop::request_resize(std::uint32_t width, std::uint32_t height) {
    if (width == 0 || height == 0) return; // minimized: keep the current size
    pending_resize_.store((static_cast<std::uint64_t>(width) << 32) | height, std::memory_order_release);
}

void RenderLoop::request_output(OutputHandle layer, std::uint32_t width, std::uint32_t height) {
    if (output_request_.load(std::memory_order_acquire) != 0) return; // one request at a time
    output_req_ = {layer, width, height};
    output_request_.store(1, std::memory_order_release);
}

void RenderLoop::request_output_close() {
    int expected = 0;
    output_request_.compare_exchange_strong(expected, 2, std::memory_order_acq_rel);
}

void RenderLoop::apply_output_request() {
    const int req = output_request_.load(std::memory_order_acquire);
    if (req == 0) return;
    // Opening or closing an output is a deliberate, rare action: draining the GPU is acceptable.
    device_.wait_idle();
    if (output_) {
        output_.reset();
        if (on_output_closed) on_output_closed(output_layer_);
        output_layer_ = nullptr;
        output_open_.store(false, std::memory_order_release);
        stats_.set_refresh_period_ms(main_refresh_ms_);
    }
    if (req == 1 && output_req_.layer) {
        auto sc = rhi::Swapchain::create(device_, {.layer = output_req_.layer,
                                                   .width = output_req_.width,
                                                   .height = output_req_.height,
                                                   .buffer_count = 3,
                                                   .max_frame_latency = desc_.frames_in_flight});
        if (sc) {
            output_ = std::move(*sc);
            output_layer_ = output_req_.layer;
            output_open_.store(true, std::memory_order_release);
            swapchain_.set_vsync(false); // paced by the projector, like DXGI's present(0) on Windows
            VJ_LOG_INFO("output window opened: {}x{}", output_req_.width, output_req_.height);
        } else {
            VJ_LOG_ERROR("output window: {}", sc.error());
            if (on_output_closed) on_output_closed(output_req_.layer);
        }
    }
    if (!output_) swapchain_.set_vsync(desc_.vsync);
    output_request_.store(0, std::memory_order_release);
}

void RenderLoop::apply_pending_resize() {
    const std::uint64_t packed = pending_resize_.exchange(0, std::memory_order_acq_rel);
    if (packed == 0) return;
    // CAMetalLayer resizes its drawables itself; frames in flight keep their old ones.
    swapchain_.resize(static_cast<std::uint32_t>(packed >> 32), static_cast<std::uint32_t>(packed & 0xffffffffu));
}

void RenderLoop::thread_main() {
    core::platform::set_thread_name("vjjjj.render");
    pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0);

    auto fail = [this](std::string message) {
        error_ = std::move(message);
        VJ_LOG_ERROR("render loop: {}", error_);
        exit_.store(LoopExit::Error, std::memory_order_release);
    };

    if (!renderer_.on_start({&device_, swapchain_.format(), desc_.frames_in_flight})) {
        fail("renderer failed to start");
        return;
    }
    swapchain_.set_vsync(desc_.vsync);
    main_refresh_ms_ = swapchain_.refresh_period_ms();
    stats_.set_refresh_period_ms(main_refresh_ms_);
    VJ_LOG_INFO("render loop started: {} frames in flight, vsync {}, refresh period {:.3f} ms", desc_.frames_in_flight,
                desc_.vsync ? "on" : "off", stats_.refresh_period_ms());

    const std::int64_t t_start = core::qpc_now();
    std::int64_t t_prev = t_start;
    std::uint64_t frame = 0;
    LoopExit reason = LoopExit::Requested;
    std::uint32_t missing_drawables = 0;

    while (!stop_requested_.load(std::memory_order_acquire)) {
        @autoreleasepool {
            apply_pending_resize();
            apply_output_request();

            const std::uint32_t slot = static_cast<std::uint32_t>(frame % desc_.frames_in_flight);
            device_.wait_cpu(slot_fence_[slot]);
            const double gpu_ms = (*gpu_ms_)[slot].load(std::memory_order_relaxed);

            // Drawables pace the loop: the projector's when it is open, otherwise the window's.
            const bool have_output = output_ && output_->acquire();
            const bool have_window = swapchain_.acquire();
            if (!have_window && ++missing_drawables == 1) VJ_LOG_WARN("no drawable for the window (hidden or minimised?)");
            if (have_window) missing_drawables = 0;

            const std::int64_t t_frame = core::qpc_now();
            const double engine_time = core::qpc_to_seconds(t_frame - t_start);
            if (desc_.run_seconds > 0.0 && engine_time >= desc_.run_seconds) {
                reason = LoopExit::TimeElapsed;
                break;
            }

            rhi::CommandList cmd{device_.new_command_buffer()};
            if (!cmd.buffer) {
                fail("cannot create a command buffer");
                break;
            }
            FrameContext ctx;
            ctx.cmd = &cmd;
            if (have_window) ctx.back_buffer = swapchain_.back_buffer();
            ctx.width = swapchain_.width();
            ctx.height = swapchain_.height();
            ctx.engine_time = engine_time;
            ctx.delta_time = core::qpc_to_seconds(t_frame - t_prev);
            ctx.frame_number = frame;
            ctx.frame_slot = slot;
            ctx.stats = &stats_;
            if (have_output) {
                ctx.output_buffer = output_->back_buffer();
                ctx.output_width = output_->width();
                ctx.output_height = output_->height();
            }
            renderer_.record(ctx);
            ctx.back_buffer.reset();
            ctx.output_buffer.reset();

            if (have_output) output_->present(cmd);
            if (have_window) swapchain_.present(cmd);
            id<MTLCommandBuffer> cb = (__bridge id<MTLCommandBuffer>)cmd.buffer.get();
            auto times = gpu_ms_;
            [cb addCompletedHandler:^(id<MTLCommandBuffer> done) {
                const double ms = (done.GPUEndTime - done.GPUStartTime) * 1000.0;
                (*times)[slot].store(ms > 0.0 ? ms : -1.0, std::memory_order_relaxed);
            }];
            slot_fence_[slot] = device_.commit(cmd.buffer);
            device_.collect_garbage();

            const std::int64_t t_end = core::qpc_now();
            stats_.record({core::qpc_to_ms(t_frame - t_prev), core::qpc_to_ms(t_end - t_frame), gpu_ms});
            t_prev = t_frame;
            ++frame;
        }
    }

    device_.wait_idle();
    if (output_) {
        output_.reset();
        output_open_.store(false, std::memory_order_release);
        if (on_output_closed) on_output_closed(output_layer_);
    }
    renderer_.on_stop();
    if (exit_.load(std::memory_order_acquire) == LoopExit::Running) exit_.store(reason, std::memory_order_release);
}

} // namespace vjjjj::realtime
