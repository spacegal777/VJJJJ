#include "vjjjj/engine/gpu_context.hpp"

#include "vjjjj/core/assert.hpp"
#include "vjjjj/core/log.hpp"
#include "vjjjj/rhi/barrier.hpp"

#include <cstring>

namespace vjjjj::engine {

D3D12_RESOURCE_STATES d3d12_state(Access a) {
    switch (a) {
    case Access::PixelRead: return D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    case Access::AnyRead: return D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE;
    case Access::NonPixelRead: return D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
    case Access::RenderTarget: return D3D12_RESOURCE_STATE_RENDER_TARGET;
    case Access::UnorderedAccess: return D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    case Access::CopyDest: return D3D12_RESOURCE_STATE_COPY_DEST;
    case Access::CopySource: return D3D12_RESOURCE_STATE_COPY_SOURCE;
    }
    return D3D12_RESOURCE_STATE_COMMON;
}

bool DescriptorPool::init(ID3D12Device* device, D3D12_DESCRIPTOR_HEAP_TYPE type, std::uint32_t capacity) {
    D3D12_DESCRIPTOR_HEAP_DESC d{};
    d.Type = type;
    d.NumDescriptors = capacity;
    if (FAILED(device->CreateDescriptorHeap(&d, IID_PPV_ARGS(&heap_)))) return false;
    stride_ = device->GetDescriptorHandleIncrementSize(type);
    free_.reserve(capacity);
    for (std::uint32_t i = capacity; i-- > 0;) free_.push_back(i);
    return true;
}

std::uint32_t DescriptorPool::alloc() {
    VJ_ASSERT(!free_.empty(), "descriptor pool exhausted");
    const std::uint32_t i = free_.back();
    free_.pop_back();
    return i;
}

void DescriptorPool::free(std::uint32_t index) {
    if (index != kInvalidDescriptor) free_.push_back(index);
}

D3D12_CPU_DESCRIPTOR_HANDLE DescriptorPool::cpu(std::uint32_t index) const {
    D3D12_CPU_DESCRIPTOR_HANDLE h = heap_->GetCPUDescriptorHandleForHeapStart();
    h.ptr += static_cast<SIZE_T>(index) * stride_;
    return h;
}

bool GpuContext::init(rhi::Device& device, std::uint32_t frames_in_flight, std::string& error) {
    device_ = &device;
    frames_ = frames_in_flight;
    ID3D12Device* d3d = device.d3d();

    // Root signature shared by every pass: b0 constants, t0..t7 table, two static samplers.
    D3D12_DESCRIPTOR_RANGE range{};
    range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    range.NumDescriptors = kTableSize;
    range.OffsetInDescriptorsFromTableStart = 0;
    D3D12_ROOT_PARAMETER params[2]{};
    params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    params[0].Descriptor.ShaderRegister = 0;
    params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    params[1].DescriptorTable.NumDescriptorRanges = 1;
    params[1].DescriptorTable.pDescriptorRanges = &range;
    params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    D3D12_STATIC_SAMPLER_DESC samplers[2]{};
    for (int i = 0; i < 2; ++i) {
        samplers[i].Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
        const auto mode = i == 0 ? D3D12_TEXTURE_ADDRESS_MODE_CLAMP : D3D12_TEXTURE_ADDRESS_MODE_WRAP;
        samplers[i].AddressU = samplers[i].AddressV = samplers[i].AddressW = mode;
        samplers[i].MaxLOD = D3D12_FLOAT32_MAX;
        samplers[i].ShaderRegister = static_cast<UINT>(i);
        samplers[i].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    }
    D3D12_ROOT_SIGNATURE_DESC rs{};
    rs.NumParameters = 2;
    rs.pParameters = params;
    rs.NumStaticSamplers = 2;
    rs.pStaticSamplers = samplers;
    rs.Flags = D3D12_ROOT_SIGNATURE_FLAG_DENY_VERTEX_SHADER_ROOT_ACCESS;
    ComPtr<ID3DBlob> blob, err;
    if (FAILED(D3D12SerializeRootSignature(&rs, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &err)) ||
        FAILED(d3d->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&root_sig_)))) {
        error = "root signature creation failed";
        return false;
    }

    // Extended root signature: same layout plus a UAV table, visible to every stage.
    {
        D3D12_DESCRIPTOR_RANGE uav_range{};
        uav_range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_UAV;
        uav_range.NumDescriptors = 1;
        D3D12_ROOT_PARAMETER ex[3]{};
        ex[0] = params[0];
        ex[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
        ex[1] = params[1];
        ex[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
        ex[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        ex[2].DescriptorTable.NumDescriptorRanges = 1;
        ex[2].DescriptorTable.pDescriptorRanges = &uav_range;
        ex[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
        D3D12_STATIC_SAMPLER_DESC ex_samplers[2] = {samplers[0], samplers[1]};
        for (auto& s : ex_samplers) s.ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
        D3D12_ROOT_SIGNATURE_DESC rsx{};
        rsx.NumParameters = 3;
        rsx.pParameters = ex;
        rsx.NumStaticSamplers = 2;
        rsx.pStaticSamplers = ex_samplers;
        ComPtr<ID3DBlob> bx, ex_err;
        if (FAILED(D3D12SerializeRootSignature(&rsx, D3D_ROOT_SIGNATURE_VERSION_1, &bx, &ex_err)) ||
            FAILED(d3d->CreateRootSignature(0, bx->GetBufferPointer(), bx->GetBufferSize(), IID_PPV_ARGS(&root_sig_ex_)))) {
            error = "extended root signature creation failed";
            return false;
        }
    }

    if (!srvs_.init(d3d, D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 4096) || !rtvs_.init(d3d, D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 2048) ||
        !dsvs_.init(d3d, D3D12_DESCRIPTOR_HEAP_TYPE_DSV, 256)) {
        error = "descriptor pool creation failed";
        return false;
    }
    D3D12_DESCRIPTOR_HEAP_DESC hd{};
    hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    hd.NumDescriptors = kGpuDescriptorsPerFrame * frames_;
    hd.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    if (FAILED(d3d->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&gpu_heap_)))) {
        error = "shader-visible heap creation failed";
        return false;
    }
    gpu_stride_ = d3d->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);

    D3D12_HEAP_PROPERTIES hp{.Type = D3D12_HEAP_TYPE_UPLOAD};
    D3D12_RESOURCE_DESC bd{};
    bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    bd.Width = static_cast<UINT64>(kUploadBytesPerFrame) * frames_;
    bd.Height = 1;
    bd.DepthOrArraySize = 1;
    bd.MipLevels = 1;
    bd.SampleDesc.Count = 1;
    bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    if (FAILED(d3d->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr,
                                            IID_PPV_ARGS(&upload_)))) {
        error = "upload ring creation failed";
        return false;
    }
    void* p = nullptr;
    upload_->Map(0, nullptr, &p);
    upload_ptr_ = static_cast<std::uint8_t*>(p);

    black_ = create_target(1, 1, kCanvasFormat, L"vjjjj.black");
    return black_.valid();
}

