// GUI graphics backend, Metal: Dear ImGui's Metal renderer drawing over the window drawable.
// ImGui texture ids are the MTLTexture pointers themselves; the command buffer keeps every texture
// and upload buffer it uses alive until the GPU is done with it.
#include "gui_common.hpp"

#import <Metal/Metal.h>

#include <imgui_impl_metal.h>

namespace vjjjj::shell {

namespace {

ImTextureID id_of(const rhi::ObjRef& texture) {
    return static_cast<ImTextureID>(reinterpret_cast<std::uintptr_t>(texture.get()));
}

id<MTLCommandBuffer> command_buffer(realtime::FrameContext& ctx) { return (__bridge id<MTLCommandBuffer>)ctx.cmd->buffer.get(); }

} // namespace

struct GuiGfx {
    id<MTLDevice> device = nil;
    MTLRenderPassDescriptor* pass = nil; // the window drawable, drawn over (load, store)
};

void GuiGfxDelete::operator()(GuiGfx* g) const { delete g; }

Gui::~Gui() = default;

bool Gui::gfx_start(app::App&, const realtime::RendererInit&) {
    gfx_.reset(new GuiGfx());
    gfx_->device = (__bridge id<MTLDevice>)device_->mtl_device().get();
    gfx_->pass = [MTLRenderPassDescriptor renderPassDescriptor];
    gfx_->pass.colorAttachments[0].loadAction = MTLLoadActionLoad;
    gfx_->pass.colorAttachments[0].storeAction = MTLStoreActionStore;
    return ImGui_ImplMetal_Init(gfx_->device);
}

void Gui::gfx_stop() {
    ImGui_ImplMetal_Shutdown();
    gfx_.reset();
}

void Gui::gfx_new_frame(realtime::FrameContext& ctx) {
    // NewFrame only reads the attachment formats (for the pipeline); the texture is set each frame.
    gfx_->pass.colorAttachments[0].texture = (__bridge id<MTLTexture>)ctx.back_buffer.get();
    ImGui_ImplMetal_NewFrame(gfx_->pass);
}

void Gui::gfx_render(realtime::FrameContext& ctx) {
    if (!ctx.back_buffer) return; // no drawable this frame (window hidden or minimised)
    gfx_->pass.colorAttachments[0].texture = (__bridge id<MTLTexture>)ctx.back_buffer.get();
    id<MTLCommandBuffer> cmd = command_buffer(ctx);
    id<MTLRenderCommandEncoder> enc = [cmd renderCommandEncoderWithDescriptor:gfx_->pass];
    enc.label = @"vjjjj.gui";
    ImGui_ImplMetal_RenderDrawData(ImGui::GetDrawData(), cmd, enc);
    [enc endEncoding];
    gfx_->pass.colorAttachments[0].texture = nil;
}

void Gui::rebuild_font_texture() {
    ImGui_ImplMetal_DestroyFontsTexture();
    build_fonts();
    ImGui_ImplMetal_CreateFontsTexture(gfx_->device);
}

ImTextureID Gui::texture_id(app::App&, const engine::Texture& t) { return id_of(t.res); }

ImTextureID Gui::image_for(app::App& app, realtime::FrameContext&, const engine::Texture* t, int) {
    const engine::Texture& tex = t && t->valid() ? *t : app.gpu().black();
    return id_of(tex.res);
}

bool Gui::upload_rgba(app::App&, realtime::FrameContext& ctx, engine::Texture& dst, std::uint32_t x, std::uint32_t y,
                      std::uint32_t w, std::uint32_t h, const std::uint8_t* rgba) {
    if (!dst.valid() || w == 0 || h == 0) return false;
    const NSUInteger row = static_cast<NSUInteger>(w) * 4;
    id<MTLBuffer> upload = [gfx_->device newBufferWithBytes:rgba length:row * h options:MTLResourceStorageModeShared];
    if (!upload) return false;
    id<MTLBlitCommandEncoder> blit = [command_buffer(ctx) blitCommandEncoder];
    blit.label = @"vjjjj.gui.upload";
    [blit copyFromBuffer:upload
               sourceOffset:0
          sourceBytesPerRow:row
        sourceBytesPerImage:row * h
                 sourceSize:MTLSizeMake(w, h, 1)
                  toTexture:(__bridge id<MTLTexture>)dst.res.get()
           destinationSlice:0
           destinationLevel:0
          destinationOrigin:MTLOriginMake(x, y, 0)];
    [blit endEncoding];
    return true;
}

} // namespace vjjjj::shell
