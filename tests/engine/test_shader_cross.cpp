// HLSL -> SPIR-V -> MSL (ADR-049, ADR-050): every library shader must translate for the macOS
// Metal backend. Runs on every platform with the DXC the engine uses; on macOS,
// test_msl_metal.mm also compiles the MSL with Apple's Metal compiler.
#include "msl_corpus.hpp"

#include "vjjjj/engine/dxc.hpp"
#include "vjjjj/engine/shader_cross.hpp"

#include <catch2/catch_test_macros.hpp>

#include <string>

using namespace vjjjj;

TEST_CASE("DXC loads and reports compile errors", "[engine][dxc]") {
    auto dxc = engine::Dxc::create();
    INFO((dxc ? std::string() : dxc.error()));
    REQUIRE(dxc.has_value());
    CHECK(dxc->compiler_id() != 0);
    const auto bad = engine::compile_spirv(*dxc, "float4 main() : SV_Target { return undefined_name; }",
                                           {engine::ShaderStage::Pixel, L"ps_6_0", L"main"});
    REQUIRE(!bad.has_value());
    CHECK(bad.error().find("undefined_name") != std::string::npos);
}

TEST_CASE("Every library shader translates from HLSL to Metal Shading Language", "[engine][msl]") {
    auto dxc = engine::Dxc::create();
    INFO((dxc ? std::string() : dxc.error()));
    REQUIRE(dxc.has_value());
    const test::MslCorpus corpus = test::translate_library(*dxc);
    REQUIRE(corpus.files > 80);
    std::size_t bad_output = 0;
    for (const test::MslStage& s : corpus.stages) {
        if (s.msl.source.find("#include <metal_stdlib>") == std::string::npos || s.msl.source.find(s.msl.entry + "(") == std::string::npos) {
            UNSCOPED_INFO(s.file << " " << s.entry << ": MSL output has no entry point " << s.msl.entry);
            ++bad_output;
        }
    }
    for (const auto& f : corpus.failures) UNSCOPED_INFO(f);
    INFO(corpus.stages.size() << " shader stages translated, " << corpus.failures.size() << " failed");
    CHECK(corpus.failures.empty());
    CHECK(bad_output == 0);
}

TEST_CASE("MSL translation binds the fixed Metal argument table", "[engine][msl]") {
    auto dxc = engine::Dxc::create();
    REQUIRE(dxc.has_value());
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
    const auto words = engine::compile_spirv(*dxc, src, {engine::ShaderStage::Pixel, L"ps_6_0", L"main"});
    INFO((words ? std::string() : words.error()));
    REQUIRE(words.has_value());
    const auto msl = engine::spirv_to_msl(*words, engine::ShaderStage::Pixel, "main");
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
        const auto w = engine::compile_spirv(*dxc, bad, {engine::ShaderStage::Pixel, L"ps_6_0", L"main"});
        REQUIRE(w.has_value());
        const auto r = engine::spirv_to_msl(*w, engine::ShaderStage::Pixel, "main");
        REQUIRE(!r.has_value());
        CHECK(r.error().find("t9") != std::string::npos);
    }
}
