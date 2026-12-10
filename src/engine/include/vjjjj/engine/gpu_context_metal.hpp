#pragma once
// Metal GpuContext. Include "vjjjj/engine/gpu_context.hpp", not this file.
//
// Metal tracks hazards between encoders itself, so Access is only a hint and use() does nothing.
// Every pass gets its own encoder; the binding table is fixed (shader_cross.hpp): constants in
// buffer 0, t6 structured buffer in buffer 1, u0 in buffer 2, tn in texture n, sn in sampler n.

#include "vjjjj/rhi/device.hpp"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace vjjjj::engine {

// Values are the MTLPixelFormat numbers (checked in gpu_context_metal.mm).
enum class TextureFormat : std::uint32_t {
    Unknown = 0,
    Rgba8 = 70,        // MTLPixelFormatRGBA8Unorm
    Bgra8 = 80,        // MTLPixelFormatBGRA8Unorm
    Rgba16Float = 115, // MTLPixelFormatRGBA16Float
    Depth32Float = 252 // MTLPixelFormatDepth32Float
};
inline constexpr TextureFormat kCanvasFormat = TextureFormat::Rgba16Float; // VJJJJ internal format
inline constexpr TextureFormat kRgba8Format = TextureFormat::Rgba8;
inline constexpr TextureFormat kBgra8Format = TextureFormat::Bgra8;

enum class Access : std::uint8_t { PixelRead, AnyRead, NonPixelRead, RenderTarget, UnorderedAccess, CopyDest, CopySource };
inline constexpr std::uint32_t kTableSize = 8; // t0..t7 per pass

using CommandList = rhi::CommandList;

// A render pipeline (id<MTLRenderPipelineState>, with a depth state for mesh pipelines) or a
// compute pipeline (id<MTLComputePipelineState> and its threadgroup size).
struct Pipeline {
    rhi::ObjRef state;
    rhi::ObjRef depth; // id<MTLDepthStencilState>, mesh only
    rhi::ObjRef state_bgra; // RGBA8 pixel pipelines: the same shader for BGRA8 targets (window drawables)
    std::uint32_t threads[3] = {1, 1, 1};
    explicit operator bool() const { return static_cast<bool>(state); }
    friend bool operator==(const Pipeline& p, std::nullptr_t) { return !p.state; }
};

struct Texture {
    rhi::ObjRef res; // id<MTLTexture>
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    TextureFormat format = TextureFormat::Unknown;
    bool render_target = false;
    bool needs_clear = false;
    [[nodiscard]] bool valid() const { return static_cast<bool>(res); }
};

// GPU buffer of fixed-size elements, read as t6 and written as u0 (shared storage, zero-filled).
struct StructuredBuffer {
    rhi::ObjRef res; // id<MTLBuffer>
    std::uint32_t count = 0;
    std::uint32_t stride = 0;
    [[nodiscard]] bool valid() const { return static_cast<bool>(res); }
};

struct DepthTarget {
    rhi::ObjRef res; // id<MTLTexture>, Depth32Float
    std::uint32_t width = 0, height = 0;
    [[nodiscard]] bool valid() const { return static_cast<bool>(res); }
};

// CPU-written buffer that a texture is copied from (video frames, text). Rows are `pitch` bytes
// apart (256-aligned); the producer writes into `data` while the GPU does not use the buffer.
struct UploadBuffer {
    rhi::ObjRef res; // id<MTLBuffer>, shared storage
    std::uint8_t* data = nullptr;
    std::uint32_t pitch = 0;
    std::uint32_t width = 0, height = 0;
    TextureFormat format = TextureFormat::Unknown;
    [[nodiscard]] bool valid() const { return static_cast<bool>(res); }
};

// GPU-written buffer that a texture is copied into, read by the CPU once the fence of the frame
// that copied it has completed. Rows are `pitch` bytes apart.
struct ReadbackBuffer {
    rhi::ObjRef res; // id<MTLBuffer>, shared storage
    std::uint32_t pitch = 0;
    std::uint32_t width = 0, height = 0;
    TextureFormat format = TextureFormat::Unknown;
    [[nodiscard]] bool valid() const { return static_cast<bool>(res); }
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

class GpuContext {
public:
    bool init(rhi::Device& device, std::uint32_t frames_in_flight, std::string& error);

    [[nodiscard]] rhi::Device& device() const { return *device_; }

    StructuredBuffer create_structured(std::uint32_t count, std::uint32_t stride, const wchar_t* name);
    void destroy(StructuredBuffer& b);
    DepthTarget create_depth(std::uint32_t w, std::uint32_t h);
    void destroy(DepthTarget& d);

    Texture create_target(std::uint32_t w, std::uint32_t h, TextureFormat fmt, const wchar_t* name);
    Texture create_sampled(std::uint32_t w, std::uint32_t h, TextureFormat fmt, const wchar_t* name);
    // Render targets go back to a pool (reused once the GPU is done with them) so structural edits
    // during a show do not allocate GPU memory on the render thread; other textures are released.
    void destroy(Texture& t);
    [[nodiscard]] std::size_t pooled_targets() const { return pool_.size(); }
    // (Re)creates `t` as a render target if its size/format differs. Returns true if recreated.
    bool ensure_target(Texture& t, std::uint32_t w, std::uint32_t h, TextureFormat fmt, const wchar_t* name);
    [[nodiscard]] Texture& black() { return black_; }

    // --- per frame ---
    void begin_frame(CommandList* cmd, std::uint32_t slot);
    [[nodiscard]] std::uint32_t passes_this_frame() const { return passes_; }

    // --- backend-neutral API (gpu_context.hpp) ---
    void use(CommandList*, Texture&, Access) {}
    void use(CommandList*, StructuredBuffer&, Access) {}
    void clear(CommandList* cmd, Texture& t, const float rgba[4]);
    void clear_depth(CommandList* cmd, DepthTarget& d);
    void draw_fullscreen(CommandList* cmd, const Pipeline& pso, Texture& target, const PassConstants& c, const TextureTable& table);
    void draw_fullscreen_rect(CommandList* cmd, const Pipeline& pso, Texture& target, std::uint32_t x, std::uint32_t y, std::uint32_t w,
                              std::uint32_t h, const PassConstants& c, const TextureTable& table);
    void draw_instanced(CommandList* cmd, const Pipeline& pso, Texture& target, DepthTarget* depth, const PassConstants& c,
                        const TextureTable& table, const StructuredBuffer* t6, std::uint32_t vertices, std::uint32_t instances);
    void dispatch(CommandList* cmd, const Pipeline& pso, const PassConstants& c, const TextureTable& table, StructuredBuffer& uav,
                  std::uint32_t groups_x, std::uint32_t groups_y);
    UploadBuffer create_upload(std::uint32_t w, std::uint32_t h, TextureFormat fmt, const wchar_t* name);
    void destroy(UploadBuffer& b);
    void copy_to_texture(CommandList* cmd, const UploadBuffer& src, Texture& t);
    ReadbackBuffer create_readback(std::uint32_t w, std::uint32_t h, TextureFormat fmt, const wchar_t* name);
    void destroy(ReadbackBuffer& b);
    void copy_to_readback(CommandList* cmd, Texture& t, ReadbackBuffer& dst);
    [[nodiscard]] const std::uint8_t* map(ReadbackBuffer& b);
    void unmap(ReadbackBuffer&) {}

private:
    rhi::Device* device_ = nullptr;
    rhi::ObjRef samplers_[2]; // s0 linear clamp, s1 linear wrap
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