Texture GpuContext::create_target(std::uint32_t w, std::uint32_t h, DXGI_FORMAT fmt, const wchar_t* name) {
    const std::uint64_t done = device_->completed_value();
    for (auto it = pool_.begin(); it != pool_.end(); ++it) {
        if (it->texture.width == w && it->texture.height == h && it->texture.format == fmt && it->fence <= done) {
            Texture t = std::move(it->texture);
            pool_.erase(it);
            t.res->SetName(name);
            t.needs_clear = true; // contents are stale
            return t;
        }
    }
    Texture t;
    D3D12_HEAP_PROPERTIES hp{.Type = D3D12_HEAP_TYPE_DEFAULT};
    D3D12_RESOURCE_DESC td{};
    td.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    td.Width = w;
    td.Height = h;
    td.DepthOrArraySize = 1;
    td.MipLevels = 1;
    td.Format = fmt;
    td.SampleDesc.Count = 1;
    td.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    D3D12_CLEAR_VALUE cv{.Format = fmt};
    if (FAILED(device_->d3d()->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &td, D3D12_RESOURCE_STATE_RENDER_TARGET, &cv,
                                                       IID_PPV_ARGS(&t.res)))) {
        VJ_LOG_ERROR("render target {}x{} creation failed", w, h);
        return {};
    }
    t.res->SetName(name);
    t.state = D3D12_RESOURCE_STATE_RENDER_TARGET;
    t.width = w;
    t.height = h;
    t.format = fmt;
    t.srv = srvs_.alloc();
    t.rtv = rtvs_.alloc();
    device_->d3d()->CreateShaderResourceView(t.res.Get(), nullptr, srvs_.cpu(t.srv));
    device_->d3d()->CreateRenderTargetView(t.res.Get(), nullptr, rtvs_.cpu(t.rtv));
    t.needs_clear = true;
    return t;
}

