// Metal GpuContext: textures, buffers, and one encoder per pass with the fixed binding table
// (shader_cross.hpp).
#include "vjjjj/engine/gpu_context.hpp"

#include "vjjjj/core/assert.hpp"
#include "vjjjj/core/log.hpp"

#import <Metal/Metal.h>

#include <cstring>
#include <string>

namespace vjjjj::engine {

static_assert(static_cast<std::uint32_t>(TextureFormat::Rgba8) == MTLPixelFormatRGBA8Unorm);
static_assert(static_cast<std::uint32_t>(TextureFormat::Bgra8) == MTLPixelFormatBGRA8Unorm);
static_assert(static_cast<std::uint32_t>(TextureFormat::Rgba16Float) == MTLPixelFormatRGBA16Float);
static_assert(static_cast<std::uint32_t>(TextureFormat::Depth32Float) == MTLPixelFormatDepth32Float);

namespace {

template <class T>
T obj(const rhi::ObjRef& r) {
    return (__bridge T)r.get();
}

rhi::ObjRef keep(id object) {
    return rhi::ObjRef::adopt((__bridge_retained void*)object);
}

// Resource names are ASCII ("vjjjj.node.out").
NSString* label(const wchar_t* name) {
    std::string s;
    for (const wchar_t* p = name; p && *p; ++p) s.push_back(*p < 128 ? static_cast<char>(*p) : '?');
    return [NSString stringWithUTF8String:s.c_str()];
}

MTLPixelFormat pixel_format(TextureFormat f) {
    return static_cast<MTLPixelFormat>(static_cast<std::uint32_t>(f));
}

std::uint32_t bytes_per_pixel(TextureFormat f) {
    return f == TextureFormat::Rgba16Float ? 8 : 4;
}

std::uint32_t row_pitch(std::uint32_t w, TextureFormat f) {
    return (w * bytes_per_pixel(f) + 255) & ~255u;
}

id<MTLDevice> mtl(const rhi::Device& d) {
    return obj<id<MTLDevice>>(d.mtl_device());
}

id<MTLCommandBuffer> buffer_of(CommandList* cmd) {
    return obj<id<MTLCommandBuffer>>(cmd->buffer);
}

} // namespace

bool GpuContext::init(rhi::Device& device, std::uint32_t /*frames_in_flight*/, std::string& error) {
    device_ = &device;
    id<MTLDevice> dev = mtl(device);
    for (int i = 0; i < 2; ++i) {
        MTLSamplerDescriptor* s = [MTLSamplerDescriptor new];
        s.minFilter = s.magFilter = MTLSamplerMinMagFilterLinear;
        s.mipFilter = MTLSamplerMipFilterLinear;
        const MTLSamplerAddressMode mode = i == 0 ? MTLSamplerAddressModeClampToEdge : MTLSamplerAddressModeRepeat;
        s.sAddressMode = s.tAddressMode = s.rAddressMode = mode;
        s.label = i == 0 ? @"vjjjj.clamp" : @"vjjjj.wrap";
        id<MTLSamplerState> state = [dev newSamplerStateWithDescriptor:s];
        if (!state) {
            error = "sampler creation failed";
            return false;
        }
        samplers_[i] = keep(state);
    }
    black_ = create_target(1, 1, kCanvasFormat, L"vjjjj.black");
    if (!black_.valid()) {
        error = "cannot create the black texture";
        return false;
    }
    return true;
}

Texture GpuContext::create_target(std::uint32_t w, std::uint32_t h, TextureFormat fmt, const wchar_t* name) {
    const std::uint64_t done = device_->completed_value();
    for (auto it = pool_.begin(); it != pool_.end(); ++it) {
        if (it->texture.width == w && it->texture.height == h && it->texture.format == fmt && it->fence <= done) {
            Texture t = std::move(it->texture);
            pool_.erase(it);
            obj<id<MTLTexture>>(t.res).label = label(name);
            t.needs_clear = true; // contents are stale
            return t;
        }
    }
    MTLTextureDescriptor* d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:pixel_format(fmt) width:w height:h mipmapped:NO];
    d.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
    d.storageMode = MTLStorageModePrivate;
    id<MTLTexture> tex = [mtl(*device_) newTextureWithDescriptor:d];
    if (!tex) {
        VJ_LOG_ERROR("render target {}x{} creation failed", w, h);
        return {};
    }
    tex.label = label(name);
    Texture t;
    t.res = keep(tex);
    t.width = w;
    t.height = h;
    t.format = fmt;
    t.render_target = true;
    t.needs_clear = true;
    return t;
}

