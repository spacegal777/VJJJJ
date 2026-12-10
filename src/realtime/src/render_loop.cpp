#include "vjjjj/realtime/render_loop.hpp"

#include "vjjjj/core/clock.hpp"
#include "vjjjj/core/log.hpp"
#include "vjjjj/rhi/barrier.hpp"
#include "vjjjj/rhi/gpu_timer.hpp"

#include <avrt.h>
#include <dwmapi.h>

#include <algorithm>

namespace vjjjj::realtime {
namespace {

// Whole-run interval log capacity: 1 hour at 240 Hz.
constexpr std::size_t kRunLogCapacity = 240 * 60 * 60;

// Refresh period of the monitor showing `hwnd` (projector outputs often run at 60 Hz while the
// desktop runs faster).
double monitor_refresh_ms(HWND hwnd) {
    MONITORINFOEXW mi{};
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &mi)) return 0.0;
    DEVMODEW dm{};
    dm.dmSize = sizeof(dm);
    if (!EnumDisplaySettingsW(mi.szDevice, ENUM_CURRENT_SETTINGS, &dm) || dm.dmDisplayFrequency <= 1) return 0.0;
    return 1000.0 / static_cast<double>(dm.dmDisplayFrequency);
}

double query_refresh_period_ms() {
    DWM_TIMING_INFO ti{};
    ti.cbSize = sizeof(ti);
    if (SUCCEEDED(DwmGetCompositionTimingInfo(nullptr, &ti)) && ti.qpcRefreshPeriod > 0) {
        return core::qpc_to_ms(static_cast<std::int64_t>(ti.qpcRefreshPeriod));
    }
    return 0.0;
}

} // namespace

RenderLoop::RenderLoop(rhi::Device& device, rhi::Swapchain& swapchain, IFrameRenderer& renderer, const RenderLoopDesc& desc)
    : device_(device), swapchain_(swapchain), renderer_(renderer), desc_(desc), stats_(kRunLogCapacity) {
    desc_.frames_in_flight = std::clamp(desc_.frames_in_flight, 1u, kMaxFramesInFlight);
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
    if (thread_.joinable()) {
        thread_.join();
    }
}

void RenderLoop::request_resize(std::uint32_t width, std::uint32_t height) {
    if (width == 0 || height == 0) {
        return; // minimized: keep the current buffers
    }
    pending_resize_.store((static_cast<std::uint64_t>(width) << 32) | height, std::memory_order_release);
}

void RenderLoop::request_output(HWND hwnd, std::uint32_t width, std::uint32_t height) {
    if (output_request_.load(std::memory_order_acquire) != 0) return; // one request at a time
    output_req_ = {hwnd, width, height};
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
        if (on_output_closed) on_output_closed(output_hwnd_);
        output_hwnd_ = nullptr;
        output_open_.store(false, std::memory_order_release);
        stats_.set_refresh_period_ms(main_refresh_ms_);
    }
    if (req == 1 && output_req_.hwnd) {
        auto sc = rhi::Swapchain::create(device_, {.hwnd = output_req_.hwnd,
                                                   .width = output_req_.width,
                                                   .height = output_req_.height,
                                                   .buffer_count = 3,
                                                   .max_frame_latency = desc_.frames_in_flight});
        if (sc) {
            output_ = std::move(*sc);
            output_hwnd_ = output_req_.hwnd;
            output_open_.store(true, std::memory_order_release);
            const double ms = monitor_refresh_ms(output_hwnd_);
            if (ms > 0.0) stats_.set_refresh_period_ms(ms);
            VJ_LOG_INFO("output window opened: {}x{} ({:.2f} ms refresh)", output_req_.width, output_req_.height, ms);
        } else {
            VJ_LOG_ERROR("output window: {}", sc.error());
            if (on_output_closed) on_output_closed(output_req_.hwnd);
        }
    }
    have_present_stats_ = false;
    output_request_.store(0, std::memory_order_release);
}

