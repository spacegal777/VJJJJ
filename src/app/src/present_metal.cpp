// Program output to the Metal drawables (window and projector). The drawable textures are wrapped
// as engine textures so the neutral GpuContext draws into them.
#include "vjjjj/app/app.hpp"

namespace vjjjj::app {

namespace {

engine::Texture wrap(const rhi::ObjRef& texture, std::uint32_t w, std::uint32_t h) {
    engine::Texture t;
    t.res = texture;
    t.width = w;
    t.height = h;
    t.format = engine::kBgra8Format; // rhi::kSwapchainFormat
    return t;
}

} // namespace

void App::present(realtime::FrameContext& ctx, engine::Texture& out) {
    const float black[4] = {0, 0, 0, 1};
    const engine::ShaderLibrary::Entry& present_shader = shaders_->get(options_.shader_dir / "builtin" / "present.hlsl");
    auto draw = [&](engine::Texture& target) {
        gpu_->clear(ctx.cmd, target, black);
        if (!present_shader.pso) return;
        engine::PassConstants c{};
        c.res[0] = static_cast<float>(target.width);
        c.res[1] = static_cast<float>(target.height);
        c.res[2] = 1.0f / static_cast<float>(target.width);
        c.res[3] = 1.0f / static_cast<float>(target.height);
        c.params[0] = 1.0f; // letterbox
        gpu_->use(ctx.cmd, out, engine::Access::PixelRead);
        const engine::TextureTable table{&out};
        gpu_->draw_fullscreen(ctx.cmd, present_shader.pso, target, c, table);
    };
    // Program output to the window (letterboxed); the GUI draws over it.
    if (ctx.back_buffer) {
        engine::Texture window = wrap(ctx.back_buffer, ctx.width, ctx.height);
        if (show_output) {
            draw(window);
        } else {
            gpu_->clear(ctx.cmd, window, black);
        }
    }
    // Projector output: program only, never the GUI.
    if (ctx.output_buffer) {
        engine::Texture projector = wrap(ctx.output_buffer, ctx.output_width, ctx.output_height);
        draw(projector);
    }
}

} // namespace vjjjj::app
