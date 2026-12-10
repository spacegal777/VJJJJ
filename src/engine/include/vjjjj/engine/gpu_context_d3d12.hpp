#pragma once
// Direct3D 12 GpuContext. Include "vjjjj/engine/gpu_context.hpp", not this file.

#include "vjjjj/rhi/device.hpp"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace vjjjj::engine {

using rhi::ComPtr;

// Backend-neutral names (gpu_context.hpp).
using CommandList = ID3D12GraphicsCommandList;
using TextureFormat = DXGI_FORMAT;
using Pipeline = ComPtr<ID3D12PipelineState>;
inline constexpr TextureFormat kCanvasFormat = DXGI_FORMAT_R16G16B16A16_FLOAT; // VJJJJ internal format
inline constexpr TextureFormat kRgba8Format = DXGI_FORMAT_R8G8B8A8_UNORM;
inline constexpr TextureFormat kBgra8Format = DXGI_FORMAT_B8G8R8A8_UNORM;

// What a resource is used for next. D3D12 turns it into a resource-state transition.
enum class Access : std::uint8_t {
    PixelRead,       // sampled by pixel shaders
    AnyRead,         // sampled by any stage (compute and pixel)
    NonPixelRead,    // read by vertex / compute shaders (structured buffers)
    RenderTarget,
    UnorderedAccess, // compute writes (a repeated use inserts a UAV barrier)
    CopyDest,
    CopySource,
};
[[nodiscard]] D3D12_RESOURCE_STATES d3d12_state(Access a);
inline constexpr std::uint32_t kInvalidDescriptor = ~0u;
inline constexpr std::uint32_t kTableSize = 8; // t0..t7 per pass

// CPU-only descriptor heap with a free list (SRVs or RTVs of persistent textures).
class DescriptorPool {
public:
    bool init(ID3D12Device* device, D3D12_DESCRIPTOR_HEAP_TYPE type, std::uint32_t capacity);
    std::uint32_t alloc();
    void free(std::uint32_t index);
    [[nodiscard]] D3D12_CPU_DESCRIPTOR_HANDLE cpu(std::uint32_t index) const;

private:
    ComPtr<ID3D12DescriptorHeap> heap_;
    std::uint32_t stride_ = 0;
    std::vector<std::uint32_t> free_;
};

struct Texture {
    ComPtr<ID3D12Resource> res;
    D3D12_RESOURCE_STATES state = D3D12_RESOURCE_STATE_COMMON;
    std::uint32_t srv = kInvalidDescriptor;
    std::uint32_t rtv = kInvalidDescriptor;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
    bool needs_clear = false;
    [[nodiscard]] bool valid() const { return res != nullptr; }
};

// GPU buffer of fixed-size elements with an SRV (t) and a UAV (u) in the CPU pools.
struct StructuredBuffer {
    ComPtr<ID3D12Resource> res;
    D3D12_RESOURCE_STATES state = D3D12_RESOURCE_STATE_COMMON;
    std::uint32_t srv = kInvalidDescriptor;
    std::uint32_t uav = kInvalidDescriptor;
    std::uint32_t count = 0;
    std::uint32_t stride = 0;
    [[nodiscard]] bool valid() const { return res != nullptr; }
};

struct DepthTarget {
    ComPtr<ID3D12Resource> res;
    std::uint32_t dsv = kInvalidDescriptor;
    std::uint32_t width = 0, height = 0;
    [[nodiscard]] bool valid() const { return res != nullptr; }
};

// CPU-written buffer that a texture is copied from (video frames, text). Rows are `pitch` bytes
// apart (256-aligned); the producer writes into `data` while the GPU does not use the buffer.
struct UploadBuffer {
    ComPtr<ID3D12Resource> res;
    std::uint8_t* data = nullptr;
    std::uint32_t pitch = 0;
    std::uint32_t width = 0, height = 0;
    TextureFormat format = DXGI_FORMAT_UNKNOWN;
    [[nodiscard]] bool valid() const { return res != nullptr; }
};

// GPU-written buffer that a texture is copied into, read by the CPU once the fence of the frame
// that copied it has completed. Rows are `pitch` bytes apart.
struct ReadbackBuffer {
    ComPtr<ID3D12Resource> res;
    std::uint32_t pitch = 0;
    std::uint32_t width = 0, height = 0;
    TextureFormat format = DXGI_FORMAT_UNKNOWN;
    [[nodiscard]] bool valid() const { return res != nullptr; }
};

