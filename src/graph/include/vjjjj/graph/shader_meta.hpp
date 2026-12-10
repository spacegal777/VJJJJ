#pragma once

#include "vjjjj/doc/document.hpp"

#include <array>
#include <expected>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace vjjjj::graph {

enum class ParamType { Float, Int, Bool, Color, Vec2, Enum, String };

struct ParamDef {
    std::string key;
    std::string label;
    ParamType type = ParamType::Float;
    std::array<float, 4> def{};
    float min = 0.0f;
    float max = 1.0f;
    std::vector<std::string> options; // Enum
    std::string file_filter;          // String: "media", "hlsl" (file picker), "multiline", or empty
    std::string default_string;       // String default
    // Float only, metadata "integrate": true. The engine accumulates the value over time so a speed
    // can change live without the animation jumping: `<key>_phase` = integral of the value over
    // seconds, `<key>_beat_phase` = over beats (both available in the shader).
    bool integrate = false;
    // Included by FX "Randomise" (FX_LIBRARY.md §4). Metadata "random": false excludes it.
    bool random = true;

    [[nodiscard]] doc::Value default_value() const;
};

inline constexpr std::size_t kMaxInputs = 6;  // t0..t5
inline constexpr std::size_t kMaxParams = 32; // vj_p[0..31]
inline constexpr double kHistoryRate = 60.0;  // history frames per second of engine time
inline constexpr int kMaxStateSteps = 48;     // simulation steps per frame at most (ADR-046)

// Metadata block at the top of a VJJJJ shader (VISUAL_GRAPH.md §7, decision O-VG-1):
//   /*@vjjjj { "type": "...", "name": "...", "inputs": ["src"], "params": [...] } */
struct ShaderMeta {
    std::string type;     // node type id for built-ins; empty for user shaders
    std::string name;
    std::string category = "Shader";
    std::vector<std::string> inputs;
    std::vector<ParamDef> params;
    int passes = 1;          // > 1: pass i can read pass i-1 via vj_pass_in
    bool feedback = false;   // shader can read its own previous output via vj_prev
    bool internal = false;   // engine-internal (not offered as a node)
    bool rgba8 = false;      // render target format R8G8B8A8_UNORM instead of RGBA16F
    // "pixel" (default): full-screen pixel shader `main`.
    // "particles": cs_main updates RWStructuredBuffer vj_buffer (u0); vs_main/ps_main draw 6
    //              vertices per particle, additively, reading StructuredBuffer at t6.
    // "mesh": vs_main/ps_main with a depth buffer; geometry generated from SV_VertexID.
    // "compute2d": cs_main ([numthreads(1024,1,1)], dispatched as (ceil(max(w,h)/2048), max(w,h)))
    //              writes one uint per canvas pixel to vj_buf_out (u0); then the full-screen pixel
    //              shader `main` reads it as vj_buf (t6). Used for pixel sorting.
    std::string pipeline = "pixel";
    // History ring (class T effects, FX_PROCESSING_PIPELINE.md §3): the runtime keeps the last
    // `history` frames (recorded at kHistoryRate per second of engine time) of input 0 at `history_scale` of the canvas (RGBA8, one atlas texture) and
    // the shader reads them with vj_history_frame(uv, age_in_frames). Pixel pipeline only.
    int history = 0;
    float history_scale = 0.5f;
    // Simulation state (ADR-046): an RGBA16F texture at `state_scale` of the canvas that persists
    // between frames. Each frame the shader runs as simulation steps (vj_stage_display false; vj_prev
    // = the state, output = the new state, vj_res = state size), then once more as the display pass
    // (vj_stage_display true; vj_prev = the state, output = the node's picture). A `steps`
    // parameter gives steps per 1/60 s of engine time (frame-rate independent, at most
    // kMaxStateSteps per frame); without one, one step per frame. Pixel pipeline, one pass, no
    // feedback or history. The state starts as zeros.
    bool state = false;
    float state_scale = 1.0f;
    int body_line = 1;       // 1-based line on which the metadata block closes
    // FX library metadata (FX_LIBRARY.md §1).
    std::vector<std::string> tags;
    std::string description;
    // Parameter values at which the node returns input 0 unchanged: the runtime then skips it
    // (FX_PROCESSING_PIPELINE.md §5). Ignored for feedback nodes (their state must keep updating).
    std::vector<std::pair<std::string, float>> identity;
    bool scalable = false; // may render at reduced resolution under load
    bool flash = false;    // can produce large frame-to-frame luminance changes
};

[[nodiscard]] std::expected<ShaderMeta, std::string> parse_shader_meta(std::string_view source);

// HLSL prelude declaring the constant buffer, textures, samplers and parameter macros.
[[nodiscard]] std::string build_prelude(const ShaderMeta& meta);

// Full source passed to the compiler: prelude + #line directive + original source with the
// metadata block blanked out (so line numbers in errors match the file).
[[nodiscard]] std::string build_shader_source(const ShaderMeta& meta, std::string_view source, std::string_view file_name);

// Expands `#include "name.hlsli"` lines from the first of `lib_dirs` that has the file (one
// level; the shared library in shaders/lib). #line directives keep error positions correct for
// both the included file and `file_name`. Returns an error for a missing include.
[[nodiscard]] std::expected<std::string, std::string> expand_includes(std::string_view source, const std::vector<std::filesystem::path>& lib_dirs,
                                                                      std::string_view file_name);

// Packs resolved parameter values into the vj_p[] slots in declaration order.
void pack_params(const ShaderMeta& meta, const doc::ParamMap& values, std::array<float, kMaxParams * 4>& out);

} // namespace vjjjj::graph
