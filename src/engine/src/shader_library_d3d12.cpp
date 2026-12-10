// Shader library, Direct3D 12 part: DXIL objects and pipeline state objects.
#include "vjjjj/engine/shader_library.hpp"

#include <cstring>

namespace vjjjj::engine {

namespace {

constexpr const char* kVertexShader = R"(
struct VSOut { float4 pos : SV_Position; float2 uv : TEXCOORD0; };
VSOut main(uint id : SV_VertexID) {
    VSOut o;
    o.uv = float2((id << 1) & 2, id & 2);
    o.pos = float4(o.uv * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
    return o;
}
)";

} // namespace

struct ShaderLibrary::Backend {
    ID3D12Device* d3d = nullptr;
    ID3D12RootSignature* root_sig = nullptr;
    ID3D12RootSignature* root_sig_ex = nullptr;
    std::vector<std::uint8_t> vs; // full-screen triangle for "pixel" pipelines
};

ShaderLibrary::ShaderLibrary() = default;

ShaderLibrary::~ShaderLibrary() {
    shutdown();
}

std::vector<std::wstring> ShaderLibrary::backend_args() {
    return {L"-HV", L"2021", L"-O3", L"-Qstrip_debug", L"-Qstrip_reflect"};
}

bool ShaderLibrary::object_valid(const std::vector<std::uint8_t>& object) {
    return object.size() > 32 && std::memcmp(object.data(), "DXBC", 4) == 0; // DXIL container
}

const char* ShaderLibrary::object_extension() {
    return "dxil";
}

bool ShaderLibrary::init_backend(GpuContext& gpu, std::string& error) {
    backend_ = std::make_unique<Backend>();
    backend_->d3d = device_->d3d();
    backend_->root_sig = gpu.root_signature();
    backend_->root_sig_ex = gpu.root_signature_ex();
    backend_->vs = compile_sync(kVertexShader, L"vs_6_0", error);
    if (backend_->vs.empty()) {
        error = "full-screen vertex shader: " + error;
        return false;
    }
    return true;
}

namespace {

Pipeline create_pso(ID3D12Device* d3d, ID3D12RootSignature* root_sig, const std::vector<std::uint8_t>& vs,
                    const std::vector<std::uint8_t>& ps, bool rgba8, std::string& error) {
    D3D12_GRAPHICS_PIPELINE_STATE_DESC d{};
    d.pRootSignature = root_sig;
    d.VS = {vs.data(), vs.size()};
    d.PS = {ps.data(), ps.size()};
    d.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    d.SampleMask = UINT_MAX;
    d.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    d.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    d.RasterizerState.DepthClipEnable = TRUE;
    d.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    d.NumRenderTargets = 1;
    d.RTVFormats[0] = rgba8 ? kRgba8Format : kCanvasFormat;
    d.SampleDesc.Count = 1;
    Pipeline pso;
    if (HRESULT hr = d3d->CreateGraphicsPipelineState(&d, IID_PPV_ARGS(&pso)); FAILED(hr)) {
        error = "pipeline creation failed: " + rhi::hresult_to_string(hr);
        return nullptr;
    }
    return pso;
}

Pipeline create_pso_ex(ID3D12Device* d3d, ID3D12RootSignature* root_sig_ex, const std::vector<std::uint8_t>& vs,
                       const std::vector<std::uint8_t>& ps, bool additive, bool depth, std::string& error) {
    D3D12_GRAPHICS_PIPELINE_STATE_DESC d{};
    d.pRootSignature = root_sig_ex;
    d.VS = {vs.data(), vs.size()};
    d.PS = {ps.data(), ps.size()};
    auto& rt = d.BlendState.RenderTarget[0];
    rt.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    if (additive) {
        rt.BlendEnable = TRUE;
        rt.SrcBlend = rt.DestBlend = D3D12_BLEND_ONE;
        rt.BlendOp = D3D12_BLEND_OP_ADD;
        rt.SrcBlendAlpha = rt.DestBlendAlpha = D3D12_BLEND_ONE;
        rt.BlendOpAlpha = D3D12_BLEND_OP_ADD;
    }
    d.SampleMask = UINT_MAX;
    d.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    d.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    d.RasterizerState.DepthClipEnable = TRUE;
    if (depth) {
        d.DepthStencilState.DepthEnable = TRUE;
        d.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
        d.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS;
        d.DSVFormat = DXGI_FORMAT_D32_FLOAT;
    }
    d.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    d.NumRenderTargets = 1;
    d.RTVFormats[0] = kCanvasFormat;
    d.SampleDesc.Count = 1;
    Pipeline pso;
    if (HRESULT hr = d3d->CreateGraphicsPipelineState(&d, IID_PPV_ARGS(&pso)); FAILED(hr)) {
        error = "pipeline creation failed: " + rhi::hresult_to_string(hr);
        return nullptr;
    }
    return pso;
}

Pipeline create_compute(ID3D12Device* d3d, ID3D12RootSignature* root_sig_ex, const std::vector<std::uint8_t>& cs, std::string& error) {
    D3D12_COMPUTE_PIPELINE_STATE_DESC cd{};
    cd.pRootSignature = root_sig_ex;
    cd.CS = {cs.data(), cs.size()};
    Pipeline pso;
    if (HRESULT hr = d3d->CreateComputePipelineState(&cd, IID_PPV_ARGS(&pso)); FAILED(hr)) {
        error = "compute pipeline creation failed: " + rhi::hresult_to_string(hr);
        return nullptr;
    }
    return pso;
}

} // namespace

bool ShaderLibrary::build_pipelines(ShaderBuild& b, const graph::ShaderMeta& meta, const std::string& full, std::string& err) {
    const Backend& k = *backend_;
    if (meta.pipeline == "pixel") {
        const auto ps = compile_sync(full, L"ps_6_0", err);
        if (ps.empty()) return false;
        b.pso = create_pso(k.d3d, k.root_sig, k.vs, ps, meta.rgba8, err);
        return b.pso != nullptr;
    }
    if (meta.pipeline == "compute2d") {
        const auto vs = compile_sync(full, L"vs_6_0", err, L"vs_main");
        const auto ps = vs.empty() ? std::vector<std::uint8_t>{} : compile_sync(full, L"ps_6_0", err);
        const auto cs = ps.empty() ? std::vector<std::uint8_t>{} : compile_sync(full, L"cs_6_0", err, L"cs_main");
        if (cs.empty()) return false;
        b.pso = create_pso_ex(k.d3d, k.root_sig_ex, vs, ps, /*additive*/ false, /*depth*/ false, err);
        if (!b.pso) return false;
        b.compute_pso = create_compute(k.d3d, k.root_sig_ex, cs, err);
        return b.compute_pso != nullptr;
    }
    // "particles" and "mesh"
    const auto vs = compile_sync(full, L"vs_6_0", err, L"vs_main");
    const auto ps = vs.empty() ? std::vector<std::uint8_t>{} : compile_sync(full, L"ps_6_0", err, L"ps_main");
    if (vs.empty() || ps.empty()) return false;
    const bool particles = meta.pipeline == "particles";
    b.pso = create_pso_ex(k.d3d, k.root_sig_ex, vs, ps, /*additive*/ particles, /*depth*/ !particles, err);
    if (!b.pso) return false;
    if (particles) {
        const auto cs = compile_sync(full, L"cs_6_0", err, L"cs_main");
        if (cs.empty()) return false;
        b.compute_pso = create_compute(k.d3d, k.root_sig_ex, cs, err);
        return b.compute_pso != nullptr;
    }
    return true;
}

} // namespace vjjjj::engine