Texture GpuContext::create_sampled(std::uint32_t w, std::uint32_t h, TextureFormat fmt, const wchar_t* name) {
    MTLTextureDescriptor* d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:pixel_format(fmt) width:w height:h mipmapped:NO];
    d.usage = MTLTextureUsageShaderRead;
    d.storageMode = MTLStorageModePrivate;
    id<MTLTexture> tex = [mtl(*device_) newTextureWithDescriptor:d];
    if (!tex) {
        VJ_LOG_ERROR("texture {}x{} creation failed", w, h);
        return {};
    }
    tex.label = label(name);
    Texture t;
    t.res = keep(tex);
    t.width = w;
    t.height = h;
    t.format = fmt;
    return t;
}

void GpuContext::destroy(Texture& t) {
    if (!t.valid()) return;
    if (t.render_target && &t != &black_) {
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
    device_->defer_release(std::move(t.res));
    t = {};
}

bool GpuContext::ensure_target(Texture& t, std::uint32_t w, std::uint32_t h, TextureFormat fmt, const wchar_t* name) {
    if (t.valid() && t.width == w && t.height == h && t.format == fmt) return false;
    destroy(t);
    t = create_target(w, h, fmt, name);
    return true;
}

StructuredBuffer GpuContext::create_structured(std::uint32_t count, std::uint32_t stride, const wchar_t* name) {
    const NSUInteger bytes = static_cast<NSUInteger>(count) * stride;
    id<MTLBuffer> buf = [mtl(*device_) newBufferWithLength:bytes options:MTLResourceStorageModeShared];
    if (!buf) {
        VJ_LOG_ERROR("structured buffer ({} x {} bytes) creation failed", count, stride);
        return {};
    }
    std::memset(buf.contents, 0, bytes); // same zero start as a fresh D3D12 committed buffer
    buf.label = label(name);
    StructuredBuffer b;
    b.res = keep(buf);
    b.count = count;
    b.stride = stride;
    return b;
}

void GpuContext::destroy(StructuredBuffer& b) {
    if (!b.valid()) return;
    device_->defer_release(std::move(b.res));
    b = {};
}

DepthTarget GpuContext::create_depth(std::uint32_t w, std::uint32_t h) {
    MTLTextureDescriptor* d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatDepth32Float
                                                                                  width:w
                                                                                 height:h
                                                                              mipmapped:NO];
    d.usage = MTLTextureUsageRenderTarget;
    d.storageMode = MTLStorageModePrivate;
    id<MTLTexture> tex = [mtl(*device_) newTextureWithDescriptor:d];
    if (!tex) {
        VJ_LOG_ERROR("depth target {}x{} creation failed", w, h);
        return {};
    }
    tex.label = @"vjjjj.depth";
    DepthTarget t;
    t.res = keep(tex);
    t.width = w;
    t.height = h;
    return t;
}

void GpuContext::destroy(DepthTarget& d) {
    if (!d.valid()) return;
    device_->defer_release(std::move(d.res));
    d = {};
}

void GpuContext::begin_frame(CommandList* cmd, std::uint32_t /*slot*/) {
    passes_ = 0;
    if (black_.needs_clear) {
        const float zero[4] = {0, 0, 0, 0};
        clear(cmd, black_, zero);
        black_.needs_clear = false;
    }
}

namespace {

id<MTLRenderCommandEncoder> render_pass(CommandList* cmd, Texture& target, MTLLoadAction load, const float* rgba, DepthTarget* depth,
                                        MTLLoadAction depth_load) {
    MTLRenderPassDescriptor* rp = [MTLRenderPassDescriptor renderPassDescriptor];
    rp.colorAttachments[0].texture = obj<id<MTLTexture>>(target.res);
    rp.colorAttachments[0].loadAction = load;
    rp.colorAttachments[0].storeAction = MTLStoreActionStore;
    if (rgba) rp.colorAttachments[0].clearColor = MTLClearColorMake(rgba[0], rgba[1], rgba[2], rgba[3]);
    if (depth) {
        rp.depthAttachment.texture = obj<id<MTLTexture>>(depth->res);
        rp.depthAttachment.loadAction = depth_load;
        rp.depthAttachment.storeAction = MTLStoreActionStore;
        rp.depthAttachment.clearDepth = 1.0;
    }
    return [buffer_of(cmd) renderCommandEncoderWithDescriptor:rp];
}

} // namespace

void GpuContext::clear(CommandList* cmd, Texture& t, const float rgba[4]) {
    id<MTLRenderCommandEncoder> enc = render_pass(cmd, t, MTLLoadActionClear, rgba, nullptr, MTLLoadActionDontCare);
    [enc endEncoding];
}