bool RenderLoop::init_frame_resources() {
    ID3D12Device* d3d = device_.d3d();
    for (std::uint32_t i = 0; i < desc_.frames_in_flight; ++i) {
        if (FAILED(d3d->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocators_[i])))) {
            error_ = "CreateCommandAllocator failed";
            return false;
        }
    }
    if (FAILED(d3d->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocators_[0].Get(), nullptr, IID_PPV_ARGS(&cmd_)))) {
        error_ = "CreateCommandList failed";
        return false;
    }
    cmd_->Close();
    return true;
}

bool RenderLoop::apply_pending_resize() {
    const std::uint64_t packed = pending_resize_.exchange(0, std::memory_order_acq_rel);
    if (packed == 0) {
        return true;
    }
    const auto w = static_cast<std::uint32_t>(packed >> 32);
    const auto h = static_cast<std::uint32_t>(packed & 0xffffffffu);
    if (w == swapchain_.width() && h == swapchain_.height()) {
        return true;
    }
    // Resizing is a structural, rare event: draining the GPU here is acceptable.
    device_.wait_idle();
    if (HRESULT hr = swapchain_.resize(w, h); FAILED(hr)) {
        error_ = "swapchain resize failed: " + rhi::hresult_to_string(hr);
        return false;
    }
    have_present_stats_ = false;
    return true;
}

void RenderLoop::query_present_statistics(rhi::Swapchain& sc) {
    DXGI_FRAME_STATISTICS fs{};
    if (FAILED(sc.dxgi()->GetFrameStatistics(&fs))) {
        have_present_stats_ = false; // e.g. DXGI_ERROR_FRAME_STATISTICS_DISJOINT
        return;
    }
    // SyncRefreshCount counts vblanks since boot; DXGI sometimes reports 0 (no data yet / disjoint).
    // A delta against such a sample is meaningless, so it is skipped rather than counted.
    if (fs.PresentCount == 0 || fs.SyncRefreshCount == 0) {
        have_present_stats_ = false;
        return;
    }
    if (have_present_stats_ && fs.PresentCount >= last_present_count_ && fs.SyncRefreshCount >= last_sync_refresh_) {
        const UINT presents = fs.PresentCount - last_present_count_;
        const UINT refreshes = fs.SyncRefreshCount - last_sync_refresh_;
        constexpr UINT kSanityLimit = 100000; // ~7 min at 240 Hz between two samples: not a real hitch
        if (presents > 0 && refreshes > presents && refreshes - presents < kSanityLimit) {
            stats_.add_missed_refreshes(refreshes - presents);
        }
    }
    last_present_count_ = fs.PresentCount;
    last_sync_refresh_ = fs.SyncRefreshCount;
    have_present_stats_ = true;
}

