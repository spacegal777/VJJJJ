#pragma once
// HLSL -> SPIR-V -> MSL for the macOS Metal backend (ADR-049, ADR-050).
//
// The library shaders stay HLSL. On macOS, DXC compiles them to SPIR-V with the register shifts
// below, and SPIRV-Cross turns the SPIR-V into Metal Shading Language. The code is portable and
// is built on Windows too, so the Windows tests prove that every library shader translates.
//
// Fixed Metal argument table for every VJJJJ shader:
//   [[buffer(0)]]      VJFrame constant buffer (b0)
//   [[buffer(1)]]      t6 when it is a StructuredBuffer (compute2d / particles)
//   [[buffer(2)]]      u0 RWStructuredBuffer
//   [[texture(n)]]     tn (inputs t0..t5, vj_prev / vj_history t6, vj_pass_in t7)
//   [[sampler(n)]]     sn (vj_clamp s0, vj_wrap s1)
// Vertex buffers are never used (full-screen and mesh shaders use SV_VertexID), so buffer
// indices do not collide with vertex input.

#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vjjjj::engine {

enum class ShaderStage : std::uint8_t { Vertex, Pixel, Compute };

// SPIR-V binding offsets per HLSL register class (all in descriptor set 0).
inline constexpr int kSpirvBShift = 0;
inline constexpr int kSpirvTShift = 16;
inline constexpr int kSpirvSShift = 32;
inline constexpr int kSpirvUShift = 48;

inline constexpr int kMslFrameBuffer = 0;
inline constexpr int kMslStructuredBuffer = 1;
inline constexpr int kMslRwBuffer = 2;

// DXC arguments that make SPIR-V with the binding layout above (append to -E/-T and the source).
[[nodiscard]] std::vector<std::wstring> spirv_dxc_args();

// One shader entry point a pipeline kind needs (same table as ShaderLibrary uses for DXIL).
struct ShaderEntry {
    ShaderStage stage;
    const wchar_t* target;   // DXC profile, e.g. L"ps_6_0"
    const wchar_t* entry;    // entry point name
};
[[nodiscard]] std::vector<ShaderEntry> shader_entries(std::string_view pipeline);

struct MslResult {
    std::string source;      // Metal Shading Language source
    std::string entry;       // entry point name in the MSL (SPIRV-Cross may rename "main")
    std::uint32_t threads[3] = {1, 1, 1}; // compute: [numthreads] (Metal needs it at dispatch)
};

// Translate SPIR-V (from DXC with spirv_dxc_args) to MSL 3.0 for macOS. Never called on the
// render thread: SPIRV-Cross reports errors with exceptions, which are caught here.
[[nodiscard]] std::expected<MslResult, std::string> spirv_to_msl(std::span<const std::uint32_t> spirv, ShaderStage stage,
                                                                 std::string_view entry);

} // namespace vjjjj::engine