Texture GpuContext::create_sampled(std::uint32_t w, std::uint32_t h, DXGI_FORMAT fmt, const wchar_t* name) {
    Texture t;
    D3D12_HEAP_PROPERTIES hp{.Type = D3D12_HEAP_TYPE_DEFAULT};
    D3D12_RESOURCE_DESC td{};
    td.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    td.Width = w;
    td.Height = h;
    td.DepthOrArraySize = 1;
    td.MipLevels = 1;
    td.Format = fmt;
    td.SampleDesc.Count = 1;
    if (FAILED(device_->d3d()->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &td, D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                                       IID_PPV_ARGS(&t.res)))) {
        VJ_LOG_ERROR("texture {}x{} creation failed", w, h);
        return {};
    }
    t.res->SetName(name);
    t.state = D3D12_RESOURCE_STATE_COPY_DEST;
    t.width = w;
    t.height = h;
    t.format = fmt;
    t.srv = srvs_.alloc();
    device_->d3d()->CreateShaderResourceView(t.res.Get(), nullptr, srvs_.cpu(t.srv));
    return t;
}

void GpuContext::destroy(Texture& t) {
    if (!t.valid()) return;
    if (t.rtv != kInvalidDescriptor && &t != &black_) {
        pool_.push_back({std::move(t), device_->next_signal_value()});
        t = {};
        if (pool_.size() > kMaxPooled) {
            release_now(pool_.front().texture); // oldest first
            pool_.erase(pool_.begin());
        }
        return;
    }
    release_now(t);
}

void GpuContext::release_now(Texture& t) {
    if (!t.valid()) return;
    device_->defer_release(t.res);
    // The descriptors only point at the resource; reuse is safe once no command list in flight
    // references them. They are copied into the shader-visible ring at record time, so recycling
    // the CPU slot immediately is fine.
    srvs_.free(t.srv);
    rtvs_.free(t.rtv);
    t = {};
}

bool GpuContext::ensure_target(Texture& t, std::uint32_t w, std::uint32_t h, DXGI_FORMAT fmt, const wchar_t* name) {
    if (t.valid() && t.width == w && t.height == h && t.format == fmt) return false;
    destroy(t);
    t = create_target(w, h, fmt, name);
    return true;
}

void GpuContext::transition(ID3D12GraphicsCommandList* cmd, Texture& t, D3D12_RESOURCE_STATES state) {
    if (t.state == state) return;
    rhi::transition(cmd, t.res.Get(), t.state, state);
    t.state = state;
}

