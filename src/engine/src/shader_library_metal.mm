// Shader library, Metal part: DXC makes SPIR-V (cached like DXIL on Windows), SPIRV-Cross turns it
// into MSL (shader_cross.hpp), and Metal compiles that into pipeline states. Runs on the shader
// worker thread, never on the render thread.
#include "vjjjj/engine/shader_library.hpp"

#include "vjjjj/engine/shader_cross.hpp"

#import <Metal/Metal.h>

#include <cstring>
#include <format>

namespace vjjjj::engine {

namespace {

// Same full-screen triangle as the Direct3D 12 backend.
constexpr const char* kVertexShader = R"(
struct VSOut { float4 pos : SV_Position; float2 uv : TEXCOORD0; };
VSOut main(uint id : SV_VertexID) {
    VSOut o;
    o.uv = float2((id << 1) & 2, id & 2);
    o.pos = float4(o.uv * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
    return o;
}
)";

rhi::ObjRef keep(id object) {
    return rhi::ObjRef::adopt((__bridge_retained void*)object);
}

std::string describe(NSError* e) {
    return e && e.localizedDescription.UTF8String ? e.localizedDescription.UTF8String : "unknown Metal error";
}

} // namespace

struct ShaderLibrary::Backend {
    id<MTLDevice> device = nil;
    id<MTLFunction> vs = nil; // full-screen triangle for "pixel" pipelines
};

ShaderLibrary::ShaderLibrary() = default;

ShaderLibrary::~ShaderLibrary() {
    shutdown();
}

std::vector<std::wstring> ShaderLibrary::backend_args() {
    return spirv_dxc_args();
}

bool ShaderLibrary::object_valid(const std::vector<std::uint8_t>& object) {
    static constexpr std::uint8_t kMagic[4] = {0x03, 0x02, 0x23, 0x07}; // SPIR-V, little endian
    return object.size() >= 20 && object.size() % 4 == 0 && std::memcmp(object.data(), kMagic, 4) == 0;
}

const char* ShaderLibrary::object_extension() {
    return "spv";
}

namespace {

// SPIR-V words -> MSL -> MTLFunction. On failure returns nil and sets `error`.
id<MTLFunction> make_function(id<MTLDevice> device, const std::vector<std::uint8_t>& spirv, ShaderStage stage, const char* entry,
                              std::uint32_t* threads, std::string& error) {
    std::vector<std::uint32_t> words(spirv.size() / 4);
    std::memcpy(words.data(), spirv.data(), words.size() * 4);
    auto msl = spirv_to_msl(words, stage, entry);
    if (!msl) {
        error = msl.error();
        return nil;
    }
    if (threads) std::memcpy(threads, msl->threads, sizeof(msl->threads));
    MTLCompileOptions* o = [MTLCompileOptions new];
    o.languageVersion = MTLLanguageVersion3_0;
    if (@available(macOS 15.0, *)) o.mathMode = MTLMathModeFast; // before 15: fastMathEnabled, on by default
    NSError* err = nil;
    id<MTLLibrary> lib = [device newLibraryWithSource:[NSString stringWithUTF8String:msl->source.c_str()] options:o error:&err];
    if (!lib) {
        error = "Metal shader compile: " + describe(err);
        return nil;
    }
    id<MTLFunction> f = [lib newFunctionWithName:[NSString stringWithUTF8String:msl->entry.c_str()]];
    if (!f) error = std::format("Metal shader has no function '{}'", msl->entry);
    return f;
}

Pipeline render_pipeline(id<MTLDevice> device, id<MTLFunction> vs, id<MTLFunction> ps, MTLPixelFormat color, bool additive, bool depth,
                         std::string& error) {
    MTLRenderPipelineDescriptor* d = [MTLRenderPipelineDescriptor new];
    d.vertexFunction = vs;
    d.fragmentFunction = ps;
    d.colorAttachments[0].pixelFormat = color;
    if (additive) {
        auto* a = d.colorAttachments[0];
        a.blendingEnabled = YES;
        a.sourceRGBBlendFactor = a.destinationRGBBlendFactor = MTLBlendFactorOne;
        a.sourceAlphaBlendFactor = a.destinationAlphaBlendFactor = MTLBlendFactorOne;
        a.rgbBlendOperation = a.alphaBlendOperation = MTLBlendOperationAdd;
    }
    if (depth) d.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float;
    NSError* err = nil;
    id<MTLRenderPipelineState> state = [device newRenderPipelineStateWithDescriptor:d error:&err];
    if (!state) {
        error = "pipeline creation failed: " + describe(err);
        return {};
    }
    Pipeline p;
    p.state = keep(state);
    if (depth) {
        MTLDepthStencilDescriptor* ds = [MTLDepthStencilDescriptor new];
        ds.depthCompareFunction = MTLCompareFunctionLess;
        ds.depthWriteEnabled = YES;
        p.depth = keep([device newDepthStencilStateWithDescriptor:ds]);
    }
    return p;
}

Pipeline compute_pipeline(id<MTLDevice> device, id<MTLFunction> cs, const std::uint32_t threads[3], std::string& error) {
    NSError* err = nil;
    id<MTLComputePipelineState> state = [device newComputePipelineStateWithFunction:cs error:&err];
    if (!state) {
        error = "compute pipeline creation failed: " + describe(err);
        return {};
    }
    if (static_cast<NSUInteger>(threads[0]) * threads[1] * threads[2] > state.maxTotalThreadsPerThreadgroup) {
        error = std::format("compute shader uses {}x{}x{} threads; this GPU allows {} per group", threads[0], threads[1], threads[2],
                            state.maxTotalThreadsPerThreadgroup);
        return {};
    }
    Pipeline p;
    p.state = keep(state);
    std::memcpy(p.threads, threads, sizeof(p.threads));
    return p;
}

} // namespace

bool ShaderLibrary::init_backend(GpuContext& /*gpu*/, std::string& error) {
    backend_ = std::make_unique<Backend>();
    backend_->device = (__bridge id<MTLDevice>)device_->mtl_device().get();
    const auto spirv = compile_sync(kVertexShader, L"vs_6_0", error);
    if (!spirv.empty()) backend_->vs = make_function(backend_->device, spirv, ShaderStage::Vertex, "main", nullptr, error);
    if (!backend_->vs) {
        error = "full-screen vertex shader: " + error;
        return false;
    }
    return true;
}

bool ShaderLibrary::build_pipelines(ShaderBuild& b, const graph::ShaderMeta& meta, const std::string& full, std::string& err) {
    const Backend& k = *backend_;
    // Compiles one entry point to an MTLFunction (nil + err on failure).
    auto function = [&](const wchar_t* target, const wchar_t* entry, ShaderStage stage, std::uint32_t* threads) -> id<MTLFunction> {
        const auto spirv = compile_sync(full, target, err, entry);
        if (spirv.empty()) return nil;
        std::string name;
        for (const wchar_t* p = entry; *p; ++p) name.push_back(static_cast<char>(*p));
        return make_function(k.device, spirv, stage, name.c_str(), threads, err);
    };

    if (meta.pipeline == "pixel") {
        id<MTLFunction> ps = function(L"ps_6_0", L"main", ShaderStage::Pixel, nullptr);
        if (!ps) return false;
        b.pso = render_pipeline(k.device, k.vs, ps, meta.rgba8 ? MTLPixelFormatRGBA8Unorm : MTLPixelFormatRGBA16Float, false, false, err);
        if (b.pso && meta.rgba8) {
            // RGBA8 shaders also draw into window drawables (BGRA8 on Metal), e.g. the present pass.
            Pipeline bgra = render_pipeline(k.device, k.vs, ps, MTLPixelFormatBGRA8Unorm, false, false, err);
            if (!bgra) return false;
            b.pso.state_bgra = bgra.state;
        }
        return static_cast<bool>(b.pso);
    }
    const bool particles = meta.pipeline == "particles";
    const bool compute2d = meta.pipeline == "compute2d";
    id<MTLFunction> vs = function(L"vs_6_0", L"vs_main", ShaderStage::Vertex, nullptr);
    if (!vs) return false;
    id<MTLFunction> ps = function(L"ps_6_0", compute2d ? L"main" : L"ps_main", ShaderStage::Pixel, nullptr);
    if (!ps) return false;
    // compute2d: plain display pass; particles: additive; mesh: depth tested.
    b.pso = render_pipeline(k.device, vs, ps, MTLPixelFormatRGBA16Float, particles, !particles && !compute2d, err);
    if (!b.pso) return false;
    if (particles || compute2d) {
        std::uint32_t threads[3] = {1, 1, 1};
        id<MTLFunction> cs = function(L"cs_6_0", L"cs_main", ShaderStage::Compute, threads);
        if (!cs) return false;
        b.compute_pso = compute_pipeline(k.device, cs, threads, err);
        return static_cast<bool>(b.compute_pso);
    }
    return true;
}

} // namespace vjjjj::engine