// Per-frame constant data for every pass (matches the VJFrame cbuffer in the shader prelude).
struct PassConstants {
    float res[4];
    float time[4];
    float audio[4];
    float misc[4];
    float params[32 * 4];
};

using TextureTable = std::array<const Texture*, kTableSize>;

// Render-thread GPU state shared by all passes: root signature, descriptor pools, per-frame
// upload and shader-visible descriptor rings (REALTIME_ENGINE.md §4).
class GpuContext {
public:
    bool init(rhi::Device& device, std::uint32_t frames_in_flight, std::string& error);

    [[nodiscard]] rhi::Device& device() const { return *device_; }
    [[nodiscard]] ID3D12RootSignature* root_signature() const { return root_sig_.Get(); }
    // Root signature for compute, particle and mesh pipelines: b0 (all stages), t0..t7 table,
    // u0 table, two static samplers.
    [[nodiscard]] ID3D12RootSignature* root_signature_ex() const { return root_sig_ex_.Get(); }

    StructuredBuffer create_structured(std::uint32_t count, std::uint32_t stride, const wchar_t* name);
    void destroy(StructuredBuffer& b);
    void transition(ID3D12GraphicsCommandList* cmd, StructuredBuffer& b, D3D12_RESOURCE_STATES state);
    DepthTarget create_depth(std::uint32_t w, std::uint32_t h);
    void destroy(DepthTarget& d);
    [[nodiscard]] D3D12_CPU_DESCRIPTOR_HANDLE dsv(const DepthTarget& d) const { return dsvs_.cpu(d.dsv); }
    // Copies arbitrary SRV/UAV CPU descriptors into the shader-visible ring (invalid entries
    // become the black texture SRV). Returns the GPU handle of the first one.
    [[nodiscard]] D3D12_GPU_DESCRIPTOR_HANDLE bind_srvs_ex(const std::array<const Texture*, kTableSize>& textures,
                                                           const StructuredBuffer* t6 = nullptr);
    [[nodiscard]] D3D12_GPU_DESCRIPTOR_HANDLE bind_uav(const StructuredBuffer& b);

    Texture create_target(std::uint32_t w, std::uint32_t h, DXGI_FORMAT fmt, const wchar_t* name);
    Texture create_sampled(std::uint32_t w, std::uint32_t h, DXGI_FORMAT fmt, const wchar_t* name);
    // Render targets go back to a pool (reused once the GPU is done with them) so structural edits
    // during a show do not allocate GPU memory on the render thread; other textures are released.
    void destroy(Texture& t);
    [[nodiscard]] std::size_t pooled_targets() const { return pool_.size(); }
    // (Re)creates `t` as a render target if its size/format differs. Returns true if recreated.
    bool ensure_target(Texture& t, std::uint32_t w, std::uint32_t h, DXGI_FORMAT fmt, const wchar_t* name);

    void transition(ID3D12GraphicsCommandList* cmd, Texture& t, D3D12_RESOURCE_STATES state);
    [[nodiscard]] D3D12_CPU_DESCRIPTOR_HANDLE rtv(const Texture& t) const { return rtvs_.cpu(t.rtv); }
    [[nodiscard]] D3D12_CPU_DESCRIPTOR_HANDLE srv(const Texture& t) const { return srvs_.cpu(t.srv); }
    [[nodiscard]] Texture& black() { return black_; }

    // --- per frame ---
    void begin_frame(ID3D12GraphicsCommandList* cmd, std::uint32_t slot);
    [[nodiscard]] D3D12_GPU_VIRTUAL_ADDRESS upload_constants(const PassConstants& c);
    // Copies up to kTableSize SRVs (null -> black) into the shader-visible ring.
    [[nodiscard]] D3D12_GPU_DESCRIPTOR_HANDLE bind_table(const std::array<const Texture*, kTableSize>& srvs);
    [[nodiscard]] ID3D12DescriptorHeap* shader_heap() const { return gpu_heap_.Get(); }

