// Program output to the DXGI back buffers (window and projector).
#include "vjjjj/app/app.hpp"

namespace vjjjj::app {

void App::present(realtime::FrameContext& ctx, engine::Texture& out) {
    // Program output to the window (letterboxed).
    const float black[4] = {0, 0, 0, 1};
    ctx.cmd->ClearRenderTargetView(ctx.rtv, black, 0, nullptr);
    const engine::ShaderLibrary::Entry& present_shader = shaders_->get(options_.shader_dir / "builtin" / "present.hlsl");
    if (show_output && present_shader.pso) {
        engine::PassConstants c{};
        c.res[0] = static_cast<float>(ctx.width);
        c.res[1] = static_cast<float>(ctx.height);
        c.res[2] = 1.0f / static_cast<float>(ctx.width);
        c.res[3] = 1.0f / static_cast<float>(ctx.height);
        c.params[0] = 1.0f; // letterbox
        gpu_->transition(ctx.cmd, out, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        std::array<const engine::Texture*, engine::kTableSize> table{&out};
        gpu_->draw_fullscreen(ctx.cmd, present_shader.pso.Get(), ctx.rtv, ctx.width, ctx.height, gpu_->upload_constants(c), gpu_->bind_table(table));
    }
    // Projector output: program only, never the GUI.
    if (ctx.output_buffer) {
        ctx.cmd->ClearRenderTargetView(ctx.output_rtv, black, 0, nullptr);
        if (present_shader.pso) {
            engine::PassConstants c{};
            c.res[0] = static_cast<float>(ctx.output_width);
            c.res[1] = static_cast<float>(ctx.output_height);
            c.res[2] = 1.0f / static_cast<float>(ctx.output_width);
            c.res[3] = 1.0f / static_cast<float>(ctx.output_height);
            c.params[0] = 1.0f;
            gpu_->transition(ctx.cmd, out, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
            std::array<const engine::Texture*, engine::kTableSize> table{&out};
            gpu_->draw_fullscreen(ctx.cmd, present_shader.pso.Get(), ctx.output_rtv, ctx.output_width, ctx.output_height,
                                  gpu_->upload_constants(c), gpu_->bind_table(table));
        }
    }
}

} // namespace vjjjj::app
