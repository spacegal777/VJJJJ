// GPU integration test: clear an offscreen render target, copy to a readback buffer,
// and verify the pixels. Runs with the D3D12 debug layer; any validation error fails the test.
#include "vjjjj/rhi/barrier.hpp"
#include "vjjjj/rhi/device.hpp"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <cstring>

using namespace vjjjj::rhi;

namespace {

struct Readback {
    ComPtr<ID3D12Resource> texture;
    ComPtr<ID3D12Resource> buffer;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{};
};

void run_clear_test(bool use_warp) {
    auto created = Device::create(DeviceDesc{.debug_layer = true, .gpu_validation = false, .use_warp = use_warp});
    REQUIRE(created.has_value());
    Device& device = **created;
    ID3D12Device* d3d = device.d3d();

    constexpr UINT kWidth = 64;
    constexpr UINT kHeight = 32;

    D3D12_HEAP_PROPERTIES default_heap{.Type = D3D12_HEAP_TYPE_DEFAULT};
    D3D12_RESOURCE_DESC td{};
    td.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    td.Width = kWidth;
    td.Height = kHeight;
    td.DepthOrArraySize = 1;
    td.MipLevels = 1;
    td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;

    const float clear[4] = {1.0f, 0.0f, 0.5f, 1.0f};
    D3D12_CLEAR_VALUE cv{.Format = td.Format};
    std::memcpy(cv.Color, clear, sizeof(clear));

    Readback rb;
    REQUIRE(SUCCEEDED(d3d->CreateCommittedResource(&default_heap, D3D12_HEAP_FLAG_NONE, &td,
                                                   D3D12_RESOURCE_STATE_RENDER_TARGET, &cv, IID_PPV_ARGS(&rb.texture))));

    UINT64 total = 0;
    d3d->GetCopyableFootprints(&td, 0, 1, 0, &rb.footprint, nullptr, nullptr, &total);
    D3D12_HEAP_PROPERTIES readback_heap{.Type = D3D12_HEAP_TYPE_READBACK};
    D3D12_RESOURCE_DESC bd{};
    bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    bd.Width = total;
    bd.Height = 1;
    bd.DepthOrArraySize = 1;
    bd.MipLevels = 1;
    bd.SampleDesc.Count = 1;
    bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    REQUIRE(SUCCEEDED(d3d->CreateCommittedResource(&readback_heap, D3D12_HEAP_FLAG_NONE, &bd,
                                                   D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&rb.buffer))));

    D3D12_DESCRIPTOR_HEAP_DESC hd{.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV, .NumDescriptors = 1};
    ComPtr<ID3D12DescriptorHeap> rtv_heap;
    REQUIRE(SUCCEEDED(d3d->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&rtv_heap))));
    const D3D12_CPU_DESCRIPTOR_HANDLE rtv = rtv_heap->GetCPUDescriptorHandleForHeapStart();
    d3d->CreateRenderTargetView(rb.texture.Get(), nullptr, rtv);

    ComPtr<ID3D12CommandAllocator> alloc;
    ComPtr<ID3D12GraphicsCommandList> cmd;
    REQUIRE(SUCCEEDED(d3d->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&alloc))));
    REQUIRE(SUCCEEDED(d3d->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, alloc.Get(), nullptr, IID_PPV_ARGS(&cmd))));

    cmd->ClearRenderTargetView(rtv, clear, 0, nullptr);
    transition(cmd.Get(), rb.texture.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE);
    D3D12_TEXTURE_COPY_LOCATION dst{.pResource = rb.buffer.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
    dst.PlacedFootprint = rb.footprint;
    D3D12_TEXTURE_COPY_LOCATION src{.pResource = rb.texture.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
    src.SubresourceIndex = 0;
    cmd->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
    REQUIRE(SUCCEEDED(cmd->Close()));

    ID3D12CommandList* lists[] = {cmd.Get()};
    device.direct_queue()->ExecuteCommandLists(1, lists);
    device.wait_idle();

    void* mapped = nullptr;
    D3D12_RANGE read_range{0, static_cast<SIZE_T>(total)};
    REQUIRE(SUCCEEDED(rb.buffer->Map(0, &read_range, &mapped)));
    bool all_match = true;
    for (UINT y = 0; y < kHeight && all_match; ++y) {
        const auto* row = static_cast<const std::uint8_t*>(mapped) + rb.footprint.Offset + y * rb.footprint.Footprint.RowPitch;
        for (UINT x = 0; x < kWidth; ++x) {
            const std::uint8_t* px = row + x * 4;
            // 0.5 * 255 = 127.5 -> 127 or 128 depending on rounding.
            if (px[0] != 255 || px[1] != 0 || (px[2] != 127 && px[2] != 128) || px[3] != 255) {
                all_match = false;
                break;
            }
        }
    }
    D3D12_RANGE no_write{0, 0};
    rb.buffer->Unmap(0, &no_write);

    REQUIRE(all_match);
    if (device.validation_active()) {
        REQUIRE(device.validation_errors() == 0);
    } else {
        WARN("D3D12 debug layer unavailable; validation not checked");
    }
}

} // namespace

TEST_CASE("Offscreen clear + readback on WARP", "[rhi][gpu]") {
    run_clear_test(true);
}

TEST_CASE("Offscreen clear + readback on the hardware adapter", "[rhi][gpu][hardware]") {
    run_clear_test(false);
}
