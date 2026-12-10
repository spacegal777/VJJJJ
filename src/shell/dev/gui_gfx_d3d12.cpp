// GUI graphics backend, Direct3D 12: Dear ImGui's DX12 renderer, a shader-visible SRV heap for the
// textures the GUI shows, and texture uploads through small upload buffers.
#include "gui_common.hpp"

#include <imgui_impl_dx12.h>

namespace vjjjj::shell {

struct GuiGfx {
    static constexpr std::uint32_t kSrvCapacity = 64;
    rhi::ComPtr<ID3D12DescriptorHeap> srv_heap;
    std::uint32_t srv_stride = 0;
    std::uint32_t srv_free_list[kSrvCapacity] = {};
    std::uint32_t srv_free_count = 0;
    D3D12_CPU_DESCRIPTOR_HANDLE image_cpu[16]{};
    D3D12_GPU_DESCRIPTOR_HANDLE image_gpu[16]{};

    void alloc(D3D12_CPU_DESCRIPTOR_HANDLE* cpu, D3D12_GPU_DESCRIPTOR_HANDLE* gpu) {
        if (srv_free_count == 0) {
            *cpu = {};
            *gpu = {};
            return;
        }
        const std::uint32_t index = srv_free_list[--srv_free_count];
        *cpu = srv_heap->GetCPUDescriptorHandleForHeapStart();
        cpu->ptr += static_cast<SIZE_T>(index) * srv_stride;
        *gpu = srv_heap->GetGPUDescriptorHandleForHeapStart();
        gpu->ptr += static_cast<UINT64>(index) * srv_stride;
    }
    void release(D3D12_CPU_DESCRIPTOR_HANDLE cpu) {
        const SIZE_T start = srv_heap->GetCPUDescriptorHandleForHeapStart().ptr;
        srv_free_list[srv_free_count++] = static_cast<std::uint32_t>((cpu.ptr - start) / srv_stride);
    }
    static void srv_alloc(ImGui_ImplDX12_InitInfo* info, D3D12_CPU_DESCRIPTOR_HANDLE* cpu, D3D12_GPU_DESCRIPTOR_HANDLE* gpu) {
        static_cast<GuiGfx*>(info->UserData)->alloc(cpu, gpu);
    }
    static void srv_free(ImGui_ImplDX12_InitInfo* info, D3D12_CPU_DESCRIPTOR_HANDLE cpu, D3D12_GPU_DESCRIPTOR_HANDLE) {
        static_cast<GuiGfx*>(info->UserData)->release(cpu);
    }
};

void GuiGfxDelete::operator()(GuiGfx* g) const { delete g; }

Gui::~Gui() = default;

bool Gui::gfx_start(app::App&, const realtime::RendererInit& init) {
    static_assert(kImageSlots <= 16);
    gfx_.reset(new GuiGfx());
    GuiGfx& g = *gfx_;
    ID3D12Device* d3d = device_->d3d();
    D3D12_DESCRIPTOR_HEAP_DESC hd{};
    hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    hd.NumDescriptors = GuiGfx::kSrvCapacity;
    hd.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    if (FAILED(d3d->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&g.srv_heap)))) return false;
    g.srv_stride = d3d->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    for (std::uint32_t i = 0; i < GuiGfx::kSrvCapacity; ++i) g.srv_free_list[i] = GuiGfx::kSrvCapacity - 1 - i;
    g.srv_free_count = GuiGfx::kSrvCapacity;

    ImGui_ImplDX12_InitInfo info;
    info.Device = d3d;
    info.CommandQueue = device_->direct_queue();
    info.NumFramesInFlight = static_cast<int>(init.frames_in_flight);
    info.RTVFormat = init.back_buffer_format;
    info.DSVFormat = DXGI_FORMAT_UNKNOWN;
    info.UserData = &g;
    info.SrvDescriptorHeap = g.srv_heap.Get();
    info.SrvDescriptorAllocFn = &GuiGfx::srv_alloc;
    info.SrvDescriptorFreeFn = &GuiGfx::srv_free;
    if (!ImGui_ImplDX12_Init(&info)) return false;
    for (int i = 0; i < kImageSlots; ++i) g.alloc(&g.image_cpu[i], &g.image_gpu[i]);
    return true;
}