void GpuContext::begin_frame(ID3D12GraphicsCommandList* cmd, std::uint32_t slot) {
    slot_ = slot;
    gpu_cursor_ = 0;
    upload_cursor_ = 0;
    passes_ = 0;
    if (black_.needs_clear) {
        const float zero[4] = {0, 0, 0, 0};
        transition(cmd, black_, D3D12_RESOURCE_STATE_RENDER_TARGET);
        cmd->ClearRenderTargetView(rtv(black_), zero, 0, nullptr);
        black_.needs_clear = false;
    }
    transition(cmd, black_, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
}

D3D12_GPU_VIRTUAL_ADDRESS GpuContext::upload_constants(const PassConstants& c) {
    constexpr std::uint32_t kSize = (sizeof(PassConstants) + 255) & ~255u;
    VJ_ASSERT(upload_cursor_ + kSize <= kUploadBytesPerFrame, "per-frame constant ring exhausted");
    const std::uint32_t offset = slot_ * kUploadBytesPerFrame + upload_cursor_;
    std::memcpy(upload_ptr_ + offset, &c, sizeof(c));
    upload_cursor_ += kSize;
    return upload_->GetGPUVirtualAddress() + offset;
}

StructuredBuffer GpuContext::create_structured(std::uint32_t count, std::uint32_t stride, const wchar_t* name) {
    StructuredBuffer b;
    D3D12_HEAP_PROPERTIES hp{.Type = D3D12_HEAP_TYPE_DEFAULT};
    D3D12_RESOURCE_DESC bd{};
    bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    bd.Width = static_cast<UINT64>(count) * stride;
    bd.Height = 1;
    bd.DepthOrArraySize = 1;
    bd.MipLevels = 1;
    bd.SampleDesc.Count = 1;
    bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    bd.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    if (FAILED(device_->d3d()->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_COMMON, nullptr,
                                                       IID_PPV_ARGS(&b.res)))) {
        VJ_LOG_ERROR("structured buffer ({} x {} bytes) creation failed", count, stride);
        return {};
    }
    b.res->SetName(name);
    b.count = count;
    b.stride = stride;
    b.state = D3D12_RESOURCE_STATE_COMMON;
    b.srv = srvs_.alloc();
    b.uav = srvs_.alloc();
    D3D12_SHADER_RESOURCE_VIEW_DESC sd{};
    sd.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
    sd.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    sd.Buffer.NumElements = count;
    sd.Buffer.StructureByteStride = stride;
    device_->d3d()->CreateShaderResourceView(b.res.Get(), &sd, srvs_.cpu(b.srv));
    D3D12_UNORDERED_ACCESS_VIEW_DESC ud{};
    ud.ViewDimension = D3D12_UAV_DIMENSION_BUFFER;
    ud.Buffer.NumElements = count;
    ud.Buffer.StructureByteStride = stride;
    device_->d3d()->CreateUnorderedAccessView(b.res.Get(), nullptr, &ud, srvs_.cpu(b.uav));
    return b;
}

void GpuContext::destroy(StructuredBuffer& b) {
    if (!b.valid()) return;
    device_->defer_release(b.res);
    srvs_.free(b.srv);
    srvs_.free(b.uav);
    b = {};
}

void GpuContext::transition(ID3D12GraphicsCommandList* cmd, StructuredBuffer& b, D3D12_RESOURCE_STATES state) {
    if (b.state == state) {
        if (state == D3D12_RESOURCE_STATE_UNORDERED_ACCESS) {
            D3D12_RESOURCE_BARRIER u{};
            u.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
            u.UAV.pResource = b.res.Get();
            cmd->ResourceBarrier(1, &u);
        }
        return;
    }
    rhi::transition(cmd, b.res.Get(), b.state, state);
    b.state = state;
}