void RenderLoop::thread_main() {
    SetThreadDescription(GetCurrentThread(), L"vjjjj.render");
    DWORD mmcss_index = 0;
    HANDLE mmcss = AvSetMmThreadCharacteristicsW(L"Games", &mmcss_index);

    auto fail = [this](std::string message) {
        error_ = std::move(message);
        VJ_LOG_ERROR("render loop: {}", error_);
        exit_.store(LoopExit::Error, std::memory_order_release);
    };

    rhi::GpuTimer gpu_timer;
    if (!init_frame_resources()) {
        fail(error_);
        return;
    }
    if (auto r = gpu_timer.init(device_, desc_.frames_in_flight); !r) {
        fail(r.error());
        return;
    }
    if (!renderer_.on_start({&device_, swapchain_.format(), desc_.frames_in_flight})) {
        fail("renderer failed to start");
        return;
    }

    main_refresh_ms_ = query_refresh_period_ms();
    stats_.set_refresh_period_ms(main_refresh_ms_);
    VJ_LOG_INFO("render loop started: {} frames in flight, vsync {}, refresh period {:.3f} ms",
                desc_.frames_in_flight, desc_.vsync ? "on" : "off", stats_.refresh_period_ms());

    const std::int64_t t_start = core::qpc_now();
    std::int64_t t_prev = t_start;
    std::uint64_t frame = 0;
    LoopExit reason = LoopExit::Requested;

    while (!stop_requested_.load(std::memory_order_acquire)) {
        if (output_) {
            // Paced by the projector; the GUI window's latency object is drained without waiting.
            output_->wait_for_next_frame(1000);
            swapchain_.wait_for_next_frame(0);
        } else {
            swapchain_.wait_for_next_frame(1000);
        }

        const std::int64_t t_frame = core::qpc_now();
        const double engine_time = core::qpc_to_seconds(t_frame - t_start);
        if (desc_.run_seconds > 0.0 && engine_time >= desc_.run_seconds) {
            reason = LoopExit::TimeElapsed;
            break;
        }
        if (!apply_pending_resize()) {
            fail(error_);
            break;
        }
        apply_output_request();

        const std::uint32_t slot = static_cast<std::uint32_t>(frame % desc_.frames_in_flight);
        device_.wait_cpu(slot_fence_[slot]);
        const double gpu_ms = gpu_timer.read_ms(slot);

        allocators_[slot]->Reset();
        cmd_->Reset(allocators_[slot].Get(), nullptr);
        gpu_timer.begin(cmd_.Get(), slot);

        const std::uint32_t bb = swapchain_.current_index();
        ID3D12Resource* back_buffer = swapchain_.back_buffer(bb);
        rhi::transition(cmd_.Get(), back_buffer, D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_RENDER_TARGET);

        FrameContext ctx;
        ctx.cmd = cmd_.Get();
        ctx.back_buffer = back_buffer;
        ctx.rtv = swapchain_.rtv(bb);
        ctx.width = swapchain_.width();
        ctx.height = swapchain_.height();
        ctx.engine_time = engine_time;
        ctx.delta_time = core::qpc_to_seconds(t_frame - t_prev);
        ctx.frame_number = frame;
        ctx.frame_slot = slot;
        ctx.stats = &stats_;
        ID3D12Resource* out_buffer = nullptr;
        if (output_) {
            const std::uint32_t ob = output_->current_index();
            out_buffer = output_->back_buffer(ob);
            rhi::transition(cmd_.Get(), out_buffer, D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_RENDER_TARGET);
            ctx.output_buffer = out_buffer;
            ctx.output_rtv = output_->rtv(ob);
            ctx.output_width = output_->width();
            ctx.output_height = output_->height();
        }
        renderer_.record(ctx);

        if (out_buffer) {
            rhi::transition(cmd_.Get(), out_buffer, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PRESENT);
        }
        rhi::transition(cmd_.Get(), back_buffer, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PRESENT);
        gpu_timer.end(cmd_.Get(), slot);
        if (FAILED(cmd_->Close())) {
            fail("command list Close failed");
            break;
        }
        ID3D12CommandList* lists[] = {cmd_.Get()};
        device_.direct_queue()->ExecuteCommandLists(1, lists);

        HRESULT present_hr = S_OK;
        if (output_) {
            present_hr = output_->present(true);
            const HRESULT gui_hr = swapchain_.present(false);
            if (FAILED(gui_hr) && SUCCEEDED(present_hr)) present_hr = gui_hr;
        } else {
            present_hr = swapchain_.present(desc_.vsync);
        }
        slot_fence_[slot] = device_.signal();
        if (present_hr == DXGI_ERROR_DEVICE_REMOVED || present_hr == DXGI_ERROR_DEVICE_RESET) {
            device_.report_device_removed();
            fail("device removed during present (device recovery is not implemented yet)");
            break;
        }
        query_present_statistics(output_ ? *output_ : swapchain_);
        device_.collect_garbage();

        const std::int64_t t_end = core::qpc_now();
        stats_.record({core::qpc_to_ms(t_frame - t_prev), core::qpc_to_ms(t_end - t_frame), gpu_ms});
        t_prev = t_frame;
        ++frame;
    }

    device_.wait_idle();
    if (output_) {
        output_.reset();
        output_open_.store(false, std::memory_order_release);
        if (on_output_closed) on_output_closed(output_hwnd_);
    }
    renderer_.on_stop();
    if (mmcss) {
        AvRevertMmThreadCharacteristics(mmcss);
    }
    if (exit_.load(std::memory_order_acquire) == LoopExit::Running) {
        exit_.store(reason, std::memory_order_release);
    }
}

} // namespace vjjjj::realtime
