#include "vjjjj/engine/shader_library.hpp"

#include "vjjjj/core/log.hpp"
#include "vjjjj/engine/gpu_context.hpp"

#include <iterator>
#include <cwchar>
#include <cstring>
#include <format>
#include <windows.h>
#include <dxcapi.h>

#include <chrono>
#include <fstream>
#include <sstream>

namespace vjjjj::engine {
namespace fs = std::filesystem;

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

std::string read_file(const fs::path& p, bool& ok) {
    std::ifstream f(p, std::ios::binary);
    ok = static_cast<bool>(f);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

fs::file_time_type mtime(const fs::path& p) {
    std::error_code ec;
    const auto t = fs::last_write_time(p, ec);
    return ec ? fs::file_time_type::min() : t;
}

} // namespace

std::uint64_t path_key(const fs::path& p) {
    std::error_code ec;
    fs::path c = fs::weakly_canonical(p, ec);
    std::wstring s = (ec ? p : c).wstring();
    for (auto& ch : s) ch = static_cast<wchar_t>(towlower(ch));
    std::uint64_t h = 1469598103934665603ULL;
    for (wchar_t ch : s) h = (h ^ static_cast<std::uint64_t>(ch)) * 1099511628211ULL;
    return h | 1;
}

ShaderLibrary::~ShaderLibrary() {
    shutdown();
}

bool ShaderLibrary::init(rhi::Device& device, ID3D12RootSignature* root_sig, ID3D12RootSignature* root_sig_ex, std::string& error) {
    device_ = &device;
    root_sig_ = root_sig;
    root_sig_ex_ = root_sig_ex;
    HMODULE m = LoadLibraryW(L"dxcompiler.dll");
    if (!m) {
        error = "dxcompiler.dll not found next to the executable";
        return false;
    }
    dxc_module_ = m;
    create_instance_ = reinterpret_cast<void*>(GetProcAddress(m, "DxcCreateInstance"));
    if (!create_instance_) {
        error = "DxcCreateInstance missing in dxcompiler.dll";
        return false;
    }
    {
        // Identify the compiler build: a different dxcompiler.dll must not reuse cached DXIL.
        wchar_t dll[MAX_PATH] = {};
        GetModuleFileNameW(m, dll, MAX_PATH);
        WIN32_FILE_ATTRIBUTE_DATA fa{};
        if (GetFileAttributesExW(dll, GetFileExInfoStandard, &fa)) {
            compiler_id_ = (static_cast<std::uint64_t>(fa.nFileSizeHigh) << 32 | fa.nFileSizeLow) ^
                           (static_cast<std::uint64_t>(fa.ftLastWriteTime.dwHighDateTime) << 32 | fa.ftLastWriteTime.dwLowDateTime) * 31;
        }
    }
    if (!cache_dir_.empty()) {
        std::error_code ec;
        fs::create_directories(cache_dir_, ec);
        if (ec) cache_dir_.clear(); // no cache rather than failing
    }
    vs_ = compile_sync(kVertexShader, L"vs_6_0", error);
    if (vs_.empty()) {
        error = "full-screen vertex shader: " + error;
        return false;
    }
    running_.store(true);
    worker_ = std::thread([this] { worker_main(); });
    return true;
}

void ShaderLibrary::shutdown() {
    if (running_.exchange(false)) {
        wake_.notify_all();
        worker_.join();
        if (!cache_dir_.empty()) VJ_LOG_INFO("shader cache: {} hits, {} compiled", cache_hits(), cache_misses());
    }
    while (auto r = requests_.try_pop()) delete *r;
    while (auto r = results_.try_pop()) delete *r;
}

std::vector<std::uint8_t> ShaderLibrary::compile_sync(const std::string& source, const wchar_t* target, std::string& error,
                                                      const wchar_t* entry) {
    const wchar_t* args[] = {L"-E", entry, L"-T", target, L"-HV", L"2021", L"-O3", L"-Qstrip_debug", L"-Qstrip_reflect"};
    // --- disk cache lookup (worker thread or start-up; never the render thread) ---
    fs::path cache_file;
    if (!cache_dir_.empty()) {
        std::uint64_t h = 1469598103934665603ULL ^ compiler_id_;
        auto mix = [&h](const void* p, std::size_t n) {
            const auto* b = static_cast<const unsigned char*>(p);
            for (std::size_t i = 0; i < n; ++i) h = (h ^ b[i]) * 1099511628211ULL;
        };
        mix(source.data(), source.size());
        for (const wchar_t* a : args) {
            mix(a, std::wcslen(a) * sizeof(wchar_t));
            mix("|", 1);
        }
        cache_file = cache_dir_ / std::format("{:016x}.dxil", h);
        std::ifstream in(cache_file, std::ios::binary);
        if (in) {
            std::vector<std::uint8_t> blob((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            // a DXIL container starts with "DXBC"; anything else (a torn write) is recompiled
            if (blob.size() > 32 && std::memcmp(blob.data(), "DXBC", 4) == 0) {
                cache_hits_.fetch_add(1, std::memory_order_relaxed);
                return blob;
            }
        }
        cache_misses_.fetch_add(1, std::memory_order_relaxed);
    }
    auto create = reinterpret_cast<DxcCreateInstanceProc>(create_instance_);
    ComPtr<IDxcCompiler3> compiler;
    ComPtr<IDxcUtils> utils;
    if (!create || FAILED(create(CLSID_DxcCompiler, IID_PPV_ARGS(&compiler))) || FAILED(create(CLSID_DxcUtils, IID_PPV_ARGS(&utils)))) {
        error = "cannot create DXC instance";
        return {};
    }
    DxcBuffer buf{source.data(), source.size(), DXC_CP_UTF8};
    ComPtr<IDxcResult> result;
    if (FAILED(compiler->Compile(&buf, args, static_cast<UINT32>(std::size(args)), nullptr, IID_PPV_ARGS(&result)))) {
        error = "DXC Compile call failed";
        return {};
    }
    HRESULT status = E_FAIL;
    result->GetStatus(&status);
    ComPtr<IDxcBlobUtf8> errors;
    result->GetOutput(DXC_OUT_ERRORS, IID_PPV_ARGS(&errors), nullptr);
    if (FAILED(status)) {
        error = errors && errors->GetStringLength() ? std::string(errors->GetStringPointer(), errors->GetStringLength()) : "compile failed";
        return {};
    }
    ComPtr<IDxcBlob> obj;
    result->GetOutput(DXC_OUT_OBJECT, IID_PPV_ARGS(&obj), nullptr);
    if (!obj) {
        error = "no DXIL produced";
        return {};
    }
    const auto* p = static_cast<const std::uint8_t*>(obj->GetBufferPointer());
    std::vector<std::uint8_t> dxil(p, p + obj->GetBufferSize());
    if (!cache_file.empty()) {
        // write to a temporary name, then rename: a reader never sees a half-written file
        fs::path tmp = cache_file;
        tmp += std::format(".{}.tmp", GetCurrentThreadId());
        {
            std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
            out.write(reinterpret_cast<const char*>(dxil.data()), static_cast<std::streamsize>(dxil.size()));
        }
        std::error_code ec;
        fs::rename(tmp, cache_file, ec);
        if (ec) fs::remove(tmp, ec);
    }
    return dxil;
}

ComPtr<ID3D12PipelineState> ShaderLibrary::create_pso(const std::vector<std::uint8_t>& ps, bool rgba8, std::string& error) {
    D3D12_GRAPHICS_PIPELINE_STATE_DESC d{};
    d.pRootSignature = root_sig_;
    d.VS = {vs_.data(), vs_.size()};
    d.PS = {ps.data(), ps.size()};
    d.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    d.SampleMask = UINT_MAX;
    d.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    d.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    d.RasterizerState.DepthClipEnable = TRUE;
    d.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    d.NumRenderTargets = 1;
    d.RTVFormats[0] = rgba8 ? DXGI_FORMAT_R8G8B8A8_UNORM : kCanvasFormat;
    d.SampleDesc.Count = 1;
    ComPtr<ID3D12PipelineState> pso;
    if (HRESULT hr = device_->d3d()->CreateGraphicsPipelineState(&d, IID_PPV_ARGS(&pso)); FAILED(hr)) {
        error = "pipeline creation failed: " + rhi::hresult_to_string(hr);
        return nullptr;
    }
    return pso;
}

ComPtr<ID3D12PipelineState> ShaderLibrary::create_pso_ex(const std::vector<std::uint8_t>& vs, const std::vector<std::uint8_t>& ps,
                                                         bool additive, bool depth, std::string& error) {
    D3D12_GRAPHICS_PIPELINE_STATE_DESC d{};
    d.pRootSignature = root_sig_ex_;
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
    ComPtr<ID3D12PipelineState> pso;
    if (HRESULT hr = device_->d3d()->CreateGraphicsPipelineState(&d, IID_PPV_ARGS(&pso)); FAILED(hr)) {
        error = "pipeline creation failed: " + rhi::hresult_to_string(hr);
        return nullptr;
    }
    return pso;
}

std::unique_ptr<ShaderBuild> ShaderLibrary::build(std::uint64_t key, const fs::path& path) {
    auto b = std::make_unique<ShaderBuild>();
    b->key = key;
    bool ok = false;
    const std::string source = read_file(path, ok);
    if (!ok) {
        b->error = "cannot read " + path.string();
        return b;
    }
    auto meta = graph::parse_shader_meta(source);
    if (!meta) {
        b->error = meta.error();
        return b;
    }
    // Shared HLSL library: shaders/lib, found next to or one level above the shader's folder.
    const auto expanded = graph::expand_includes(source, {path.parent_path() / "lib", path.parent_path().parent_path() / "lib"},
                                                 path.filename().string());
    if (!expanded) {
        b->error = expanded.error();
        return b;
    }
    const std::string full = graph::build_shader_source(*meta, *expanded, path.filename().string());
    std::string err;
    const auto t0 = std::chrono::steady_clock::now();
    if (meta->pipeline == "compute2d") {
        const auto vs = compile_sync(full, L"vs_6_0", err, L"vs_main");
        const auto ps = vs.empty() ? std::vector<std::uint8_t>{} : compile_sync(full, L"ps_6_0", err);
        const auto cs = ps.empty() ? std::vector<std::uint8_t>{} : compile_sync(full, L"cs_6_0", err, L"cs_main");
        if (cs.empty()) {
            b->error = err;
            return b;
        }
        b->pso = create_pso_ex(vs, ps, /*additive*/ false, /*depth*/ false, err);
        if (b->pso) {
            D3D12_COMPUTE_PIPELINE_STATE_DESC cd{};
            cd.pRootSignature = root_sig_ex_;
            cd.CS = {cs.data(), cs.size()};
            if (HRESULT hr = device_->d3d()->CreateComputePipelineState(&cd, IID_PPV_ARGS(&b->compute_pso)); FAILED(hr)) {
                err = "compute pipeline creation failed: " + rhi::hresult_to_string(hr);
                b->pso.Reset();
            }
        }
    } else if (meta->pipeline == "pixel") {
        const auto dxil = compile_sync(full, L"ps_6_0", err);
        if (dxil.empty()) {
            b->error = err;
            return b;
        }
        b->pso = create_pso(dxil, meta->rgba8, err);
    } else {
        const auto vs = compile_sync(full, L"vs_6_0", err, L"vs_main");
        const auto ps = vs.empty() ? std::vector<std::uint8_t>{} : compile_sync(full, L"ps_6_0", err, L"ps_main");
        if (vs.empty() || ps.empty()) {
            b->error = err;
            return b;
        }
        const bool particles = meta->pipeline == "particles";
        b->pso = create_pso_ex(vs, ps, /*additive*/ particles, /*depth*/ !particles, err);
        if (b->pso && particles) {
            const auto cs = compile_sync(full, L"cs_6_0", err, L"cs_main");
            if (cs.empty()) {
                b->error = err;
                b->pso.Reset();
                return b;
            }
            D3D12_COMPUTE_PIPELINE_STATE_DESC cd{};
            cd.pRootSignature = root_sig_ex_;
            cd.CS = {cs.data(), cs.size()};
            if (HRESULT hr = device_->d3d()->CreateComputePipelineState(&cd, IID_PPV_ARGS(&b->compute_pso)); FAILED(hr)) {
                err = "compute pipeline creation failed: " + rhi::hresult_to_string(hr);
                b->pso.Reset();
            }
        }
    }
    if (!b->pso) {
        b->error = err;
        return b;
    }
    const auto ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    VJ_LOG_DEBUG("shader {} built in {:.1f} ms", path.filename().string(), ms);
    b->ok = true;
    b->meta = std::move(*meta);
    return b;
}

void ShaderLibrary::worker_main() {
    SetThreadDescription(GetCurrentThread(), L"vjjjj.shaders");
    struct Watched {
        fs::path path;
        fs::file_time_type time = fs::file_time_type::min();
        bool built_once = false;
    };
    std::unordered_map<std::uint64_t, Watched> watched;
    // Newest change in a shader's lib folders, so editing an include rebuilds its users.
    auto lib_time = [](const fs::path& p) {
        fs::file_time_type newest = fs::file_time_type::min();
        for (const fs::path& dir : {p.parent_path() / "lib", p.parent_path().parent_path() / "lib"}) {
            std::error_code ec;
            for (const auto& e : fs::directory_iterator(dir, ec)) newest = std::max(newest, mtime(e.path()));
        }
        return newest;
    };
    while (running_.load(std::memory_order_acquire)) {
        while (auto r = requests_.try_pop()) {
            std::unique_ptr<Request> req(*r);
            watched.try_emplace(req->key, Watched{req->path});
        }
        for (auto& [key, w] : watched) {
            const auto t = std::max(mtime(w.path), lib_time(w.path));
            if (w.built_once && t == w.time) continue;
            // Wait a moment after a change so editors finish writing the file.
            if (w.built_once) std::this_thread::sleep_for(std::chrono::milliseconds(30));
            w.time = std::max(mtime(w.path), lib_time(w.path));
            w.built_once = true;
            auto b = build(key, w.path);
            ShaderBuild* raw = b.release();
            while (!results_.try_push(raw)) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        std::unique_lock lock(wake_mutex_);
        wake_.wait_for(lock, std::chrono::milliseconds(250));
    }
}

const ShaderLibrary::Entry& ShaderLibrary::get(const fs::path& path) {
    const std::uint64_t key = path_key(path);
    auto [it, inserted] = entries_.try_emplace(key);
    if (inserted) {
        it->second.path = path;
        if (requests_.try_push(new Request{key, path})) {
            wake_.notify_one(); // notify without holding the mutex: never blocks the render thread
        } else {
            it->second.pending = false;
            it->second.error = "shader request queue full";
        }
    }
    return it->second;
}

bool ShaderLibrary::poll() {
    bool changed = false;
    while (auto r = results_.try_pop()) {
        std::unique_ptr<ShaderBuild> b(*r);
        auto it = entries_.find(b->key);
        if (it == entries_.end()) continue;
        Entry& e = it->second;
        e.pending = false;
        if (b->ok) {
            if (e.pso) device_->defer_release(e.pso); // old PSO may still be used by frames in flight
            if (e.compute_pso) device_->defer_release(e.compute_pso);
            e.pso = std::move(b->pso);
            e.compute_pso = std::move(b->compute_pso);
            e.meta = std::move(b->meta);
            e.error.clear();
            ++e.generation;
            VJ_LOG_INFO("shader ready: {} (build {})", e.path.filename().string(), e.generation);
        } else {
            e.error = b->error;
            VJ_LOG_WARN("shader {}: {}", e.path.filename().string(), e.error);
        }
        changed = true;
        ++changes_;
    }
    return changed;
}

} // namespace vjjjj::engine
