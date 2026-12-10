#include "vjjjj/rhi/device.hpp"

#include "vjjjj/core/assert.hpp"
#include "vjjjj/core/log.hpp"
#include "vjjjj/core/platform.hpp"

#include <d3d12sdklayers.h>

#include <format>

namespace vjjjj::rhi {
namespace {

std::string narrow(const wchar_t* w) {
    const int len = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<std::size_t>(len > 0 ? len - 1 : 0), '\0');
    if (len > 1) {
        WideCharToMultiByte(CP_UTF8, 0, w, -1, out.data(), len, nullptr, nullptr);
    }
    return out;
}

constexpr D3D_FEATURE_LEVEL kMinFeatureLevel = D3D_FEATURE_LEVEL_12_0;

} // namespace

std::string hresult_to_string(HRESULT hr) {
    return std::format("0x{:08X}", static_cast<std::uint32_t>(hr));
}

std::expected<std::unique_ptr<Device>, std::string> Device::create(const DeviceDesc& desc) {
    std::unique_ptr<Device> dev(new Device());

    UINT factory_flags = 0;
    if (desc.debug_layer) {
        ComPtr<ID3D12Debug1> debug;
        if (SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&debug)))) {
            debug->EnableDebugLayer();
            debug->SetEnableGPUBasedValidation(desc.gpu_validation ? TRUE : FALSE);
            factory_flags |= DXGI_CREATE_FACTORY_DEBUG;
            dev->validation_active_ = true;
        } else {
            VJ_LOG_WARN("D3D12 debug layer requested but unavailable (install Windows 'Graphics Tools'); continuing without validation");
        }
    }

    if (HRESULT hr = CreateDXGIFactory2(factory_flags, IID_PPV_ARGS(&dev->factory_)); FAILED(hr)) {
        return std::unexpected("CreateDXGIFactory2 failed: " + hresult_to_string(hr));
    }

    // VJJJJ_FORCE_WARP=1: use WARP even when the caller asked for hardware. For CI machines
    // without a GPU (TESTING.md); never set on a show machine.
    const bool use_warp = desc.use_warp || core::platform::env_path("VJJJJ_FORCE_WARP") == "1";
    if (use_warp) {
        if (HRESULT hr = dev->factory_->EnumWarpAdapter(IID_PPV_ARGS(&dev->adapter_)); FAILED(hr)) {
            return std::unexpected("EnumWarpAdapter failed: " + hresult_to_string(hr));
        }
    } else {
        for (UINT i = 0;; ++i) {
            ComPtr<IDXGIAdapter1> candidate;
            if (dev->factory_->EnumAdapterByGpuPreference(i, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE,
                                                          IID_PPV_ARGS(&candidate)) == DXGI_ERROR_NOT_FOUND) {
                break;
            }
            DXGI_ADAPTER_DESC1 ad{};
            candidate->GetDesc1(&ad);
            if (ad.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) {
                continue;
            }
            if (SUCCEEDED(D3D12CreateDevice(candidate.Get(), kMinFeatureLevel, __uuidof(ID3D12Device), nullptr))) {
                dev->adapter_ = candidate;
                break;
            }
        }
        if (!dev->adapter_) {
            return std::unexpected("no hardware adapter supports Direct3D 12 feature level 12_0 (try --warp)");
        }
    }

    DXGI_ADAPTER_DESC1 ad{};
    dev->adapter_->GetDesc1(&ad);
    dev->adapter_name_ = narrow(ad.Description);

    if (HRESULT hr = D3D12CreateDevice(dev->adapter_.Get(), kMinFeatureLevel, IID_PPV_ARGS(&dev->device_)); FAILED(hr)) {
        return std::unexpected("D3D12CreateDevice failed: " + hresult_to_string(hr));
    }

    if (dev->validation_active_ && SUCCEEDED(dev->device_.As(&dev->info_queue_))) {
        dev->info_queue_->RegisterMessageCallback(&Device::on_debug_message, D3D12_MESSAGE_CALLBACK_FLAG_NONE,
                                                  dev.get(), &dev->debug_callback_cookie_);
    }

    D3D12_COMMAND_QUEUE_DESC qd{};
    qd.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
    qd.Priority = D3D12_COMMAND_QUEUE_PRIORITY_HIGH;
    if (HRESULT hr = dev->device_->CreateCommandQueue(&qd, IID_PPV_ARGS(&dev->queue_)); FAILED(hr)) {
        return std::unexpected("CreateCommandQueue failed: " + hresult_to_string(hr));
    }
    dev->queue_->SetName(L"vjjjj.direct");

    if (HRESULT hr = dev->device_->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&dev->fence_)); FAILED(hr)) {
        return std::unexpected("CreateFence failed: " + hresult_to_string(hr));
    }
    dev->fence_event_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!dev->fence_event_) {
        return std::unexpected("CreateEvent failed");
    }

    BOOL tearing = FALSE;
    if (SUCCEEDED(dev->factory_->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING, &tearing, sizeof(tearing)))) {
        dev->tearing_supported_ = tearing == TRUE;
    }

    VJ_LOG_INFO("D3D12 device: {} (validation {}, tearing {})", dev->adapter_name_,
                dev->validation_active_ ? "on" : "off", dev->tearing_supported_ ? "yes" : "no");
    return dev;
}

