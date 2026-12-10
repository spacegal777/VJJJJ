// HLSL -> SPIR-V -> MSL (ADR-049, ADR-050): every library shader must translate for the macOS
// Metal backend. Runs on Windows with the same DXC the engine uses; the MSL itself can only be
// compiled by Apple's Metal compiler, which the macOS tests do.
#include "vjjjj/engine/shader_cross.hpp"
#include "vjjjj/graph/shader_meta.hpp"

#include <catch2/catch_test_macros.hpp>

#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#include <objbase.h>
#include <dxcapi.h>
#include <wrl/client.h>
#else
#error "test_shader_cross: DXC loading for this platform is part of MAC_PORT.md step 3"
#endif

using namespace vjjjj;
namespace fs = std::filesystem;
using Microsoft::WRL::ComPtr;

namespace {

struct Dxc {
    ComPtr<IDxcCompiler3> compiler;
    ComPtr<IDxcUtils> utils;
    Dxc() {
        HMODULE m = LoadLibraryW(L"dxcompiler.dll");
        REQUIRE(m != nullptr);
        auto create = reinterpret_cast<DxcCreateInstanceProc>(GetProcAddress(m, "DxcCreateInstance"));
        REQUIRE(create != nullptr);
        REQUIRE(SUCCEEDED(create(CLSID_DxcCompiler, IID_PPV_ARGS(&compiler))));
        REQUIRE(SUCCEEDED(create(CLSID_DxcUtils, IID_PPV_ARGS(&utils))));
    }
    // SPIR-V words, or empty with the compiler's message in err.
    std::vector<std::uint32_t> spirv(const std::string& src, const engine::ShaderEntry& e, std::string& err) {
        std::vector<std::wstring> a = {L"-E", e.entry, L"-T", e.target};
        for (auto& s : engine::spirv_dxc_args()) a.push_back(s);
        std::vector<LPCWSTR> args;
        for (auto& s : a) args.push_back(s.c_str());
        DxcBuffer buf{src.data(), src.size(), DXC_CP_UTF8};
        ComPtr<IDxcResult> res;
        if (FAILED(compiler->Compile(&buf, args.data(), static_cast<UINT32>(args.size()), nullptr, IID_PPV_ARGS(&res)))) {
            err = "Compile call failed";
            return {};
        }
        HRESULT status = E_FAIL;
        res->GetStatus(&status);
        ComPtr<IDxcBlobUtf8> msg;
        res->GetOutput(DXC_OUT_ERRORS, IID_PPV_ARGS(&msg), nullptr);
        if (FAILED(status)) {
            err = msg && msg->GetStringLength() ? msg->GetStringPointer() : "unknown DXC error";
            return {};
        }
        ComPtr<IDxcBlob> obj;
        res->GetOutput(DXC_OUT_OBJECT, IID_PPV_ARGS(&obj), nullptr);
        std::vector<std::uint32_t> words(obj->GetBufferSize() / 4);
        std::memcpy(words.data(), obj->GetBufferPointer(), words.size() * 4);
        return words;
    }
};

std::string read_text(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

} // namespace

TEST_CASE("Every library shader translates from HLSL to Metal Shading Language", "[engine][msl]") {
    Dxc dxc;
    const fs::path root = VJJJJ_TEST_SHADER_DIR;
    std::vector<fs::path> files;
    for (const char* dir : {"builtin", "examples"}) {
        for (const auto& e : fs::directory_iterator(root / dir)) {
            if (e.path().extension() == ".hlsl") files.push_back(e.path());
        }
    }
    REQUIRE(files.size() > 80);
    int stages = 0;
    std::vector<std::string> failures;
    for (const fs::path& p : files) {
        const std::string src = read_text(p);
        const auto meta = graph::parse_shader_meta(src);
        if (!meta) {
            failures.push_back(p.filename().string() + ": " + meta.error());
            continue;
        }
        const auto expanded = graph::expand_includes(src, {p.parent_path() / "lib", p.parent_path().parent_path() / "lib"},
                                                     p.filename().string());
        if (!expanded) {
            failures.push_back(p.filename().string() + ": " + expanded.error());
            continue;
        }
        const std::string full = graph::build_shader_source(*meta, *expanded, p.filename().string());
        for (const engine::ShaderEntry& e : engine::shader_entries(meta->pipeline)) {
            std::string err;
            const auto words = dxc.spirv(full, e, err);
            if (words.empty()) {
                failures.push_back(p.filename().string() + " (SPIR-V): " + err);
                continue;
            }
            std::string entry;
            for (const wchar_t* w = e.entry; *w; ++w) entry += static_cast<char>(*w);
            const auto msl = engine::spirv_to_msl(words, e.stage, entry);
            if (!msl) {
                failures.push_back(p.filename().string() + " (MSL): " + msl.error());
                continue;
            }
            if (msl->source.find("#include <metal_stdlib>") == std::string::npos ||
                msl->source.find(msl->entry + "(") == std::string::npos) {
                failures.push_back(p.filename().string() + ": MSL output has no entry point " + msl->entry);
                continue;
            }
            ++stages;
        }
    }
    for (const auto& f : failures) UNSCOPED_INFO(f);
    INFO(stages << " shader stages translated, " << failures.size() << " failed");
    CHECK(failures.empty());
}

TEST_CASE("MSL translation binds the fixed Metal argument table", "[engine][msl]") {
    Dxc dxc;
    const std::string src = R"(
cbuffer VJFrame : register(b0) { float4 vj_res; };
Texture2D a : register(t0);
Texture2D vj_pass_in : register(t7);
SamplerState vj_clamp : register(s0);
SamplerState vj_wrap : register(s1);
float4 main(float4 pos : SV_Position, float2 uv : TEXCOORD0) : SV_Target {
    return a.SampleLevel(vj_clamp, uv, 0) * vj_res.x + vj_pass_in.SampleLevel(vj_wrap, uv, 0);
}
)";
    std::string err;
    const auto words = dxc.spirv(src, {engine::ShaderStage::Pixel, L"ps_6_0", L"main"}, err);
    INFO(err);
    REQUIRE(!words.empty());
    const auto msl = engine::spirv_to_msl(words, engine::ShaderStage::Pixel, "main");
    REQUIRE(msl.has_value());
    INFO(msl->source);
    CHECK(msl->source.find("[[buffer(0)]]") != std::string::npos);
    CHECK(msl->source.find("[[texture(0)]]") != std::string::npos);
    CHECK(msl->source.find("[[texture(7)]]") != std::string::npos);
    CHECK(msl->source.find("[[sampler(0)]]") != std::string::npos);
    CHECK(msl->source.find("[[sampler(1)]]") != std::string::npos);

    SECTION("a register outside the table fails loudly") {
        const std::string bad = R"(
Texture2D extra : register(t9);
SamplerState s : register(s0);
float4 main(float4 pos : SV_Position, float2 uv : TEXCOORD0) : SV_Target { return extra.SampleLevel(s, uv, 0); }
)";
        const auto w = dxc.spirv(bad, {engine::ShaderStage::Pixel, L"ps_6_0", L"main"}, err);
        REQUIRE(!w.empty());
        const auto r = engine::spirv_to_msl(w, engine::ShaderStage::Pixel, "main");
        REQUIRE(!r.has_value());
        CHECK(r.error().find("t9") != std::string::npos);
    }
}