    // Draws one full-screen triangle into `target` (which must be in RENDER_TARGET state).
    void draw_fullscreen(ID3D12GraphicsCommandList* cmd, ID3D12PipelineState* pso, D3D12_CPU_DESCRIPTOR_HANDLE target,
                         std::uint32_t w, std::uint32_t h, D3D12_GPU_VIRTUAL_ADDRESS cb, D3D12_GPU_DESCRIPTOR_HANDLE table);
    // Same, into the rectangle (x, y, w, h) of the target (history atlas tiles).
    void draw_fullscreen_rect(ID3D12GraphicsCommandList* cmd, ID3D12PipelineState* pso, D3D12_CPU_DESCRIPTOR_HANDLE target,
                              std::uint32_t x, std::uint32_t y, std::uint32_t w, std::uint32_t h, D3D12_GPU_VIRTUAL_ADDRESS cb,
                              D3D12_GPU_DESCRIPTOR_HANDLE table);

[[nodiscard]] std::uint32_t passes_this_frame() const { return passes_; }

// --- backend-neutral API (gpu_context.hpp) ---
void use(CommandList* cmd, Texture& t, Access a) { transition(cmd, t, d3d12_state(a)); }
void use(CommandList* cmd, StructuredBuffer& b, Access a) { transition(cmd, b, d3d12_state(a)); }
// Clears a render target (use it as Access::RenderTarget first).
void clear(CommandList* cmd, Texture& t, const float rgba[4]);
void clear_depth(CommandList* cmd, DepthTarget& d);
// Full-screen triangle with a "pixel" pipeline (null table entries sample black).
void draw_fullscreen(CommandList* cmd, const Pipeline& pso, Texture& target, const PassConstants& c, const TextureTable& table);
void draw_fullscreen_rect(CommandList* cmd, const Pipeline& pso, Texture& target, std::uint32_t x, std::uint32_t y, std::uint32_t w,
                          std::uint32_t h, const PassConstants& c, const TextureTable& table);
// Instanced triangles with a vertex+pixel pipeline (particles, mesh, compute2d display) into
// the whole target, with an optional depth target and t6 structured buffer.
void draw_instanced(CommandList* cmd, const Pipeline& pso, Texture& target, DepthTarget* depth, const PassConstants& c,
                    const TextureTable& table, const StructuredBuffer* t6, std::uint32_t vertices, std::uint32_t instances);
// Compute dispatch writing u0 = `uav`.
void dispatch(CommandList* cmd, const Pipeline& pso, const PassConstants& c, const TextureTable& table, StructuredBuffer& uav,
              std::uint32_t groups_x, std::uint32_t groups_y);
UploadBuffer create_upload(std::uint32_t w, std::uint32_t h, TextureFormat fmt, const wchar_t* name);
void destroy(UploadBuffer& b);
// Copies the whole upload buffer into `t` (same size and format; use t as Access::CopyDest).
void copy_to_texture(CommandList* cmd, const UploadBuffer& src, Texture& t);
ReadbackBuffer create_readback(std::uint32_t w, std::uint32_t h, TextureFormat fmt, const wchar_t* name);
void destroy(ReadbackBuffer& b);
// Copies `t` (use it as Access::CopySource) into the readback buffer.
void copy_to_readback(CommandList* cmd, Texture& t, ReadbackBuffer& dst);
// CPU view of a readback buffer, valid until unmap(); only after the copy has completed.
[[nodiscard]] const std::uint8_t* map(ReadbackBuffer& b);
void unmap(ReadbackBuffer& b);

private:
    static constexpr std::uint32_t kGpuDescriptorsPerFrame = 8192;
    static constexpr std::uint32_t kUploadBytesPerFrame = 2 * 1024 * 1024;

    rhi::Device* device_ = nullptr;
    std::uint32_t frames_ = 0;
    ComPtr<ID3D12RootSignature> root_sig_;
    ComPtr<ID3D12RootSignature> root_sig_ex_;
    DescriptorPool srvs_;
    DescriptorPool rtvs_;
    DescriptorPool dsvs_;
    D3D12_GPU_DESCRIPTOR_HANDLE copy_to_ring(const D3D12_CPU_DESCRIPTOR_HANDLE* handles, std::uint32_t n);
    ComPtr<ID3D12DescriptorHeap> gpu_heap_;
    std::uint32_t gpu_stride_ = 0;
    ComPtr<ID3D12Resource> upload_;
    std::uint8_t* upload_ptr_ = nullptr;
    std::uint32_t slot_ = 0;
    std::uint32_t gpu_cursor_ = 0;
    std::uint32_t upload_cursor_ = 0;
    std::uint32_t passes_ = 0;
    Texture black_;

    struct Pooled {
        Texture texture;
        std::uint64_t fence = 0; // reusable once the GPU has completed this value
    };
    static constexpr std::size_t kMaxPooled = 48;
    std::vector<Pooled> pool_;
    void release_now(Texture& t);
};

} // namespace vjjjj::engine