DepthTarget GpuContext::create_depth(std::uint32_t w, std::uint32_t h) {
    DepthTarget d;
    D3D12_HEAP_PROPERTIES hp{.Type = D3D12_HEAP_TYPE_DEFAULT};
    D3D12_RESOURCE_DESC td{};
    td.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    td.Width = w;
    td.Height = h;
    td.DepthOrArraySize = 1;
    td.MipLevels = 1;
    td.Format = DXGI_FORMAT_D32_FLOAT;
    td.SampleDesc.Count = 1;
    td.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL | D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE;
    D3D12_CLEAR_VALUE cv{.Format = DXGI_FORMAT_D32_FLOAT};
    cv.DepthStencil.Depth = 1.0f;
    if (FAILED(device_->d3d()->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &td, D3D12_RESOURCE_STATE_DEPTH_WRITE, &cv,
                                                       IID_PPV_ARGS(&d.res)))) {
        VJ_LOG_ERROR("depth target {}x{} creation failed", w, h);
        return {};
    }
    d.res->SetName(L"vjjjj.depth");
    d.width = w;
    d.height = h;
    d.dsv = dsvs_.alloc();
    device_->d3d()->CreateDepthStencilView(d.res.Get(), nullptr, dsvs_.cpu(d.dsv));
    return d;
}

void GpuContext::destroy(DepthTarget& d) {
    if (!d.valid()) return;
    device_->defer_release(d.res);
    dsvs_.free(d.dsv);
    d = {};
}