void GpuContext::clear_depth(CommandList* cmd, DepthTarget& d) {
    MTLRenderPassDescriptor* rp = [MTLRenderPassDescriptor renderPassDescriptor];
    rp.depthAttachment.texture = obj<id<MTLTexture>>(d.res);
    rp.depthAttachment.loadAction = MTLLoadActionClear;
    rp.depthAttachment.storeAction = MTLStoreActionStore;
    rp.depthAttachment.clearDepth = 1.0;
    rp.renderTargetWidth = d.width;
    rp.renderTargetHeight = d.height;
    id<MTLRenderCommandEncoder> enc = [buffer_of(cmd) renderCommandEncoderWithDescriptor:rp];
    [enc endEncoding];
}

namespace {

// Binds the fixed table to the vertex and fragment stages: constants b0, t0..t7 (null -> black),
// s0/s1 and an optional t6 structured buffer.
void bind_render(id<MTLRenderCommandEncoder> enc, const PassConstants& c, const TextureTable& table, const Texture& black,
                 const rhi::ObjRef (&samplers)[2], const StructuredBuffer* t6) {
    [enc setVertexBytes:&c length:sizeof(c) atIndex:0];
    [enc setFragmentBytes:&c length:sizeof(c) atIndex:0];
    for (NSUInteger i = 0; i < kTableSize; ++i) {
        const Texture* t = table[i] && table[i]->valid() ? table[i] : &black;
        id<MTLTexture> tex = obj<id<MTLTexture>>(t->res);
        [enc setVertexTexture:tex atIndex:i];
        [enc setFragmentTexture:tex atIndex:i];
    }
    for (NSUInteger i = 0; i < 2; ++i) {
        [enc setVertexSamplerState:obj<id<MTLSamplerState>>(samplers[i]) atIndex:i];
        [enc setFragmentSamplerState:obj<id<MTLSamplerState>>(samplers[i]) atIndex:i];
    }
    if (t6 && t6->valid()) {
        [enc setVertexBuffer:obj<id<MTLBuffer>>(t6->res) offset:0 atIndex:1];
        [enc setFragmentBuffer:obj<id<MTLBuffer>>(t6->res) offset:0 atIndex:1];
    }
}

} // namespace

void GpuContext::draw_fullscreen(CommandList* cmd, const Pipeline& pso, Texture& target, const PassConstants& c,
                                 const TextureTable& table) {
    draw_fullscreen_rect(cmd, pso, target, 0, 0, target.width, target.height, c, table);
}

