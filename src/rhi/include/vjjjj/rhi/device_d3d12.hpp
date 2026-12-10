#pragma once
// Direct3D 12 device. Include "vjjjj/rhi/device.hpp", not this file.

#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <atomic>
#include <cstdint>
#include <expected>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace vjjjj::rhi {

using Microsoft::WRL::ComPtr;

// What GPU work is recorded into (backend-neutral name; device_metal.hpp has its own).
using CommandList = ID3D12GraphicsCommandList;

struct DeviceDesc {
    bool debug_layer = true;     // D3D12 debug layer (requires Windows "Graphics Tools")
    bool gpu_validation = false; // GPU-based validation (slow; tests/diagnostics only)
    bool use_warp = false;       // software rasterizer, for machines without a suitable GPU
};

// Owns the DXGI factory, adapter, D3D12 device, the direct queue and its fence,
// and deferred release of GPU objects (REALTIME_ENGINE.md §4).
class Device {
public:
    [[nodiscard]] static std::expected<std::unique_ptr<Device>, std::string> create(const DeviceDesc& desc);
    ~Device();

    Device(const Device&) = delete;
    Device& operator=(const Device&) = delete;

    [[nodiscard]] ID3D12Device* d3d() const { return device_.Get(); }
    [[nodiscard]] IDXGIFactory6* factory() const { return factory_.Get(); }
    [[nodiscard]] ID3D12CommandQueue* direct_queue() const { return queue_.Get(); }
    [[nodiscard]] const std::string& adapter_name() const { return adapter_name_; }
    [[nodiscard]] bool tearing_supported() const { return tearing_supported_; }
    [[nodiscard]] bool validation_active() const { return validation_active_; }

    // Direct-queue fence.
    std::uint64_t signal();
    void wait_cpu(std::uint64_t fence_value);
    [[nodiscard]] std::uint64_t completed_value() const;
    // The value the next signal() will use: GPU work recorded now completes at this fence value.
    [[nodiscard]] std::uint64_t next_signal_value() const { return next_fence_value_; }
    void wait_idle();

    // Debug-layer message counters (zero if validation is inactive).
    [[nodiscard]] std::uint32_t validation_errors() const { return validation_errors_.load(); }
    [[nodiscard]] std::uint32_t validation_warnings() const { return validation_warnings_.load(); }

    // Keep `object` alive until the GPU has passed the last submitted fence value.
    // Call from the render thread only.
    void defer_release(ComPtr<IUnknown> object);
    // Releases objects whose fence has completed. Render thread only.
    void collect_garbage();

    // Logs DRED / removal reason after a device-removed error. Returns the HRESULT reason.
    HRESULT report_device_removed() const;

private:
    Device() = default;
    static void CALLBACK on_debug_message(D3D12_MESSAGE_CATEGORY, D3D12_MESSAGE_SEVERITY,
                                          D3D12_MESSAGE_ID, LPCSTR, void* context);

    ComPtr<IDXGIFactory6> factory_;
    ComPtr<IDXGIAdapter1> adapter_;
    ComPtr<ID3D12Device> device_;
    ComPtr<ID3D12CommandQueue> queue_;
    ComPtr<ID3D12Fence> fence_;
    HANDLE fence_event_ = nullptr;
    std::uint64_t next_fence_value_ = 1;
    std::uint64_t last_signaled_ = 0;

    ComPtr<ID3D12InfoQueue1> info_queue_;
    DWORD debug_callback_cookie_ = 0;
    std::atomic<std::uint32_t> validation_errors_{0};
    std::atomic<std::uint32_t> validation_warnings_{0};

    std::vector<std::pair<std::uint64_t, ComPtr<IUnknown>>> deferred_;

    std::string adapter_name_;
    bool tearing_supported_ = false;
    bool validation_active_ = false;
};

[[nodiscard]] std::string hresult_to_string(HRESULT hr);

} // namespace vjjjj::rhi
