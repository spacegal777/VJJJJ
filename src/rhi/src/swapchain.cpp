#include "vjjjj/rhi/swapchain.hpp"

#include "vjjjj/core/log.hpp"

#include <algorithm>

namespace vjjjj::rhi {

std::expected<std::unique_ptr<Swapchain>, std::string> Swapchain::create(Device& device, const SwapchainDesc& desc) {
    if (desc.buffer_count < 2 || desc.buffer_count > kMaxBuffers) {
        return std::unexpected("swapchain buffer_count must be 2..4");
    }
    std::unique_ptr<Swapchain> sc(new Swapchain());
    sc->device_ = &device;
    sc->buffer_count_ = desc.buffer_count;
    sc->width_ = std::max(1u, desc.width);
    sc->height_ = std::max(1u, desc.height);
    sc->format_ = desc.format;
    sc->flags_ = DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;
    if (device.tearing_supported()) {
        sc->flags_ |= DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING;
    }

    DXGI_SWAP_CHAIN_DESC1 sd{};
    sd.Width = sc->width_;
    sd.Height = sc->height_;
    sd.Format = desc.format;
    sd.SampleDesc.Count = 1;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.BufferCount = desc.buffer_count;
    sd.Scaling = DXGI_SCALING_NONE;
    sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    sd.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
    sd.Flags = sc->flags_;

    ComPtr<IDXGISwapChain1> sc1;
    if (HRESULT hr = device.factory()->CreateSwapChainForHwnd(device.direct_queue(), desc.hwnd, &sd, nullptr, nullptr, &sc1);
        FAILED(hr)) {
        return std::unexpected("CreateSwapChainForHwnd failed: " + hresult_to_string(hr));
    }
    // VJJJJ manages fullscreen itself (borderless windows); disable DXGI's Alt+Enter.
    device.factory()->MakeWindowAssociation(desc.hwnd, DXGI_MWA_NO_ALT_ENTER);
    if (HRESULT hr = sc1.As(&sc->swapchain_); FAILED(hr)) {
        return std::unexpected("IDXGISwapChain3 unavailable: " + hresult_to_string(hr));
    }
    sc->swapchain_->SetMaximumFrameLatency(std::max(1u, desc.max_frame_latency));
    sc->waitable_ = sc->swapchain_->GetFrameLatencyWaitableObject();

    D3D12_DESCRIPTOR_HEAP_DESC hd{};
    hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
    hd.NumDescriptors = kMaxBuffers;
    if (HRESULT hr = device.d3d()->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&sc->rtv_heap_)); FAILED(hr)) {
        return std::unexpected("CreateDescriptorHeap(RTV) failed: " + hresult_to_string(hr));
    }
    sc->rtv_stride_ = device.d3d()->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);

    if (HRESULT hr = sc->acquire_buffers(); FAILED(hr)) {
        return std::unexpected("acquiring swapchain buffers failed: " + hresult_to_string(hr));
    }
    return sc;
}

Swapchain::~Swapchain() {
    if (waitable_) {
        CloseHandle(waitable_);
    }
}

HRESULT Swapchain::acquire_buffers() {
    for (std::uint32_t i = 0; i < buffer_count_; ++i) {
        if (HRESULT hr = swapchain_->GetBuffer(i, IID_PPV_ARGS(&buffers_[i])); FAILED(hr)) {
            return hr;
        }
        buffers_[i]->SetName(L"vjjjj.backbuffer");
        device_->d3d()->CreateRenderTargetView(buffers_[i].Get(), nullptr, rtv(i));
    }
    return S_OK;
}

D3D12_CPU_DESCRIPTOR_HANDLE Swapchain::rtv(std::uint32_t i) const {
    D3D12_CPU_DESCRIPTOR_HANDLE h = rtv_heap_->GetCPUDescriptorHandleForHeapStart();
    h.ptr += static_cast<SIZE_T>(i) * rtv_stride_;
    return h;
}

bool Swapchain::wait_for_next_frame(DWORD timeout_ms) {
    return WaitForSingleObjectEx(waitable_, timeout_ms, TRUE) == WAIT_OBJECT_0;
}

HRESULT Swapchain::resize(std::uint32_t width, std::uint32_t height) {
    width = std::max(1u, width);
    height = std::max(1u, height);
    if (width == width_ && height == height_) {
        return S_OK;
    }
    for (auto& b : buffers_) {
        b.Reset();
    }
    if (HRESULT hr = swapchain_->ResizeBuffers(buffer_count_, width, height, format_, flags_); FAILED(hr)) {
        return hr;
    }
    width_ = width;
    height_ = height;
    return acquire_buffers();
}

HRESULT Swapchain::present(bool vsync) {
    const UINT interval = vsync ? 1 : 0;
    const UINT flags = (!vsync && (flags_ & DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING)) ? DXGI_PRESENT_ALLOW_TEARING : 0;
    return swapchain_->Present(interval, flags);
}

} // namespace vjjjj::rhi