void Gui::gfx_stop() {
    ImGui_ImplDX12_Shutdown();
    gfx_.reset();
}

void Gui::gfx_new_frame(realtime::FrameContext&) { ImGui_ImplDX12_NewFrame(); }

void Gui::gfx_render(realtime::FrameContext& ctx) {
    ctx.cmd->OMSetRenderTargets(1, &ctx.rtv, FALSE, nullptr);
    ID3D12DescriptorHeap* heaps[] = {gfx_->srv_heap.Get()};
    ctx.cmd->SetDescriptorHeaps(1, heaps);
    ImGui_ImplDX12_RenderDrawData(ImGui::GetDrawData(), ctx.cmd);
}

void Gui::rebuild_font_texture() {
    ImGui_ImplDX12_InvalidateDeviceObjects();
    build_fonts();
    ImGui_ImplDX12_CreateDeviceObjects();
}

ImTextureID Gui::texture_id(app::App& app, const engine::Texture& t) {
    D3D12_CPU_DESCRIPTOR_HANDLE cpu{};
    D3D12_GPU_DESCRIPTOR_HANDLE gpu{};
    gfx_->alloc(&cpu, &gpu);
    if (!cpu.ptr) return ImTextureID{};
    device_->d3d()->CopyDescriptorsSimple(1, cpu, app.gpu().srv(t), D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    return static_cast<ImTextureID>(gpu.ptr);
}

ImTextureID Gui::image_for(app::App& app, realtime::FrameContext& ctx, const engine::Texture* t, int slot) {
    engine::Texture& tex = const_cast<engine::Texture&>(t && t->valid() ? *t : app.gpu().black());
    app.gpu().transition(ctx.cmd, tex, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    device_->d3d()->CopyDescriptorsSimple(1, gfx_->image_cpu[slot], app.gpu().srv(tex), D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    return static_cast<ImTextureID>(gfx_->image_gpu[slot].ptr);
}

bool Gui::upload_rgba(app::App& app, realtime::FrameContext& ctx, engine::Texture& dst, std::uint32_t x, std::uint32_t y,
                      std::uint32_t w, std::uint32_t h, const std::uint8_t* rgba) {
    // Uploads are rare (clips added, start-up images, a new track's cover), so a small upload buffer
    // per call is fine; it is released once the GPU has used it.
    const std::uint32_t pitch = (w * 4 + 255) & ~255u;
    D3D12_HEAP_PROPERTIES hp{.Type = D3D12_HEAP_TYPE_UPLOAD};
    D3D12_RESOURCE_DESC bd{};
    bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    bd.Width = static_cast<UINT64>(pitch) * h;
    bd.Height = bd.DepthOrArraySize = bd.MipLevels = 1;
    bd.SampleDesc.Count = 1;
    bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    rhi::ComPtr<ID3D12Resource> upload;
    if (FAILED(device_->d3d()->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr,
                                                       IID_PPV_ARGS(&upload))))
        return false;
    void* p = nullptr;
    upload->Map(0, nullptr, &p);
    for (std::uint32_t row = 0; row < h; ++row)
        std::memcpy(static_cast<std::uint8_t*>(p) + static_cast<std::size_t>(row) * pitch, rgba + static_cast<std::size_t>(row) * w * 4, w * 4);
    upload->Unmap(0, nullptr);
    app.gpu().transition(ctx.cmd, dst, D3D12_RESOURCE_STATE_COPY_DEST);
    D3D12_TEXTURE_COPY_LOCATION to{.pResource = dst.res.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
    to.SubresourceIndex = 0;
    D3D12_TEXTURE_COPY_LOCATION from{.pResource = upload.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
    from.PlacedFootprint.Offset = 0;
    from.PlacedFootprint.Footprint = {DXGI_FORMAT_R8G8B8A8_UNORM, w, h, 1, pitch};
    ctx.cmd->CopyTextureRegion(&to, x, y, 0, &from, nullptr);
    app.gpu().transition(ctx.cmd, dst, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    device_->defer_release(upload);
    return true;
}

} // namespace vjjjj::shell
