#include "vjjjj/engine/graph_runtime.hpp"

#include "vjjjj/control/audio.hpp"
#include "vjjjj/control/cues.hpp"
#include "vjjjj/control/modulation.hpp"
#include "vjjjj/control/timeline.hpp"
#include "vjjjj/core/log.hpp"
#include "vjjjj/doc/serialize.hpp"
#include "vjjjj/media/text_rasterizer.hpp"
#include "vjjjj/media/video_decoder.hpp"

#include <algorithm>
#include <cstring>

namespace vjjjj::engine {
namespace fs = std::filesystem;

struct NodeRuntime::Video {
    std::unique_ptr<media::VideoDecoder> decoder;
    std::string path;
    std::array<ComPtr<ID3D12Resource>, media::VideoDecoder::kSlots> upload{};
    std::uint32_t pitch = 0;
    Texture frame; // decoded RGBA8 frame
    bool has_frame = false;
    double position = 0.0;
    rhi::Device* device = nullptr;

    ~Video() {
        if (device) {
            for (auto& u : upload) device->defer_release(u);
        }
    }
};

// Clip deck: the playing clip plus, while switching, the incoming one (REALTIME_ENGINE.md §7:
// opening a file never blocks the frame; the old clip keeps playing until the new one has a frame).
struct NodeRuntime::Deck {
    std::unique_ptr<Video> current;
    int current_index = -1;
    std::unique_ptr<Video> next;
    int next_index = -1;
    double launch_beat = 0.0; // the incoming clip starts at this beat (launch quantise)
    bool fading = false;
    double fade_start = 0.0;  // beats
    float trigger = 0.0f;     // doc "trigger" counter seen last (retrigger restarts the clip)
    std::string failed;       // path that failed to open (not retried until it changes)
};

struct NodeRuntime::TextState {
    std::unique_ptr<media::TextRasterizer> raster;
    std::array<ComPtr<ID3D12Resource>, media::TextRasterizer::kSlots> upload{};
    std::uint32_t pitch = 0;
    Texture image; // BGRA8 glyph coverage
    media::TextStyle requested;
    bool has_request = false;
    bool has_image = false;
    rhi::Device* device = nullptr;
    ~TextState() {
        if (device) {
            for (auto& u : upload) device->defer_release(u);
        }
    }
};

NodeRuntime::~NodeRuntime() = default;

GraphRuntime::GraphRuntime(GpuContext& gpu, ShaderLibrary& shaders, const graph::NodeRegistry& registry)
    : gpu_(gpu), shaders_(shaders), registry_(registry) {
    video_fit_path_ = registry.shader_dir() / "builtin" / "video_fit.hlsl";
    deck_mix_path_ = registry.shader_dir() / "builtin" / "deck_mix.hlsl";
    wet_mix_path_ = registry.shader_dir() / "builtin" / "wet_mix.hlsl";
    text_compose_path_ = registry.shader_dir() / "builtin" / "text_compose.hlsl";
}

GraphRuntime::~GraphRuntime() {
    for (auto& [id, rt] : nodes_) retire(rt);
    for (auto& v : retired_videos_) {
        if (v->decoder) v->decoder->request_stop();
    }
    retired_videos_.clear(); // joins decoder threads (shutdown only)
    retired_text_.clear();
}

fs::path GraphRuntime::shader_path_for(const doc::Document& d, const doc::Node& n) {
    const graph::NodeTypeDesc* desc = registry_.find(n.type);
    if (!desc) return {};
    if (desc->kind == graph::NodeKind::Shader) return desc->shader_path;
    if (desc->kind == graph::NodeKind::ShaderFile) {
        auto it = n.params.find("path");
        if (it == n.params.end() || it->second.s.empty()) return {};
        const std::string p = doc::resolve_media_path(d, it->second.s);
        return fs::path(std::u8string(p.begin(), p.end()));
    }
    return {};
}

const ShaderLibrary::Entry* GraphRuntime::shader_entry(const doc::Document& d, const doc::Node& n) {
    const fs::path p = shader_path_for(d, n);
    return p.empty() ? nullptr : &shaders_.get(p);
}

void GraphRuntime::update(const doc::Document& d, const std::vector<doc::ObjectId>& preview_roots) {
    // Drop runtimes of deleted nodes (GPU memory is released after the frames using it finish).
    for (auto it = nodes_.begin(); it != nodes_.end();) {
        if (!d.find_node(it->first)) {
            retire(it->second);
            it = nodes_.erase(it);
        } else {
            ++it;
        }
    }
    collect_retired_videos();

    const bool replan = d.structure_version != planned_structure_ || shaders_.change_counter() != planned_shader_changes_ ||
                        preview_roots != planned_roots_;
    if (!replan) return;
    planned_structure_ = d.structure_version;
    planned_shader_changes_ = shaders_.change_counter();
    planned_roots_ = preview_roots;

    auto inputs_of = [&](const doc::Node& n) -> const std::vector<std::string>* {
        const graph::NodeTypeDesc* desc = registry_.find(n.type);
        if (!desc) return nullptr;
        switch (desc->kind) {
        case graph::NodeKind::Output: return &output_inputs_;
        case graph::NodeKind::Video: return &empty_inputs_;
        case graph::NodeKind::Text: return &empty_inputs_;
        case graph::NodeKind::Deck: return &empty_inputs_;
        case graph::NodeKind::Shader: return &desc->meta.inputs;
        case graph::NodeKind::ShaderFile: {
            const fs::path p = shader_path_for(d, n);
            if (p.empty()) return &empty_inputs_;
            const ShaderLibrary::Entry& e = shaders_.get(p);
            return e.generation > 0 ? &e.meta.inputs : &empty_inputs_;
        }
        }
        return nullptr;
    };
    plan_ = graph::build_plan(d, inputs_of, preview_roots);
    for (const graph::PlanStep& s : plan_.steps) {
        const doc::Node* n = d.find_node(s.node);
        NodeRuntime& rt = nodes_[s.node];
        if (rt.type != n->type) {
            retire(rt);
            rt.id = n->id;
            rt.type = n->type;
            const graph::NodeTypeDesc* desc = registry_.find(n->type);
            rt.kind = desc ? desc->kind : graph::NodeKind::Shader;
        }
        rt.inputs = s.inputs;
    }
    for (auto& [id, rt] : nodes_) rt.error.clear();
    for (const graph::PlanIssue& i : plan_.issues) {
        auto it = nodes_.find(i.node);
        if (it != nodes_.end()) it->second.error = i.message;
    }
}

void GraphRuntime::resolve_params(const doc::Node& n, const graph::ShaderMeta& meta, doc::ParamMap& out) const {
    out.clear();
    for (const graph::ParamDef& p : meta.params) {
        auto it = n.params.find(p.key);
        out[p.key] = it != n.params.end() ? it->second : p.default_value();
    }
}

void GraphRuntime::integrate_phases(std::vector<NodeRuntime::Phase>& phases, doc::ParamMap& resolved, const graph::ShaderMeta& meta,
                                   const FrameInputs& in) {
    const double dbeats = in.delta * static_cast<double>(in.bpm) / 60.0;
    for (const graph::ParamDef& p : meta.params) {
        if (!p.integrate) continue;
        auto it = resolved.find(p.key);
        if (it == resolved.end()) continue;
        NodeRuntime::Phase* ph = nullptr;
        for (NodeRuntime::Phase& x : phases)
            if (x.key == p.key) ph = &x;
        if (!ph) ph = &phases.emplace_back(NodeRuntime::Phase{p.key, 0.0, 0.0});
        const double v = it->second.v[0];
        ph->seconds += v * in.delta;
        ph->beats += v * dbeats;
        it->second.v[1] = static_cast<float>(ph->seconds);
        it->second.v[2] = static_cast<float>(ph->beats);
    }
}

void GraphRuntime::execute(ID3D12GraphicsCommandList* cmd, const doc::Document& d, const FrameInputs& in) {
    output_ = &gpu_.black();
    for (const graph::PlanStep& s : plan_.steps) {
        const doc::Node* n = d.find_node(s.node);
        auto it = nodes_.find(s.node);
        if (!n || it == nodes_.end()) continue;
        NodeRuntime& rt = it->second;
        rt.result = &gpu_.black();
        const graph::NodeTypeDesc* desc = registry_.find(n->type);
        if (!desc) {
            rt.error = "unknown node type '" + n->type + "' (preserved, renders black)";
            continue;
        }
        auto input_result = [&](std::size_t i) -> const Texture* {
            if (i >= rt.inputs.size() || !rt.inputs[i].valid()) return nullptr;
            auto ii = nodes_.find(rt.inputs[i]);
            return ii == nodes_.end() || !ii->second.result ? nullptr : ii->second.result;
        };
        if (desc->kind == graph::NodeKind::Output) {
            if (const Texture* t = input_result(0)) rt.result = t;
            if (s.node == plan_.output) output_ = rt.result;
            continue;
        }
        if (n->bypass) {
            const Texture* t = input_result(0);
            rt.result = t ? t : &gpu_.black();
            continue;
        }
        if (desc->kind == graph::NodeKind::Deck) {
            run_deck_node(cmd, d, rt, *n, in);
        } else if (desc->kind == graph::NodeKind::Video) {
            run_video_node(cmd, d, rt, *n, in);
        } else if (desc->kind == graph::NodeKind::Text) {
            run_text_node(cmd, d, rt, *n, in);
        } else {
            run_shader_node(cmd, d, rt, *n, in);
        }
    }
}

void GraphRuntime::run_shader_node(ID3D12GraphicsCommandList* cmd, const doc::Document& d, NodeRuntime& rt, const doc::Node& n,
                                   const FrameInputs& in) {
    const fs::path path = shader_path_for(d, n);
    if (path.empty()) {
        if (rt.error.empty()) rt.error = "no shader file selected";
        return;
    }
    const ShaderLibrary::Entry& e = shaders_.get(path);
    rt.shader_pending = e.pending;
    if (!e.error.empty()) rt.error = e.error;
    std::array<const Texture*, graph::kMaxInputs> inputs{};
    for (std::size_t i = 0; i < rt.inputs.size() && i < inputs.size(); ++i) {
        if (!rt.inputs[i].valid()) continue;
        auto it = nodes_.find(rt.inputs[i]);
        if (it != nodes_.end()) inputs[i] = it->second.result;
    }
    if (!e.pso) {
        // Not compiled yet (or never compiled successfully): pass input 0 through.
        rt.result = inputs[0] ? inputs[0] : &gpu_.black();
        return;
    }
    resolve_params(n, e.meta, rt.resolved);
    const bool effect = !e.meta.inputs.empty();
    if (effect) rt.resolved[kEffectOnKey] = doc::Value::number(1.0f); // mappings may lower it
    if (in.cues) in.cues->apply(n.id, rt.resolved);
    if (in.flash) in.flash->apply(n.id, rt.resolved);
    if (in.timeline) control::apply_timeline(*in.timeline, n.id, rt.resolved);
    if (in.modulation) in.modulation->apply(d, n.id, rt.resolved, in.timeline);
    integrate_phases(rt.phases, rt.resolved, e.meta, in);
    float on = 1.0f;
    if (effect) {
        const doc::Value& v = rt.resolved[kEffectOnKey];
        on = v.is_string ? 1.0f : std::clamp(v.v[0], 0.0f, 1.0f);
    }
    // History effects record their input every frame, also while idle, so turning them on never
    // shows stale frames (FX_PROCESSING_PIPELINE.md §5, skip_keeps_state).
    if (e.meta.history > 0) write_history(cmd, rt, e.meta, inputs[0], in, d.settings.width, d.settings.height);
    // Switched off (ADR-045): pass the input through. Feedback effects keep running so their
    // trails are current when they come back on; the crossfade below then shows only the input.
    if (on <= 0.0f && !e.meta.feedback) {
        rt.result = inputs[0] ? inputs[0] : &gpu_.black();
        rt.skipped = true;
        return;
    }
    // Idle effect: every identity parameter sits at its identity value after modulation, so the
    // node would return its input unchanged. Pass input 0 through without GPU work (ADR-034).
    if (!e.meta.identity.empty() && !e.meta.feedback && !e.meta.state && (e.meta.pipeline == "pixel" || e.meta.pipeline == "compute2d")) {
        bool idle = true;
        for (const auto& [key, value] : e.meta.identity) {
            auto it = rt.resolved.find(key);
            if (it == rt.resolved.end() || it->second.is_string || std::abs(it->second.v[0] - value) > 1e-6f) {
                idle = false;
                break;
            }
        }
        if (idle) {
            rt.result = inputs[0] ? inputs[0] : &gpu_.black();
            rt.skipped = true;
            return;
        }
    }
    rt.skipped = false;
    if (e.meta.pipeline == "particles") {
        run_particles(cmd, rt, e, inputs, in, d.settings.width, d.settings.height);
    } else if (e.meta.pipeline == "mesh") {
        run_mesh(cmd, rt, e, inputs, in, d.settings.width, d.settings.height);
    } else if (e.meta.pipeline == "compute2d") {
        run_compute2d(cmd, rt, e, inputs, in, d.settings.width, d.settings.height);
    } else if (e.meta.state) {
        run_state(cmd, rt, e, inputs, in, d.settings.width, d.settings.height);
    } else {
        render_passes(cmd, rt, e, inputs, in, d.settings.width, d.settings.height);
    }
    if (on < 1.0f && rt.result) mix_wet(cmd, rt, inputs[0] ? *inputs[0] : gpu_.black(), on, d.settings.width, d.settings.height);
}

void GraphRuntime::mix_wet(ID3D12GraphicsCommandList* cmd, NodeRuntime& rt, const Texture& dry, float amount, std::uint32_t w, std::uint32_t h) {
    const ShaderLibrary::Entry& mix = shaders_.get(wet_mix_path_);
    if (!mix.pso) {
        if (!mix.error.empty()) rt.error = "wet_mix.hlsl: " + mix.error;
        return; // not compiled yet: the effect shows fully on
    }
    gpu_.ensure_target(rt.wet, w, h, kCanvasFormat, L"vjjjj.node.wet");
    PassConstants c{};
    c.res[0] = static_cast<float>(w);
    c.res[1] = static_cast<float>(h);
    c.res[2] = 1.0f / static_cast<float>(w);
    c.res[3] = 1.0f / static_cast<float>(h);
    std::array<float, graph::kMaxParams * 4> packed{};
    packed[0] = amount;
    std::memcpy(c.params, packed.data(), sizeof(c.params));
    const Texture* wet = rt.result;
    gpu_.transition(cmd, const_cast<Texture&>(dry), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    gpu_.transition(cmd, const_cast<Texture&>(*wet), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    gpu_.transition(cmd, rt.wet, D3D12_RESOURCE_STATE_RENDER_TARGET);
    std::array<const Texture*, kTableSize> table{&dry, wet};
    gpu_.draw_fullscreen(cmd, mix.pso.Get(), gpu_.rtv(rt.wet), w, h, gpu_.upload_constants(c), gpu_.bind_table(table));
    rt.result = &rt.wet;
}

void GraphRuntime::fill_constants(PassConstants& c, const NodeRuntime& rt, const graph::ShaderMeta& meta, const FrameInputs& in,
                                  std::uint32_t w, std::uint32_t h) const {
    c = {};
    c.res[0] = static_cast<float>(w);
    c.res[1] = static_cast<float>(h);
    c.res[2] = 1.0f / static_cast<float>(w);
    c.res[3] = 1.0f / static_cast<float>(h);
    c.time[0] = static_cast<float>(in.time);
    c.time[1] = static_cast<float>(in.delta);
    c.time[2] = static_cast<float>(in.beats);
    c.time[3] = in.bpm;
    if (in.audio) {
        c.audio[0] = in.audio->low;
        c.audio[1] = in.audio->mid;
        c.audio[2] = in.audio->high;
        c.audio[3] = in.audio->level;
    }
    c.misc[1] = static_cast<float>(in.frame);
    std::array<float, graph::kMaxParams * 4> packed{};
    graph::pack_params(meta, rt.resolved, packed);
    std::memcpy(c.params, packed.data(), sizeof(c.params));
}

namespace {
float param_value(const doc::ParamMap& p, const char* key, float def) {
    auto it = p.find(key);
    return it == p.end() || it->second.is_string ? def : it->second.v[0];
}
} // namespace

void GraphRuntime::run_particles(ID3D12GraphicsCommandList* cmd, NodeRuntime& rt, const ShaderLibrary::Entry& shader,
                                 const std::array<const Texture*, graph::kMaxInputs>& inputs, const FrameInputs& in,
                                 std::uint32_t w, std::uint32_t h) {
    if (!shader.compute_pso) return;
    constexpr std::uint32_t kStride = 32; // struct Particle in particles.hlsl
    const auto count = static_cast<std::uint32_t>(std::clamp(param_value(rt.resolved, "count", 65536.0f), 256.0f, 1048576.0f));
    if (!rt.particles.valid() || rt.particles.count != count) {
        gpu_.destroy(rt.particles);
        rt.particles = gpu_.create_structured(count, kStride, L"vjjjj.particles");
        if (!rt.particles.valid()) return;
        // A fresh buffer is zero-filled by D3D12 for committed resources: every particle starts dead.
    }
    gpu_.ensure_target(rt.out, w, h, kCanvasFormat, L"vjjjj.node.out");
    PassConstants c;
    fill_constants(c, rt, shader.meta, in, w, h);
    const D3D12_GPU_VIRTUAL_ADDRESS cb = gpu_.upload_constants(c);
    std::array<const Texture*, kTableSize> table{};
    for (std::size_t i = 0; i < inputs.size(); ++i) {
        table[i] = inputs[i];
        if (inputs[i]) gpu_.transition(cmd, const_cast<Texture&>(*inputs[i]), D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE);
    }

    ID3D12DescriptorHeap* heaps[] = {gpu_.shader_heap()};
    cmd->SetDescriptorHeaps(1, heaps);
    // Simulate.
    gpu_.transition(cmd, rt.particles, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    cmd->SetComputeRootSignature(gpu_.root_signature_ex());
    cmd->SetPipelineState(shader.compute_pso.Get());
    cmd->SetComputeRootConstantBufferView(0, cb);
    cmd->SetComputeRootDescriptorTable(1, gpu_.bind_srvs_ex(table));
    cmd->SetComputeRootDescriptorTable(2, gpu_.bind_uav(rt.particles));
    cmd->Dispatch((count + 255) / 256, 1, 1);

    // Draw additively into the node's output.
    gpu_.transition(cmd, rt.particles, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    gpu_.transition(cmd, rt.out, D3D12_RESOURCE_STATE_RENDER_TARGET);
    const float zero[4] = {0, 0, 0, 0};
    const D3D12_CPU_DESCRIPTOR_HANDLE rtv = gpu_.rtv(rt.out);
    cmd->ClearRenderTargetView(rtv, zero, 0, nullptr);
    rt.out.needs_clear = false;
    cmd->SetGraphicsRootSignature(gpu_.root_signature_ex());
    cmd->SetPipelineState(shader.pso.Get());
    cmd->SetGraphicsRootConstantBufferView(0, cb);
    cmd->SetGraphicsRootDescriptorTable(1, gpu_.bind_srvs_ex(table, &rt.particles));
    cmd->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
    const D3D12_VIEWPORT vp{0, 0, static_cast<float>(w), static_cast<float>(h), 0, 1};
    const D3D12_RECT sc{0, 0, static_cast<LONG>(w), static_cast<LONG>(h)};
    cmd->RSSetViewports(1, &vp);
    cmd->RSSetScissorRects(1, &sc);
    cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    cmd->DrawInstanced(6, count, 0, 0);
    rt.result = &rt.out;
}

void GraphRuntime::run_mesh(ID3D12GraphicsCommandList* cmd, NodeRuntime& rt, const ShaderLibrary::Entry& shader,
                            const std::array<const Texture*, graph::kMaxInputs>& inputs, const FrameInputs& in,
                            std::uint32_t w, std::uint32_t h) {
    gpu_.ensure_target(rt.out, w, h, kCanvasFormat, L"vjjjj.node.out");
    if (!rt.depth.valid() || rt.depth.width != w || rt.depth.height != h) {
        gpu_.destroy(rt.depth);
        rt.depth = gpu_.create_depth(w, h);
        if (!rt.depth.valid()) return;
    }
    PassConstants c;
    fill_constants(c, rt, shader.meta, in, w, h);
    const D3D12_GPU_VIRTUAL_ADDRESS cb = gpu_.upload_constants(c);
    std::array<const Texture*, kTableSize> table{};
    for (std::size_t i = 0; i < inputs.size(); ++i) {
        table[i] = inputs[i];
        if (inputs[i]) gpu_.transition(cmd, const_cast<Texture&>(*inputs[i]), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    }
    const auto segs = static_cast<std::uint32_t>(std::clamp(param_value(rt.resolved, "segments", 64.0f), 4.0f, 256.0f) + 0.5f);
    const auto grid = static_cast<std::uint32_t>(std::clamp(param_value(rt.resolved, "grid", 1.0f), 1.0f, 24.0f) + 0.5f);
    std::array<float, 4> bg{};
    if (auto it = rt.resolved.find("background"); it != rt.resolved.end()) {
        bg = it->second.v;
        bg[0] *= bg[3];
        bg[1] *= bg[3];
        bg[2] *= bg[3];
    }

    gpu_.transition(cmd, rt.out, D3D12_RESOURCE_STATE_RENDER_TARGET);
    const D3D12_CPU_DESCRIPTOR_HANDLE rtv = gpu_.rtv(rt.out);
    const D3D12_CPU_DESCRIPTOR_HANDLE dsv = gpu_.dsv(rt.depth);
    cmd->ClearRenderTargetView(rtv, bg.data(), 0, nullptr);
    cmd->ClearDepthStencilView(dsv, D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 0, nullptr);
    rt.out.needs_clear = false;
    ID3D12DescriptorHeap* heaps[] = {gpu_.shader_heap()};
    cmd->SetDescriptorHeaps(1, heaps);
    cmd->SetGraphicsRootSignature(gpu_.root_signature_ex());
    cmd->SetPipelineState(shader.pso.Get());
    cmd->SetGraphicsRootConstantBufferView(0, cb);
    cmd->SetGraphicsRootDescriptorTable(1, gpu_.bind_srvs_ex(table));
    cmd->OMSetRenderTargets(1, &rtv, FALSE, &dsv);
    const D3D12_VIEWPORT vp{0, 0, static_cast<float>(w), static_cast<float>(h), 0, 1};
    const D3D12_RECT sc{0, 0, static_cast<LONG>(w), static_cast<LONG>(h)};
    cmd->RSSetViewports(1, &vp);
    cmd->RSSetScissorRects(1, &sc);
    cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    cmd->DrawInstanced(segs * segs * 6, grid * grid, 0, 0);
    rt.result = &rt.out;
}

void GraphRuntime::write_history(ID3D12GraphicsCommandList* cmd, NodeRuntime& rt, const graph::ShaderMeta& meta, const Texture* input,
                                 const FrameInputs& in, std::uint32_t w, std::uint32_t h) {
    const ShaderLibrary::Entry& wr = shaders_.get(registry_.shader_dir() / "builtin" / "history_write.hlsl");
    if (!wr.pso) return;
    const int n = meta.history;
    const int cols = static_cast<int>(std::ceil(std::sqrt(static_cast<double>(n))));
    const int rows = (n + cols - 1) / cols;
    const auto tw = std::max<std::uint32_t>(16, static_cast<std::uint32_t>(std::lround(w * meta.history_scale)));
    const auto th = std::max<std::uint32_t>(16, static_cast<std::uint32_t>(std::lround(h * meta.history_scale)));
    if (gpu_.ensure_target(rt.history, tw * cols, th * rows, DXGI_FORMAT_R8G8B8A8_UNORM, L"vjjjj.node.history")) {
        rt.history_head = -1;
        rt.history_filled = 0;
        rt.history_tick = -1;
    }
    // Record at a fixed rate of engine time, so an effect looks the same at any frame rate (and
    // offline renders match). A jump back in time (reset) records immediately.
    const auto tick = static_cast<std::int64_t>(std::floor(in.time * graph::kHistoryRate));
    if (tick == rt.history_tick) return;
    rt.history_tick = tick;
    rt.history_head = (rt.history_head + 1) % n;
    rt.history_filled = std::min(rt.history_filled + 1, n);
    PassConstants c{};
    c.res[0] = static_cast<float>(tw);
    c.res[1] = static_cast<float>(th);
    c.res[2] = 1.0f / static_cast<float>(tw);
    c.res[3] = 1.0f / static_cast<float>(th);
    c.misc[1] = static_cast<float>(in.frame);
    std::array<const Texture*, kTableSize> table{};
    table[0] = input ? input : &gpu_.black();
    gpu_.transition(cmd, const_cast<Texture&>(*table[0]), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    gpu_.transition(cmd, rt.history, D3D12_RESOURCE_STATE_RENDER_TARGET);
    const auto x = static_cast<std::uint32_t>(rt.history_head % cols) * tw;
    const auto y = static_cast<std::uint32_t>(rt.history_head / cols) * th;
    gpu_.draw_fullscreen_rect(cmd, wr.pso.Get(), gpu_.rtv(rt.history), x, y, tw, th, gpu_.upload_constants(c), gpu_.bind_table(table));
    rt.history.needs_clear = false;
}

void GraphRuntime::run_compute2d(ID3D12GraphicsCommandList* cmd, NodeRuntime& rt, const ShaderLibrary::Entry& shader,
                                 const std::array<const Texture*, graph::kMaxInputs>& inputs, const FrameInputs& in,
                                 std::uint32_t w, std::uint32_t h) {
    if (!shader.compute_pso) return;
    const std::uint32_t count = w * h;
    if (!rt.particles.valid() || rt.particles.count != count) {
        gpu_.destroy(rt.particles);
        rt.particles = gpu_.create_structured(count, 4, L"vjjjj.node.compute2d");
        if (!rt.particles.valid()) return;
    }
    gpu_.ensure_target(rt.out, w, h, kCanvasFormat, L"vjjjj.node.out");
    PassConstants c;
    fill_constants(c, rt, shader.meta, in, w, h);
    const D3D12_GPU_VIRTUAL_ADDRESS cb = gpu_.upload_constants(c);
    std::array<const Texture*, kTableSize> table{};
    for (std::size_t i = 0; i < inputs.size(); ++i) {
        table[i] = inputs[i];
        if (inputs[i]) gpu_.transition(cmd, const_cast<Texture&>(*inputs[i]), D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE);
    }
    ID3D12DescriptorHeap* heaps[] = {gpu_.shader_heap()};
    cmd->SetDescriptorHeaps(1, heaps);
    gpu_.transition(cmd, rt.particles, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    cmd->SetComputeRootSignature(gpu_.root_signature_ex());
    cmd->SetPipelineState(shader.compute_pso.Get());
    cmd->SetComputeRootConstantBufferView(0, cb);
    cmd->SetComputeRootDescriptorTable(1, gpu_.bind_srvs_ex(table));
    cmd->SetComputeRootDescriptorTable(2, gpu_.bind_uav(rt.particles));
    const std::uint32_t lines = std::max(w, h);
    cmd->Dispatch((lines + 2047) / 2048, lines, 1);

    gpu_.transition(cmd, rt.particles, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    gpu_.transition(cmd, rt.out, D3D12_RESOURCE_STATE_RENDER_TARGET);
    const D3D12_CPU_DESCRIPTOR_HANDLE rtv = gpu_.rtv(rt.out);
    rt.out.needs_clear = false;
    cmd->SetGraphicsRootSignature(gpu_.root_signature_ex());
    cmd->SetPipelineState(shader.pso.Get());
    cmd->SetGraphicsRootConstantBufferView(0, cb);
    cmd->SetGraphicsRootDescriptorTable(1, gpu_.bind_srvs_ex(table, &rt.particles));
    cmd->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
    const D3D12_VIEWPORT vp{0, 0, static_cast<float>(w), static_cast<float>(h), 0, 1};
    const D3D12_RECT sc{0, 0, static_cast<LONG>(w), static_cast<LONG>(h)};
    cmd->RSSetViewports(1, &vp);
    cmd->RSSetScissorRects(1, &sc);
    cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    cmd->DrawInstanced(3, 1, 0, 0);
    rt.result = &rt.out;
}

// Simulation effects (ADR-046): `steps` simulation passes ping-pong between rt.state and rt.prev,
// then the display pass draws the picture from the newest state.
void GraphRuntime::run_state(ID3D12GraphicsCommandList* cmd, NodeRuntime& rt, const ShaderLibrary::Entry& shader,
                             const std::array<const Texture*, graph::kMaxInputs>& inputs, const FrameInputs& in, std::uint32_t w,
                             std::uint32_t h) {
    const graph::ShaderMeta& meta = shader.meta;
    const auto sw = std::max<std::uint32_t>(8, static_cast<std::uint32_t>(std::lround(w * meta.state_scale)));
    const auto sh = std::max<std::uint32_t>(8, static_cast<std::uint32_t>(std::lround(h * meta.state_scale)));
    gpu_.ensure_target(rt.state, sw, sh, kCanvasFormat, L"vjjjj.node.state");
    gpu_.ensure_target(rt.prev, sw, sh, kCanvasFormat, L"vjjjj.node.state2");
    gpu_.ensure_target(rt.out, w, h, kCanvasFormat, L"vjjjj.node.out");
    for (Texture* t : {&rt.state, &rt.prev}) {
        if (!t->needs_clear) continue;
        const float zero[4] = {0, 0, 0, 0};
        gpu_.transition(cmd, *t, D3D12_RESOURCE_STATE_RENDER_TARGET);
        cmd->ClearRenderTargetView(gpu_.rtv(*t), zero, 0, nullptr);
        t->needs_clear = false;
    }
    // Steps per 1/60 s of engine time, so the simulation runs at the same speed at any frame rate
    // (and offline renders match). Without a `steps` parameter: one step per frame.
    int steps = 1;
    if (auto it = rt.resolved.find("steps"); it != rt.resolved.end() && !it->second.is_string) {
        rt.state_accum += std::max(it->second.v[0], 0.0f) * std::max(in.delta, 0.0) * 60.0;
        steps = static_cast<int>(std::floor(rt.state_accum));
        rt.state_accum -= steps;
        if (steps > graph::kMaxStateSteps) {
            steps = graph::kMaxStateSteps; // a long frame: drop the rest instead of stalling
            rt.state_accum = 0.0;
        }
    }
    for (std::size_t i = 0; i < inputs.size(); ++i) {
        if (inputs[i]) gpu_.transition(cmd, const_cast<Texture&>(*inputs[i]), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    }
    std::array<const Texture*, kTableSize> table{};
    for (std::size_t i = 0; i < inputs.size(); ++i) table[i] = inputs[i];
    PassConstants c;
    fill_constants(c, rt, meta, in, sw, sh);
    for (int s = 0; s < steps; ++s) {
        c.misc[0] = static_cast<float>(s);
        c.misc[2] = 0.0f;
        table[6] = &rt.state;
        gpu_.transition(cmd, rt.state, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        gpu_.transition(cmd, rt.prev, D3D12_RESOURCE_STATE_RENDER_TARGET);
        gpu_.draw_fullscreen(cmd, shader.pso.Get(), gpu_.rtv(rt.prev), sw, sh, gpu_.upload_constants(c), gpu_.bind_table(table));
        std::swap(rt.state, rt.prev);
    }
    fill_constants(c, rt, meta, in, w, h);
    c.misc[2] = 1.0f;
    table[6] = &rt.state;
    gpu_.transition(cmd, rt.state, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    gpu_.transition(cmd, rt.out, D3D12_RESOURCE_STATE_RENDER_TARGET);
    gpu_.draw_fullscreen(cmd, shader.pso.Get(), gpu_.rtv(rt.out), w, h, gpu_.upload_constants(c), gpu_.bind_table(table));
    rt.out.needs_clear = false;
    rt.result = &rt.out;
}

void GraphRuntime::render_passes(ID3D12GraphicsCommandList* cmd, NodeRuntime& rt, const ShaderLibrary::Entry& shader,
                                 const std::array<const Texture*, graph::kMaxInputs>& inputs, const FrameInputs& in,
                                 std::uint32_t w, std::uint32_t h) {
    const graph::ShaderMeta& meta = shader.meta;
    const DXGI_FORMAT fmt = meta.rgba8 ? DXGI_FORMAT_R8G8B8A8_UNORM : kCanvasFormat;
    if (meta.feedback) {
        std::swap(rt.out, rt.prev); // prev now holds last frame's output
        gpu_.ensure_target(rt.prev, w, h, fmt, L"vjjjj.node.prev");
    }
    gpu_.ensure_target(rt.out, w, h, fmt, L"vjjjj.node.out");
    if (meta.passes > 1) gpu_.ensure_target(rt.pass_tmp[0], w, h, fmt, L"vjjjj.node.pass0");
    if (meta.passes > 2) gpu_.ensure_target(rt.pass_tmp[1], w, h, fmt, L"vjjjj.node.pass1");

    auto clear_if_new = [&](Texture& t) {
        if (!t.needs_clear) return;
        const float zero[4] = {0, 0, 0, 0};
        gpu_.transition(cmd, t, D3D12_RESOURCE_STATE_RENDER_TARGET);
        cmd->ClearRenderTargetView(gpu_.rtv(t), zero, 0, nullptr);
        t.needs_clear = false;
    };
    clear_if_new(rt.prev);
    clear_if_new(rt.out);

    PassConstants c{};
    c.res[0] = static_cast<float>(w);
    c.res[1] = static_cast<float>(h);
    c.res[2] = 1.0f / static_cast<float>(w);
    c.res[3] = 1.0f / static_cast<float>(h);
    c.time[0] = static_cast<float>(in.time);
    c.time[1] = static_cast<float>(in.delta);
    c.time[2] = static_cast<float>(in.beats);
    c.time[3] = in.bpm;
    if (in.audio) {
        c.audio[0] = in.audio->low;
        c.audio[1] = in.audio->mid;
        c.audio[2] = in.audio->high;
        c.audio[3] = in.audio->level;
    }
    c.misc[1] = static_cast<float>(in.frame);
    const bool history = meta.history > 0 && rt.history_head >= 0;
    if (history) {
        c.misc[2] = static_cast<float>(rt.history_head);
        c.misc[3] = static_cast<float>(rt.history_filled);
    }
    std::array<float, graph::kMaxParams * 4> packed{};
    graph::pack_params(meta, rt.resolved, packed);
    std::memcpy(c.params, packed.data(), sizeof(c.params));

    for (std::size_t i = 0; i < inputs.size(); ++i) {
        if (inputs[i]) gpu_.transition(cmd, const_cast<Texture&>(*inputs[i]), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    }
    if (meta.feedback) gpu_.transition(cmd, rt.prev, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    if (history) gpu_.transition(cmd, rt.history, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);

    const Texture* pass_in = nullptr;
    for (int p = 0; p < meta.passes; ++p) {
        Texture& target = p == meta.passes - 1 ? rt.out : rt.pass_tmp[p % 2];
        c.misc[0] = static_cast<float>(p);
        std::array<const Texture*, kTableSize> table{};
        for (std::size_t i = 0; i < inputs.size(); ++i) table[i] = inputs[i];
        table[6] = meta.feedback ? &rt.prev : (history ? &rt.history : nullptr);
        table[7] = pass_in;
        if (pass_in) gpu_.transition(cmd, const_cast<Texture&>(*pass_in), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        gpu_.transition(cmd, target, D3D12_RESOURCE_STATE_RENDER_TARGET);
        gpu_.draw_fullscreen(cmd, shader.pso.Get(), gpu_.rtv(target), w, h, gpu_.upload_constants(c), gpu_.bind_table(table));
        pass_in = &target;
    }
    rt.result = &rt.out;
}

void GraphRuntime::run_video_node(ID3D12GraphicsCommandList* cmd, const doc::Document& d, NodeRuntime& rt, const doc::Node& n,
                                  const FrameInputs& in) {
    const graph::NodeTypeDesc* desc = registry_.find(n.type);
    resolve_params(n, desc->meta, rt.resolved);
    if (in.cues) in.cues->apply(n.id, rt.resolved);
    if (in.flash) in.flash->apply(n.id, rt.resolved);
    if (in.timeline) control::apply_timeline(*in.timeline, n.id, rt.resolved);
    if (in.modulation) in.modulation->apply(d, n.id, rt.resolved, in.timeline);
    const std::string stored = rt.resolved["path"].s;
    const std::string path = doc::resolve_media_path(d, stored);

    if (!rt.video) {
        rt.video = std::make_unique<NodeRuntime::Video>();
        rt.video->device = &gpu_.device();
    }
    NodeRuntime::Video& v = *rt.video;
    if (path != v.path) {
        // Replace the decoder without waiting for the old thread: it is retired and joined later.
        auto fresh = std::make_unique<NodeRuntime::Video>();
        fresh->device = &gpu_.device();
        fresh->path = path;
        if (!path.empty()) fresh->decoder = std::make_unique<media::VideoDecoder>(path);
        if (v.decoder) v.decoder->request_stop();
        gpu_.destroy(v.frame);
        retired_videos_.push_back(std::move(rt.video));
        rt.video = std::move(fresh);
    }
    NodeRuntime::Video& vid = *rt.video;
    if (path.empty()) {
        rt.error = "no media file selected";
        return;
    }
    media::VideoDecoder& dec = *vid.decoder;
    const auto st = dec.state();
    if (st == media::VideoDecoder::State::Failed) {
        rt.error = dec.error();
        return;
    }
    if (st == media::VideoDecoder::State::Opening) return;

    if (!vid.upload[0]) {
        const media::VideoInfo& info = dec.info();
        vid.pitch = (static_cast<std::uint32_t>(info.width) * 4 + 255) & ~255u;
        std::array<media::FrameSlot, media::VideoDecoder::kSlots> slots{};
        D3D12_HEAP_PROPERTIES hp{.Type = D3D12_HEAP_TYPE_UPLOAD};
        D3D12_RESOURCE_DESC bd{};
        bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        bd.Width = static_cast<UINT64>(vid.pitch) * info.height;
        bd.Height = 1;
        bd.DepthOrArraySize = 1;
        bd.MipLevels = 1;
        bd.SampleDesc.Count = 1;
        bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        for (int i = 0; i < media::VideoDecoder::kSlots; ++i) {
            if (FAILED(gpu_.device().d3d()->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_GENERIC_READ,
                                                                    nullptr, IID_PPV_ARGS(&vid.upload[i])))) {
                rt.error = "cannot allocate video upload buffers";
                return;
            }
            void* p = nullptr;
            vid.upload[i]->Map(0, nullptr, &p);
            slots[i] = {static_cast<std::uint8_t*>(p), vid.pitch};
        }
        vid.frame = gpu_.create_sampled(static_cast<std::uint32_t>(info.width), static_cast<std::uint32_t>(info.height),
                                        DXGI_FORMAT_R8G8B8A8_UNORM, L"vjjjj.video.frame");
        rhi::Device* device = &gpu_.device();
        dec.attach_buffers(slots, [device] { return device->completed_value(); });
    }

    const bool play = rt.resolved["play"].v[0] > 0.5f;
    const float speed = std::max(0.0f, rt.resolved["speed"].v[0]);
    if (play) vid.position += in.delta * speed;
    dec.set_loop(rt.resolved["loop"].v[0] > 0.5f);
    dec.set_consumer_time(vid.position);
    if (auto slot = dec.pick(vid.position)) {
        gpu_.transition(cmd, vid.frame, D3D12_RESOURCE_STATE_COPY_DEST);
        D3D12_TEXTURE_COPY_LOCATION dst{.pResource = vid.frame.res.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
        dst.SubresourceIndex = 0;
        D3D12_TEXTURE_COPY_LOCATION src{.pResource = vid.upload[*slot].Get(), .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
        src.PlacedFootprint.Offset = 0;
        src.PlacedFootprint.Footprint = {DXGI_FORMAT_R8G8B8A8_UNORM, vid.frame.width, vid.frame.height, 1, vid.pitch};
        cmd->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
        dec.release_after(*slot, gpu_.device().next_signal_value());
        vid.has_frame = true;
    }
    if (!vid.has_frame) return;

    const ShaderLibrary::Entry& fit = shaders_.get(video_fit_path_);
    if (!fit.pso) {
        if (!fit.error.empty()) rt.error = "video_fit.hlsl: " + fit.error;
        return;
    }
    doc::ParamMap fit_params;
    fit_params["fit"] = rt.resolved["fit"];
    fit_params["opacity"] = rt.resolved["opacity"];
    std::swap(rt.resolved, fit_params);
    std::array<const Texture*, graph::kMaxInputs> inputs{&vid.frame};
    render_passes(cmd, rt, fit, inputs, in, d.settings.width, d.settings.height);
    std::swap(rt.resolved, fit_params);
}

void GraphRuntime::run_text_node(ID3D12GraphicsCommandList* cmd, const doc::Document& d, NodeRuntime& rt, const doc::Node& n,
                                 const FrameInputs& in) {
    const graph::NodeTypeDesc* desc = registry_.find(n.type);
    resolve_params(n, desc->meta, rt.resolved);
    if (in.cues) in.cues->apply(n.id, rt.resolved);
    if (in.flash) in.flash->apply(n.id, rt.resolved);
    if (in.timeline) control::apply_timeline(*in.timeline, n.id, rt.resolved);
    if (in.modulation) in.modulation->apply(d, n.id, rt.resolved, in.timeline);
    const std::uint32_t w = d.settings.width, h = d.settings.height;

    if (!rt.text || rt.text->image.width != w || rt.text->image.height != h) {
        if (rt.text) retire_text(rt);
        auto t = std::make_unique<NodeRuntime::TextState>();
        t->device = &gpu_.device();
        t->pitch = (w * 4 + 255) & ~255u;
        std::array<media::TextRasterizer::Slot, media::TextRasterizer::kSlots> slots{};
        D3D12_HEAP_PROPERTIES hp{.Type = D3D12_HEAP_TYPE_UPLOAD};
        D3D12_RESOURCE_DESC bd{};
        bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        bd.Width = static_cast<UINT64>(t->pitch) * h;
        bd.Height = 1;
        bd.DepthOrArraySize = 1;
        bd.MipLevels = 1;
        bd.SampleDesc.Count = 1;
        bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        for (int i = 0; i < media::TextRasterizer::kSlots; ++i) {
            if (FAILED(gpu_.device().d3d()->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_GENERIC_READ,
                                                                    nullptr, IID_PPV_ARGS(&t->upload[i])))) {
                rt.error = "cannot allocate text upload buffers";
                return;
            }
            void* p = nullptr;
            t->upload[i]->Map(0, nullptr, &p);
            slots[i] = {static_cast<std::uint8_t*>(p), t->pitch};
        }
        t->image = gpu_.create_sampled(w, h, DXGI_FORMAT_B8G8R8A8_UNORM, L"vjjjj.text.image");
        rhi::Device* device = &gpu_.device();
        t->raster = std::make_unique<media::TextRasterizer>(w, h, slots, [device] { return device->completed_value(); });
        rt.text = std::move(t);
    }
    NodeRuntime::TextState& ts = *rt.text;
    media::TextStyle style;
    style.text = rt.resolved["text"].s;
    style.font = rt.resolved["font"].s;
    style.size = rt.resolved["size"].v[0] * static_cast<float>(h) / 1080.0f; // size is in 1080p pixels
    style.bold = rt.resolved["bold"].v[0] > 0.5f;
    style.italic = rt.resolved["italic"].v[0] > 0.5f;
    style.align = static_cast<int>(rt.resolved["align"].v[0] + 0.5f);
    style.wrap = rt.resolved["wrap"].v[0];
    if (!ts.has_request || !(style == ts.requested)) {
        if (ts.raster->request(style)) {
            ts.requested = style;
            ts.has_request = true;
        }
    }
    if (auto slot = ts.raster->take()) {
        gpu_.transition(cmd, ts.image, D3D12_RESOURCE_STATE_COPY_DEST);
        D3D12_TEXTURE_COPY_LOCATION dst{.pResource = ts.image.res.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
        dst.SubresourceIndex = 0;
        D3D12_TEXTURE_COPY_LOCATION src{.pResource = ts.upload[*slot].Get(), .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
        src.PlacedFootprint.Offset = 0;
        src.PlacedFootprint.Footprint = {DXGI_FORMAT_B8G8R8A8_UNORM, w, h, 1, ts.pitch};
        cmd->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
        ts.raster->release_after(*slot, gpu_.device().next_signal_value());
        ts.has_image = true;
    }
    if (const std::string err = ts.raster->error(); !err.empty()) rt.error = err;
    if (!ts.has_image) return;

    const ShaderLibrary::Entry& compose = shaders_.get(text_compose_path_);
    if (!compose.pso) return;
    doc::ParamMap cp;
    for (const char* k : {"color", "position", "scale", "rotation", "background"}) cp[k] = rt.resolved[k];
    std::swap(rt.resolved, cp);
    std::array<const Texture*, graph::kMaxInputs> inputs{&ts.image};
    render_passes(cmd, rt, compose, inputs, in, w, h);
    std::swap(rt.resolved, cp);
}

void GraphRuntime::retire_text(NodeRuntime& rt) {
    if (!rt.text) return;
    if (rt.text->raster) rt.text->raster->request_stop();
    gpu_.destroy(rt.text->image);
    retired_text_.push_back(std::move(rt.text));
}

void GraphRuntime::retire_video(std::unique_ptr<NodeRuntime::Video> v) {
    if (!v) return;
    if (v->decoder) v->decoder->request_stop();
    gpu_.destroy(v->frame);
    retired_videos_.push_back(std::move(v));
}

bool GraphRuntime::pump_video(ID3D12GraphicsCommandList* cmd, NodeRuntime::Video& vid, std::string& error) {
    if (!vid.decoder) return false;
    media::VideoDecoder& dec = *vid.decoder;
    const auto st = dec.state();
    if (st == media::VideoDecoder::State::Failed) {
        error = dec.error();
        return false;
    }
    if (st == media::VideoDecoder::State::Opening) return true;
    if (!vid.upload[0]) {
        const media::VideoInfo& info = dec.info();
        vid.pitch = (static_cast<std::uint32_t>(info.width) * 4 + 255) & ~255u;
        std::array<media::FrameSlot, media::VideoDecoder::kSlots> slots{};
        D3D12_HEAP_PROPERTIES hp{.Type = D3D12_HEAP_TYPE_UPLOAD};
        D3D12_RESOURCE_DESC bd{};
        bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        bd.Width = static_cast<UINT64>(vid.pitch) * info.height;
        bd.Height = 1;
        bd.DepthOrArraySize = 1;
        bd.MipLevels = 1;
        bd.SampleDesc.Count = 1;
        bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        for (int i = 0; i < media::VideoDecoder::kSlots; ++i) {
            if (FAILED(gpu_.device().d3d()->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_GENERIC_READ,
                                                                    nullptr, IID_PPV_ARGS(&vid.upload[i])))) {
                error = "cannot allocate video upload buffers";
                return false;
            }
            void* p = nullptr;
            vid.upload[i]->Map(0, nullptr, &p);
            slots[i] = {static_cast<std::uint8_t*>(p), vid.pitch};
        }
        vid.frame = gpu_.create_sampled(static_cast<std::uint32_t>(info.width), static_cast<std::uint32_t>(info.height),
                                        DXGI_FORMAT_R8G8B8A8_UNORM, L"vjjjj.video.frame");
        rhi::Device* device = &gpu_.device();
        dec.attach_buffers(slots, [device] { return device->completed_value(); });
    }
    dec.set_consumer_time(vid.position);
    if (auto slot = dec.pick(vid.position)) {
        gpu_.transition(cmd, vid.frame, D3D12_RESOURCE_STATE_COPY_DEST);
        D3D12_TEXTURE_COPY_LOCATION dst{.pResource = vid.frame.res.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
        dst.SubresourceIndex = 0;
        D3D12_TEXTURE_COPY_LOCATION src{.pResource = vid.upload[*slot].Get(), .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
        src.PlacedFootprint.Offset = 0;
        src.PlacedFootprint.Footprint = {DXGI_FORMAT_R8G8B8A8_UNORM, vid.frame.width, vid.frame.height, 1, vid.pitch};
        cmd->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
        dec.release_after(*slot, gpu_.device().next_signal_value());
        vid.has_frame = true;
    }
    return true;
}

void GraphRuntime::run_deck_node(ID3D12GraphicsCommandList* cmd, const doc::Document& d, NodeRuntime& rt, const doc::Node& n,
                                 const FrameInputs& in) {
    const graph::NodeTypeDesc* desc = registry_.find(n.type);
    resolve_params(n, desc->meta, rt.resolved);
    if (in.cues) in.cues->apply(n.id, rt.resolved);
    if (in.flash) in.flash->apply(n.id, rt.resolved);
    if (in.timeline) control::apply_timeline(*in.timeline, n.id, rt.resolved);
    if (in.modulation) in.modulation->apply(d, n.id, rt.resolved, in.timeline);
    if (!rt.deck) rt.deck = std::make_unique<NodeRuntime::Deck>();
    NodeRuntime::Deck& deck = *rt.deck;

    // Clip list (paths resolved against the project) and the requested clip.
    int count = 0;
    while (n.params.count("clip." + std::to_string(count))) ++count;
    auto clip_path = [&](int i) -> std::string {
        if (i < 0 || i >= count) return {};
        return doc::resolve_media_path(d, n.params.at("clip." + std::to_string(i)).s);
    };
    if (count == 0) rt.error = "no clips: add videos or images in the Clips panel";
    const int target = count > 0 ? std::clamp(static_cast<int>(std::lround(rt.resolved["active"].v[0])), 0, count - 1) : -1;
    const std::string target_path = clip_path(target);
    float trigger = 0.0f;
    if (auto it = n.params.find("trigger"); it != n.params.end()) trigger = it->second.v[0];
    const bool retrigger = trigger != deck.trigger;
    deck.trigger = trigger;

    const std::string pending_path = deck.next ? deck.next->path : deck.current ? deck.current->path : std::string();
    const int pending_index = deck.next ? deck.next_index : deck.current_index;
    if (target >= 0 && (target != pending_index || target_path != pending_path || retrigger) && target_path != deck.failed) {
        retire_video(std::move(deck.next));
        auto v = std::make_unique<NodeRuntime::Video>();
        v->device = &gpu_.device();
        v->path = target_path;
        v->decoder = std::make_unique<media::VideoDecoder>(target_path);
        deck.next = std::move(v);
        deck.next_index = target;
        deck.fading = false;
        const int launch = static_cast<int>(std::lround(rt.resolved["launch"].v[0]));
        const double q = launch == 1 ? 1.0 : launch == 2 ? 4.0 : 0.0;
        deck.launch_beat = q > 0.0 ? std::ceil(in.beats / q - 1e-9) * q : in.beats;
        if (!deck.current) deck.launch_beat = in.beats; // nothing playing yet: start right away
    }

    const bool play = rt.resolved["play"].v[0] > 0.5f;
    const bool loop = rt.resolved["loop"].v[0] > 0.5f;
    const double step = play ? in.delta * std::max(0.0f, rt.resolved["speed"].v[0]) : 0.0;
    if (deck.current) {
        deck.current->decoder->set_loop(loop);
        deck.current->position += step;
        std::string err;
        if (!pump_video(cmd, *deck.current, err)) rt.error = err;
    }
    if (deck.next) {
        deck.next->decoder->set_loop(loop);
        if (deck.fading) deck.next->position += step;
        std::string err;
        if (!pump_video(cmd, *deck.next, err)) {
            rt.error = "clip " + std::to_string(deck.next_index + 1) + ": " + err;
            deck.failed = deck.next->path; // keep playing the old clip; do not retry every frame
            retire_video(std::move(deck.next));
            deck.next_index = -1;
        } else if (!deck.fading && deck.next->has_frame && in.beats >= deck.launch_beat) {
            deck.fading = true;
            deck.fade_start = in.beats;
        }
    }
    const int mode = static_cast<int>(std::lround(rt.resolved["transition"].v[0]));
    const double duration = mode == 0 ? 0.0 : std::max(0.0f, rt.resolved["duration"].v[0]);
    double progress = 0.0;
    if (deck.next && deck.fading) {
        progress = duration > 0.0 ? (in.beats - deck.fade_start) / duration : 1.0;
        if (progress >= 1.0 || !deck.current) {
            retire_video(std::move(deck.current));
            deck.current = std::move(deck.next);
            deck.current_index = deck.next_index;
            deck.next_index = -1;
            deck.fading = false;
            progress = 0.0;
        }
    }
    if (target_path != deck.failed) deck.failed.clear();
    rt.deck_playing = deck.current ? deck.current_index : -1;
    rt.deck_pending = deck.next ? deck.next_index : -1;
    rt.deck_progress = static_cast<float>(std::clamp(progress, 0.0, 1.0));
    rt.deck_position = deck.current ? deck.current->position : 0.0;

    const bool has_a = deck.current && deck.current->has_frame;
    const bool has_b = deck.next && deck.fading && deck.next->has_frame;
    if (!has_a && !has_b) return; // black until the first frame arrives

    const ShaderLibrary::Entry& mix = shaders_.get(deck_mix_path_);
    if (!mix.pso) {
        if (!mix.error.empty()) rt.error = "deck_mix.hlsl: " + mix.error;
        return;
    }
    doc::ParamMap p;
    p["fit"] = rt.resolved["fit"];
    p["opacity"] = rt.resolved["opacity"];
    p["progress"] = doc::Value::number(static_cast<float>(std::clamp(progress, 0.0, 1.0)));
    p["mode"] = doc::Value::number(static_cast<float>(mode));
    p["has_a"] = doc::Value::number(has_a ? 1.0f : 0.0f);
    p["has_b"] = doc::Value::number(has_b ? 1.0f : 0.0f);
    p["wipe"] = rt.resolved["wipe"];
    p["softness"] = rt.resolved["wipe_softness"];
    std::swap(rt.resolved, p);
    std::array<const Texture*, graph::kMaxInputs> inputs{has_a ? &deck.current->frame : &gpu_.black(),
                                                         has_b ? &deck.next->frame : &gpu_.black()};
    render_passes(cmd, rt, mix, inputs, in, d.settings.width, d.settings.height);
    std::swap(rt.resolved, p);
}

void GraphRuntime::retire(NodeRuntime& rt) {
    retire_text(rt);
    if (rt.deck) {
        retire_video(std::move(rt.deck->current));
        retire_video(std::move(rt.deck->next));
        rt.deck.reset();
    }
    gpu_.destroy(rt.particles);
    gpu_.destroy(rt.depth);
    gpu_.destroy(rt.out);
    gpu_.destroy(rt.prev);
    gpu_.destroy(rt.history);
    rt.history_head = -1;
    rt.history_filled = 0;
    rt.history_tick = -1;
    gpu_.destroy(rt.pass_tmp[0]);
    gpu_.destroy(rt.pass_tmp[1]);
    gpu_.destroy(rt.wet);
    gpu_.destroy(rt.state);
    rt.state_accum = 0.0;
    if (rt.video) {
        if (rt.video->decoder) rt.video->decoder->request_stop();
        gpu_.destroy(rt.video->frame);
        retired_videos_.push_back(std::move(rt.video));
    }
    rt.result = nullptr;
}

void GraphRuntime::collect_retired_videos() {
    std::erase_if(retired_text_, [](const std::unique_ptr<NodeRuntime::TextState>& t) { return !t->raster || t->raster->finished(); });
    std::erase_if(retired_videos_, [](const std::unique_ptr<NodeRuntime::Video>& v) {
        return !v->decoder || v->decoder->finished(); // destroying a finished decoder does not block
    });
}

Texture& GraphRuntime::output() {
    return output_ ? const_cast<Texture&>(*output_) : gpu_.black();
}

const Texture* GraphRuntime::node_result(doc::ObjectId id) const {
    auto it = nodes_.find(id);
    return it == nodes_.end() ? nullptr : it->second.result;
}

const NodeRuntime* GraphRuntime::node(doc::ObjectId id) const {
    auto it = nodes_.find(id);
    return it == nodes_.end() ? nullptr : &it->second;
}

VideoStatus GraphRuntime::video_status(doc::ObjectId id) const {
    VideoStatus s;
    auto it = nodes_.find(id);
    if (it == nodes_.end() || !it->second.video || !it->second.video->decoder) return s;
    const media::VideoDecoder& dec = *it->second.video->decoder;
    s.active = true;
    switch (dec.state()) {
    case media::VideoDecoder::State::Opening: s.state = "opening"; break;
    case media::VideoDecoder::State::WaitingForBuffers: s.state = "starting"; break;
    case media::VideoDecoder::State::Running: s.state = "playing"; break;
    case media::VideoDecoder::State::Ended: s.state = "ended"; break;
    case media::VideoDecoder::State::Failed: s.state = "failed"; break;
    }
    if (dec.state() != media::VideoDecoder::State::Opening && dec.state() != media::VideoDecoder::State::Failed) {
        s.width = dec.info().width;
        s.height = dec.info().height;
        s.fps = dec.info().fps;
        s.duration = dec.info().duration;
        s.codec = dec.info().codec;
    }
    s.position = it->second.video->position;
    s.decoded = dec.frames_decoded();
    s.skipped = dec.frames_skipped();
    return s;
}

} // namespace vjjjj::engine
