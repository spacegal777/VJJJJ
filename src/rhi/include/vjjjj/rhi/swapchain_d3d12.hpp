#pragma once
// DXGI swapchain. Include "vjjjj/rhi/swapchain.hpp", not this file.

#include "vjjjj/rhi/device.hpp"

#include <array>
#include <cstdint>
#include <expected>
#include <memory>
#include <string>

namespace vjjjj::rhi {

struct SwapchainDesc {
    HWND hwnd = nullptr;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::uint32_t buffer_count = 3;
    std::uint32_t max_frame_latency = 2;
    DXGI_FORMAT format = DXGI_FORMAT_R8G8B8A8_UNORM;
};

// Flip-model swapchain with a frame-latency waitable object (REALTIME_ENGINE.md §2).
// All methods except creation must be called from the render thread.
class Swapchain {
public:
    static constexpr std::uint32_t kMaxBuffers = 4;

    [[nodiscard]] static std::expected<std::unique_ptr<Swapchain>, std::string> create(Device& device, const SwapchainDesc& desc);
    ~Swapchain();

    Swapchain(const Swapchain&) = delete;
    Swapchain& operator=(const Swapchain&) = delete;

    // Blocks until DXGI is ready to accept a new frame (or timeout). Returns false on timeout.
    bool wait_for_next_frame(DWORD timeout_ms);

    // The GPU must be idle with respect to the back buffers when calling this.
    [[nodiscard]] HRESULT resize(std::uint32_t width, std::uint32_t height);

    [[nodiscard]] HRESULT present(bool vsync);

    [[nodiscard]] std::uint32_t current_index() const { return swapchain_->GetCurrentBackBufferIndex(); }
    [[nodiscard]] ID3D12Resource* back_buffer(std::uint32_t i) const { return buffers_[i].Get(); }
    [[nodiscard]] D3D12_CPU_DESCRIPTOR_HANDLE rtv(std::uint32_t i) const;
    [[nodiscard]] std::uint32_t width() const { return width_; }
    [[nodiscard]] std::uint32_t height() const { return height_; }
    [[nodiscard]] DXGI_FORMAT format() const { return format_; }
    [[nodiscard]] IDXGISwapChain3* dxgi() const { return swapchain_.Get(); }

private:
    Swapchain() = default;
    HRESULT acquire_buffers();

    Device* device_ = nullptr;
    ComPtr<IDXGISwapChain3> swapchain_;
    ComPtr<ID3D12DescriptorHeap> rtv_heap_;
    std::uint32_t rtv_stride_ = 0;
    std::array<ComPtr<ID3D12Resource>, kMaxBuffers> buffers_{};
    HANDLE waitable_ = nullptr;
    std::uint32_t buffer_count_ = 0;
    std::uint32_t width_ = 0;
    std::uint32_t height_ = 0;
    DXGI_FORMAT format_ = DXGI_FORMAT_UNKNOWN;
    UINT flags_ = 0;
};

} // namespace vjjjj::rhi