Device::~Device() {
    if (queue_ && fence_) {
        wait_idle();
    }
    deferred_.clear();
    if (info_queue_ && debug_callback_cookie_ != 0) {
        info_queue_->UnregisterMessageCallback(debug_callback_cookie_);
    }
    if (fence_event_) {
        CloseHandle(fence_event_);
    }
}

void CALLBACK Device::on_debug_message(D3D12_MESSAGE_CATEGORY, D3D12_MESSAGE_SEVERITY severity,
                                       D3D12_MESSAGE_ID id, LPCSTR description, void* context) {
    auto* self = static_cast<Device*>(context);
    switch (severity) {
    case D3D12_MESSAGE_SEVERITY_CORRUPTION:
    case D3D12_MESSAGE_SEVERITY_ERROR:
        self->validation_errors_.fetch_add(1, std::memory_order_relaxed);
        VJ_LOG_ERROR("D3D12 [{}]: {}", static_cast<int>(id), description);
        break;
    case D3D12_MESSAGE_SEVERITY_WARNING:
        self->validation_warnings_.fetch_add(1, std::memory_order_relaxed);
        VJ_LOG_WARN("D3D12 [{}]: {}", static_cast<int>(id), description);
        break;
    default:
        break;
    }
}

std::uint64_t Device::signal() {
    const std::uint64_t value = next_fence_value_++;
    queue_->Signal(fence_.Get(), value);
    last_signaled_ = value;
    return value;
}

void Device::wait_cpu(std::uint64_t fence_value) {
    if (fence_->GetCompletedValue() >= fence_value) {
        return;
    }
    fence_->SetEventOnCompletion(fence_value, fence_event_);
    WaitForSingleObject(fence_event_, INFINITE);
}

std::uint64_t Device::completed_value() const {
    return fence_->GetCompletedValue();
}

void Device::wait_idle() {
    wait_cpu(signal());
}

void Device::defer_release(ComPtr<IUnknown> object) {
    if (object) {
        deferred_.emplace_back(last_signaled_ + 1, std::move(object));
    }
}

void Device::collect_garbage() {
    if (deferred_.empty()) {
        return;
    }
    const std::uint64_t done = completed_value();
    std::erase_if(deferred_, [done](const auto& entry) { return entry.first <= done; });
}

HRESULT Device::report_device_removed() const {
    const HRESULT reason = device_->GetDeviceRemovedReason();
    VJ_LOG_ERROR("D3D12 device removed, reason {}", hresult_to_string(reason));
    return reason;
}

} // namespace vjjjj::rhi