void GpuContext::draw_fullscreen_rect(CommandList* cmd, const Pipeline& pso, Texture& target, std::uint32_t x, std::uint32_t y,
                                      std::uint32_t w, std::uint32_t h, const PassConstants& c, const TextureTable& table) {
    id<MTLRenderCommandEncoder> enc = render_pass(cmd, target, MTLLoadActionLoad, nullptr, nullptr, MTLLoadActionDontCare);
    const bool bgra = target.format == TextureFormat::Bgra8 && pso.state_bgra;
    [enc setRenderPipelineState:obj<id<MTLRenderPipelineState>>(bgra ? pso.state_bgra : pso.state)];
    [enc setCullMode:MTLCullModeNone];
    [enc setViewport:MTLViewport{static_cast<double>(x), static_cast<double>(y), static_cast<double>(w), static_cast<double>(h), 0.0, 1.0}];
    [enc setScissorRect:MTLScissorRect{x, y, w, h}];
    bind_render(enc, c, table, black_, samplers_, nullptr);
    [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    [enc endEncoding];
    ++passes_;
}

void GpuContext::draw_instanced(CommandList* cmd, const Pipeline& pso, Texture& target, DepthTarget* depth, const PassConstants& c,
                                const TextureTable& table, const StructuredBuffer* t6, std::uint32_t vertices, std::uint32_t instances) {
    id<MTLRenderCommandEncoder> enc = render_pass(cmd, target, MTLLoadActionLoad, nullptr, depth, MTLLoadActionLoad);
    [enc setRenderPipelineState:obj<id<MTLRenderPipelineState>>(pso.state)];
    if (depth && pso.depth) [enc setDepthStencilState:obj<id<MTLDepthStencilState>>(pso.depth)];
    [enc setCullMode:MTLCullModeNone];
    [enc setViewport:MTLViewport{0.0, 0.0, static_cast<double>(target.width), static_cast<double>(target.height), 0.0, 1.0}];
    bind_render(enc, c, table, black_, samplers_, t6);
    [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:vertices instanceCount:instances];
    [enc endEncoding];
    ++passes_;
}

void GpuContext::dispatch(CommandList* cmd, const Pipeline& pso, const PassConstants& c, const TextureTable& table, StructuredBuffer& uav,
                          std::uint32_t groups_x, std::uint32_t groups_y) {
    id<MTLComputeCommandEncoder> enc = [buffer_of(cmd) computeCommandEncoder];
    [enc setComputePipelineState:obj<id<MTLComputePipelineState>>(pso.state)];
    [enc setBytes:&c length:sizeof(c) atIndex:0];
    for (NSUInteger i = 0; i < kTableSize; ++i) {
        const Texture* t = table[i] && table[i]->valid() ? table[i] : &black_;
        [enc setTexture:obj<id<MTLTexture>>(t->res) atIndex:i];
    }
    for (NSUInteger i = 0; i < 2; ++i) [enc setSamplerState:obj<id<MTLSamplerState>>(samplers_[i]) atIndex:i];
    [enc setBuffer:obj<id<MTLBuffer>>(uav.res) offset:0 atIndex:2];
    [enc dispatchThreadgroups:MTLSizeMake(groups_x, groups_y, 1) threadsPerThreadgroup:MTLSizeMake(pso.threads[0], pso.threads[1], pso.threads[2])];
    [enc endEncoding];
}

UploadBuffer GpuContext::create_upload(std::uint32_t w, std::uint32_t h, TextureFormat fmt, const wchar_t* name) {
    UploadBuffer b;
    b.pitch = row_pitch(w, fmt);
    id<MTLBuffer> buf = [mtl(*device_) newBufferWithLength:static_cast<NSUInteger>(b.pitch) * h
                                                   options:MTLResourceStorageModeShared | MTLResourceCPUCacheModeWriteCombined];
    if (!buf) {
        VJ_LOG_ERROR("upload buffer {}x{} creation failed", w, h);
        return {};
    }
    buf.label = label(name);
    b.res = keep(buf);
    b.data = static_cast<std::uint8_t*>(buf.contents);
    b.width = w;
    b.height = h;
    b.format = fmt;
    return b;
}

void GpuContext::destroy(UploadBuffer& b) {
    if (!b.valid()) return;
    device_->defer_release(std::move(b.res));
    b = {};
}

void GpuContext::copy_to_texture(CommandList* cmd, const UploadBuffer& src, Texture& t) {
    id<MTLBlitCommandEncoder> blit = [buffer_of(cmd) blitCommandEncoder];
    [blit copyFromBuffer:obj<id<MTLBuffer>>(src.res)
               sourceOffset:0
          sourceBytesPerRow:src.pitch
        sourceBytesPerImage:static_cast<NSUInteger>(src.pitch) * src.height
                 sourceSize:MTLSizeMake(src.width, src.height, 1)
                  toTexture:obj<id<MTLTexture>>(t.res)
           destinationSlice:0
           destinationLevel:0
          destinationOrigin:MTLOriginMake(0, 0, 0)];
    [blit endEncoding];
}

ReadbackBuffer GpuContext::create_readback(std::uint32_t w, std::uint32_t h, TextureFormat fmt, const wchar_t* name) {
    ReadbackBuffer b;
    b.pitch = row_pitch(w, fmt);
    id<MTLBuffer> buf = [mtl(*device_) newBufferWithLength:static_cast<NSUInteger>(b.pitch) * h options:MTLResourceStorageModeShared];
    if (!buf) {
        VJ_LOG_ERROR("readback buffer {}x{} creation failed", w, h);
        return {};
    }
    buf.label = label(name);
    b.res = keep(buf);
    b.width = w;
    b.height = h;
    b.format = fmt;
    return b;
}

void GpuContext::destroy(ReadbackBuffer& b) {
    if (!b.valid()) return;
    device_->defer_release(std::move(b.res));
    b = {};
}

void GpuContext::copy_to_readback(CommandList* cmd, Texture& t, ReadbackBuffer& dst) {
    id<MTLBlitCommandEncoder> blit = [buffer_of(cmd) blitCommandEncoder];
    [blit copyFromTexture:obj<id<MTLTexture>>(t.res)
                     sourceSlice:0
                     sourceLevel:0
                    sourceOrigin:MTLOriginMake(0, 0, 0)
                      sourceSize:MTLSizeMake(dst.width, dst.height, 1)
                        toBuffer:obj<id<MTLBuffer>>(dst.res)
               destinationOffset:0
          destinationBytesPerRow:dst.pitch
        destinationBytesPerImage:static_cast<NSUInteger>(dst.pitch) * dst.height];
    [blit endEncoding];
}

const std::uint8_t* GpuContext::map(ReadbackBuffer& b) {
    if (!b.valid()) return nullptr;
    return static_cast<const std::uint8_t*>(obj<id<MTLBuffer>>(b.res).contents);
}

} // namespace vjjjj::engine