D3D12_GPU_DESCRIPTOR_HANDLE GpuContext::copy_to_ring(const D3D12_CPU_DESCRIPTOR_HANDLE* handles, std::uint32_t n) {
    VJ_ASSERT(gpu_cursor_ + n <= kGpuDescriptorsPerFrame, "per-frame descriptor ring exhausted");
    const std::uint32_t base = slot_ * kGpuDescriptorsPerFrame + gpu_cursor_;
    D3D12_CPU_DESCRIPTOR_HANDLE dst = gpu_heap_->GetCPUDescriptorHandleForHeapStart();
    dst.ptr += static_cast<SIZE_T>(base) * gpu_stride_;
    for (std::uint32_t i = 0; i < n; ++i) {
        D3D12_CPU_DESCRIPTOR_HANDLE d = dst;
        d.ptr += static_cast<SIZE_T>(i) * gpu_stride_;
        device_->d3d()->CopyDescriptorsSimple(1, d, handles[i], D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    }
    gpu_cursor_ += n;
    D3D12_GPU_DESCRIPTOR_HANDLE g = gpu_heap_->GetGPUDescriptorHandleForHeapStart();
    g.ptr += static_cast<UINT64>(base) * gpu_stride_;
    return g;
}

D3D12_GPU_DESCRIPTOR_HANDLE GpuContext::bind_srvs_ex(const std::array<const Texture*, kTableSize>& textures, const StructuredBuffer* t6) {
    D3D12_CPU_DESCRIPTOR_HANDLE h[kTableSize];
    for (std::uint32_t i = 0; i < kTableSize; ++i) {
        const Texture* t = textures[i] && textures[i]->valid() ? textures[i] : &black_;
        h[i] = srvs_.cpu(t->srv);
    }
    if (t6 && t6->valid()) h[6] = srvs_.cpu(t6->srv);
    return copy_to_ring(h, kTableSize);
}

D3D12_GPU_DESCRIPTOR_HANDLE GpuContext::bind_uav(const StructuredBuffer& b) {
    const D3D12_CPU_DESCRIPTOR_HANDLE h = srvs_.cpu(b.uav);
    return copy_to_ring(&h, 1);
}

D3D12_GPU_DESCRIPTOR_HANDLE GpuContext::bind_table(const std::array<const Texture*, kTableSize>& srvs) {
    VJ_ASSERT(gpu_cursor_ + kTableSize <= kGpuDescriptorsPerFrame, "per-frame descriptor ring exhausted");
    const std::uint32_t base = slot_ * kGpuDescriptorsPerFrame + gpu_cursor_;
    D3D12_CPU_DESCRIPTOR_HANDLE dst = gpu_heap_->GetCPUDescriptorHandleForHeapStart();
    dst.ptr += static_cast<SIZE_T>(base) * gpu_stride_;
    for (std::uint32_t i = 0; i < kTableSize; ++i) {
        const Texture* t = srvs[i] && srvs[i]->valid() ? srvs[i] : &black_;
        D3D12_CPU_DESCRIPTOR_HANDLE d = dst;
        d.ptr += static_cast<SIZE_T>(i) * gpu_stride_;
        device_->d3d()->CopyDescriptorsSimple(1, d, srvs_.cpu(t->srv), D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    }
    gpu_cursor_ += kTableSize;
    D3D12_GPU_DESCRIPTOR_HANDLE g = gpu_heap_->GetGPUDescriptorHandleForHeapStart();
    g.ptr += static_cast<UINT64>(base) * gpu_stride_;
    return g;
}

void GpuContext::draw_fullscreen(ID3D12GraphicsCommandList* cmd, ID3D12PipelineState* pso, D3D12_CPU_DESCRIPTOR_HANDLE target,
                                 std::uint32_t w, std::uint32_t h, D3D12_GPU_VIRTUAL_ADDRESS cb, D3D12_GPU_DESCRIPTOR_HANDLE table) {
    draw_fullscreen_rect(cmd, pso, target, 0, 0, w, h, cb, table);
}

void GpuContext::draw_fullscreen_rect(ID3D12GraphicsCommandList* cmd, ID3D12PipelineState* pso, D3D12_CPU_DESCRIPTOR_HANDLE target,
                                      std::uint32_t x, std::uint32_t y, std::uint32_t w, std::uint32_t h,
                                      D3D12_GPU_VIRTUAL_ADDRESS cb, D3D12_GPU_DESCRIPTOR_HANDLE table) {
    ID3D12DescriptorHeap* heaps[] = {gpu_heap_.Get()};
    cmd->SetDescriptorHeaps(1, heaps);
    cmd->SetGraphicsRootSignature(root_sig_.Get());
    cmd->SetPipelineState(pso);
    cmd->SetGraphicsRootConstantBufferView(0, cb);
    cmd->SetGraphicsRootDescriptorTable(1, table);
    cmd->OMSetRenderTargets(1, &target, FALSE, nullptr);
    const D3D12_VIEWPORT vp{static_cast<float>(x), static_cast<float>(y), static_cast<float>(w), static_cast<float>(h), 0, 1};
    const D3D12_RECT sc{static_cast<LONG>(x), static_cast<LONG>(y), static_cast<LONG>(x + w), static_cast<LONG>(y + h)};
    cmd->RSSetViewports(1, &vp);
    cmd->RSSetScissorRects(1, &sc);
    cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    cmd->DrawInstanced(3, 1, 0, 0);
    ++passes_;
}

// --- backend-neutral API ---

void GpuContext::clear(ID3D12GraphicsCommandList* cmd, Texture& t, const float rgba[4]) {
    cmd->ClearRenderTargetView(rtv(t), rgba, 0, nullptr);
}

void GpuContext::clear_depth(ID3D12GraphicsCommandList* cmd, DepthTarget& d) {
    cmd->ClearDepthStencilView(dsv(d), D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 0, nullptr);
}

void GpuContext::draw_fullscreen(ID3D12GraphicsCommandList* cmd, const Pipeline& pso, Texture& target, const PassConstants& c,
                                 const TextureTable& table) {
    draw_fullscreen_rect(cmd, pso.Get(), rtv(target), 0, 0, target.width, target.height, upload_constants(c), bind_table(table));
}

void GpuContext::draw_fullscreen_rect(ID3D12GraphicsCommandList* cmd, const Pipeline& pso, Texture& target, std::uint32_t x,
                                      std::uint32_t y, std::uint32_t w, std::uint32_t h, const PassConstants& c,
                                      const TextureTable& table) {
    draw_fullscreen_rect(cmd, pso.Get(), rtv(target), x, y, w, h, upload_constants(c), bind_table(table));
}

void GpuContext::draw_instanced(ID3D12GraphicsCommandList* cmd, const Pipeline& pso, Texture& target, DepthTarget* depth,
                                const PassConstants& c, const TextureTable& table, const StructuredBuffer* t6, std::uint32_t vertices,
                                std::uint32_t instances) {
    const D3D12_GPU_VIRTUAL_ADDRESS cb = upload_constants(c);
    const D3D12_GPU_DESCRIPTOR_HANDLE srvs = bind_srvs_ex(table, t6);
    ID3D12DescriptorHeap* heaps[] = {gpu_heap_.Get()};
    cmd->SetDescriptorHeaps(1, heaps);
    cmd->SetGraphicsRootSignature(root_sig_ex_.Get());
    cmd->SetPipelineState(pso.Get());
    cmd->SetGraphicsRootConstantBufferView(0, cb);
    cmd->SetGraphicsRootDescriptorTable(1, srvs);
    const D3D12_CPU_DESCRIPTOR_HANDLE rt = rtv(target);
    if (depth) {
        const D3D12_CPU_DESCRIPTOR_HANDLE ds = dsv(*depth);
        cmd->OMSetRenderTargets(1, &rt, FALSE, &ds);
    } else {
        cmd->OMSetRenderTargets(1, &rt, FALSE, nullptr);
    }
    const D3D12_VIEWPORT vp{0, 0, static_cast<float>(target.width), static_cast<float>(target.height), 0, 1};
    const D3D12_RECT sc{0, 0, static_cast<LONG>(target.width), static_cast<LONG>(target.height)};
    cmd->RSSetViewports(1, &vp);
    cmd->RSSetScissorRects(1, &sc);
    cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    cmd->DrawInstanced(vertices, instances, 0, 0);
    ++passes_;
}

void GpuContext::dispatch(ID3D12GraphicsCommandList* cmd, const Pipeline& pso, const PassConstants& c, const TextureTable& table,
                          StructuredBuffer& uav, std::uint32_t groups_x, std::uint32_t groups_y) {
    const D3D12_GPU_VIRTUAL_ADDRESS cb = upload_constants(c);
    const D3D12_GPU_DESCRIPTOR_HANDLE srvs = bind_srvs_ex(table);
    const D3D12_GPU_DESCRIPTOR_HANDLE uavs = bind_uav(uav);
    ID3D12DescriptorHeap* heaps[] = {gpu_heap_.Get()};
    cmd->SetDescriptorHeaps(1, heaps);
    cmd->SetComputeRootSignature(root_sig_ex_.Get());
    cmd->SetPipelineState(pso.Get());
    cmd->SetComputeRootConstantBufferView(0, cb);
    cmd->SetComputeRootDescriptorTable(1, srvs);
    cmd->SetComputeRootDescriptorTable(2, uavs);
    cmd->Dispatch(groups_x, groups_y, 1);
}

namespace {

ComPtr<ID3D12Resource> create_buffer(ID3D12Device* d3d, D3D12_HEAP_TYPE heap, UINT64 bytes, D3D12_RESOURCE_STATES state) {
    D3D12_HEAP_PROPERTIES hp{.Type = heap};
    D3D12_RESOURCE_DESC bd{};
    bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    bd.Width = bytes;
    bd.Height = 1;
    bd.DepthOrArraySize = 1;
    bd.MipLevels = 1;
    bd.SampleDesc.Count = 1;
    bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    ComPtr<ID3D12Resource> r;
    if (FAILED(d3d->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &bd, state, nullptr, IID_PPV_ARGS(&r)))) return nullptr;
    return r;
}

std::uint32_t row_pitch(std::uint32_t w) {
    return (w * 4 + 255) & ~255u; // every VJJJJ upload/readback format has 4 bytes per pixel
}

} // namespace

UploadBuffer GpuContext::create_upload(std::uint32_t w, std::uint32_t h, TextureFormat fmt, const wchar_t* name) {
    UploadBuffer b;
    b.pitch = row_pitch(w);
    b.res = create_buffer(device_->d3d(), D3D12_HEAP_TYPE_UPLOAD, static_cast<UINT64>(b.pitch) * h, D3D12_RESOURCE_STATE_GENERIC_READ);
    if (!b.res) {
        VJ_LOG_ERROR("upload buffer {}x{} creation failed", w, h);
        return {};
    }
    b.res->SetName(name);
    void* p = nullptr;
    b.res->Map(0, nullptr, &p);
    b.data = static_cast<std::uint8_t*>(p);
    b.width = w;
    b.height = h;
    b.format = fmt;
    return b;
}

void GpuContext::destroy(UploadBuffer& b) {
    if (!b.valid()) return;
    device_->defer_release(b.res);
    b = {};
}

void GpuContext::copy_to_texture(ID3D12GraphicsCommandList* cmd, const UploadBuffer& src, Texture& t) {
    D3D12_TEXTURE_COPY_LOCATION dst{.pResource = t.res.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
    dst.SubresourceIndex = 0;
    D3D12_TEXTURE_COPY_LOCATION from{.pResource = src.res.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
    from.PlacedFootprint.Offset = 0;
    from.PlacedFootprint.Footprint = {src.format, src.width, src.height, 1, src.pitch};
    cmd->CopyTextureRegion(&dst, 0, 0, 0, &from, nullptr);
}

ReadbackBuffer GpuContext::create_readback(std::uint32_t w, std::uint32_t h, TextureFormat fmt, const wchar_t* name) {
    ReadbackBuffer b;
    const std::uint32_t bytes_per_pixel = fmt == DXGI_FORMAT_R16G16B16A16_FLOAT ? 8 : 4;
    b.pitch = (w * bytes_per_pixel + 255) & ~255u;
    b.res = create_buffer(device_->d3d(), D3D12_HEAP_TYPE_READBACK, static_cast<UINT64>(b.pitch) * h, D3D12_RESOURCE_STATE_COPY_DEST);
    if (!b.res) {
        VJ_LOG_ERROR("readback buffer {}x{} creation failed", w, h);
        return {};
    }
    b.res->SetName(name);
    b.width = w;
    b.height = h;
    b.format = fmt;
    return b;
}

void GpuContext::destroy(ReadbackBuffer& b) {
    if (!b.valid()) return;
    device_->defer_release(b.res);
    b = {};
}

void GpuContext::copy_to_readback(ID3D12GraphicsCommandList* cmd, Texture& t, ReadbackBuffer& dst) {
    D3D12_TEXTURE_COPY_LOCATION to{.pResource = dst.res.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
    to.PlacedFootprint.Offset = 0;
    to.PlacedFootprint.Footprint = {dst.format, dst.width, dst.height, 1, dst.pitch};
    D3D12_TEXTURE_COPY_LOCATION src{.pResource = t.res.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
    src.SubresourceIndex = 0;
    cmd->CopyTextureRegion(&to, 0, 0, 0, &src, nullptr);
}

const std::uint8_t* GpuContext::map(ReadbackBuffer& b) {
    void* p = nullptr;
    const D3D12_RANGE whole{0, static_cast<SIZE_T>(b.pitch) * b.height};
    if (FAILED(b.res->Map(0, &whole, &p))) return nullptr;
    return static_cast<const std::uint8_t*>(p);
}

void GpuContext::unmap(ReadbackBuffer& b) {
    const D3D12_RANGE none{0, 0};
    b.res->Unmap(0, &none);
}

} // namespace vjjjj::engine
