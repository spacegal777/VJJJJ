#include "vjjjj/graph/shader_meta.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>
#include <cctype>
#include <format>

namespace vjjjj::graph {
namespace {

using nlohmann::json;

ParamType parse_type(const std::string& t) {
    if (t == "float") return ParamType::Float;
    if (t == "int") return ParamType::Int;
    if (t == "bool") return ParamType::Bool;
    if (t == "color") return ParamType::Color;
    if (t == "vec2") return ParamType::Vec2;
    if (t == "enum") return ParamType::Enum;
    if (t == "string") return ParamType::String;
    throw std::runtime_error("unknown parameter type '" + t + "'");
}

bool valid_identifier(const std::string& s) {
    if (s.empty() || !(std::isalpha(static_cast<unsigned char>(s[0])) || s[0] == '_')) {
        return false;
    }
    return std::all_of(s.begin(), s.end(), [](char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; });
}

} // namespace

doc::Value ParamDef::default_value() const {
    if (type == ParamType::String) {
        return doc::Value::string(default_string);
    }
    return doc::Value::number(def[0], def[1], def[2], def[3]);
}

std::expected<ShaderMeta, std::string> parse_shader_meta(std::string_view source) {
    const std::string_view kOpen = "/*@vjjjj";
    const auto begin = source.find(kOpen);
    if (begin == std::string_view::npos) {
        return std::unexpected("missing /*@vjjjj { ... } */ metadata block");
    }
    const auto end = source.find("*/", begin);
    if (end == std::string_view::npos) {
        return std::unexpected("unterminated /*@vjjjj metadata block");
    }
    const std::string_view body = source.substr(begin + kOpen.size(), end - begin - kOpen.size());
    json j = json::parse(body, nullptr, false);
    if (j.is_discarded() || !j.is_object()) {
        return std::unexpected("metadata block is not a valid JSON object");
    }

    ShaderMeta m;
    try {
        m.type = j.value("type", std::string());
        m.name = j.value("name", std::string("Shader"));
        m.category = j.value("category", std::string("Shader"));
        m.passes = std::clamp(j.value("passes", 1), 1, 8);
        m.feedback = j.value("feedback", false);
        m.internal = j.value("internal", false);
        m.rgba8 = j.value("format", std::string("rgba16f")) == "rgba8";
        m.pipeline = j.value("pipeline", std::string("pixel"));
        m.description = j.value("description", std::string());
        m.scalable = j.value("scalable", false);
        m.flash = j.value("flash", false);
        m.history = std::clamp(j.value("history", 0), 0, 64);
        m.history_scale = std::clamp(j.value("history_scale", 0.5f), 0.1f, 1.0f);
        m.state = j.value("state", false);
        m.state_scale = std::clamp(j.value("state_scale", 1.0f), 0.1f, 1.0f);
        for (const json& t : j.value("tags", json::array()))
            if (t.is_string()) m.tags.push_back(t.get<std::string>());
        if (j.contains("identity") && j["identity"].is_object()) {
            for (const auto& [k, v] : j["identity"].items())
                if (v.is_number() || v.is_boolean()) m.identity.emplace_back(k, v.is_boolean() ? (v.get<bool>() ? 1.0f : 0.0f) : v.get<float>());
        }
        if (m.pipeline != "pixel" && m.pipeline != "particles" && m.pipeline != "mesh" && m.pipeline != "compute2d") {
            return std::unexpected("unknown pipeline '" + m.pipeline + "'");
        }
        if (m.history > 0 && (m.feedback || m.pipeline != "pixel" || m.passes > 1)) {
            return std::unexpected("\"history\" needs a single-pass pixel shader without \"feedback\"");
        }
        if (m.state && (m.feedback || m.history > 0 || m.pipeline != "pixel" || m.passes > 1)) {
            return std::unexpected("\"state\" needs a single-pass pixel shader without \"feedback\" or \"history\"");
        }
        if (m.pipeline == "compute2d" && (m.passes > 1 || m.feedback)) {
            return std::unexpected("compute2d shaders have one pass and no feedback");
        }
        for (const json& in : j.value("inputs", json::array())) {
            const std::string name = in.get<std::string>();
            if (!valid_identifier(name)) {
                return std::unexpected("invalid input name '" + name + "'");
            }
            m.inputs.push_back(name);
        }
        if (m.inputs.size() > kMaxInputs) {
            return std::unexpected(std::format("too many inputs (max {})", kMaxInputs));
        }
        for (const json& p : j.value("params", json::array())) {
            ParamDef d;
            d.key = p.at("key").get<std::string>();
            if (!valid_identifier(d.key)) {
                return std::unexpected("invalid parameter key '" + d.key + "'");
            }
            d.label = p.value("label", d.key);
            d.type = parse_type(p.value("type", std::string("float")));
            d.min = p.value("min", 0.0f);
            d.max = p.value("max", d.type == ParamType::Int ? 10.0f : 1.0f);
            d.file_filter = p.value("filter", std::string());
            d.integrate = d.type == ParamType::Float && p.value("integrate", false);
            d.random = p.value("random", d.type != ParamType::String);
            if (p.contains("options")) {
                d.options = p["options"].get<std::vector<std::string>>();
                d.min = 0;
                d.max = static_cast<float>(std::max<std::size_t>(d.options.size(), 1) - 1);
            }
            if (p.contains("default")) {
                const json& dv = p["default"];
                if (dv.is_array()) {
                    for (std::size_t i = 0; i < 4 && i < dv.size(); ++i) d.def[i] = dv[i].get<float>();
                } else if (dv.is_boolean()) {
                    d.def[0] = dv.get<bool>() ? 1.0f : 0.0f;
                } else if (dv.is_number()) {
                    d.def[0] = dv.get<float>();
                }
            } else if (d.type == ParamType::Color) {
                d.def = {1, 1, 1, 1};
            }
            m.params.push_back(std::move(d));
        }
    } catch (const std::exception& e) {
        return std::unexpected(std::string("metadata: ") + e.what());
    }
    std::size_t shader_params = 0;
    for (const ParamDef& d : m.params) {
        if (d.type != ParamType::String) ++shader_params;
    }
    if (shader_params > kMaxParams) {
        return std::unexpected(std::format("too many parameters (max {})", kMaxParams));
    }
    m.body_line = 1 + static_cast<int>(std::count(source.begin(), source.begin() + static_cast<std::ptrdiff_t>(end), '\n'));
    return m;
}

std::string build_prelude(const ShaderMeta& meta) {
    std::string s;
    s += "// ---- VJJJJ generated prelude ----\n";
    s += std::format("cbuffer VJFrame : register(b0) {{\n"
                     "    float4 vj_res;   // xy = target size, zw = 1/size\n"
                     "    float4 vj_time;  // x = seconds, y = delta, z = beats, w = bpm\n"
                     "    float4 vj_audio; // x = low, y = mid, z = high, w = level\n"
                     "    float4 vj_misc;  // x = pass index, y = frame number\n"
                     "    float4 vj_p[{}];\n"
                     "}};\n",
                     kMaxParams);
    for (std::size_t i = 0; i < meta.inputs.size(); ++i) {
        s += std::format("Texture2D {} : register(t{});\n", meta.inputs[i], i);
    }
    if (meta.pipeline == "pixel") {
        s += meta.history > 0 ? "Texture2D vj_history : register(t6);\n" : "Texture2D vj_prev : register(t6);\n";
        s += "Texture2D vj_pass_in : register(t7);\n";
    }
    if (meta.pipeline == "compute2d") {
        s += "StructuredBuffer<uint> vj_buf : register(t6);\n";
        s += "RWStructuredBuffer<uint> vj_buf_out : register(u0);\n";
    }
    s += "SamplerState vj_clamp : register(s0);\n";
    s += "SamplerState vj_wrap : register(s1);\n";
    s += "struct VJ_PSIn { float4 pos : SV_Position; float2 uv : TEXCOORD0; };\n";
    s += "#define vj_pass ((int)vj_misc.x)\n";
    // Simulation shaders (ADR-046): vj_misc.z = 1 in the display pass, 0 in simulation steps;
    // vj_misc.x = step index within this frame.
    if (meta.state) s += "#define vj_stage_display (vj_misc.z > 0.5)\n";
    s += "float4 vj_sample(Texture2D t, float2 uv) { return t.SampleLevel(vj_clamp, uv, 0); }\n";
    if (meta.pipeline == "compute2d") {
        s += "VJ_PSIn vs_main(uint id : SV_VertexID) {\n"
             "    VJ_PSIn o; float2 uv = float2((id << 1) & 2, id & 2);\n"
             "    o.pos = float4(uv * float2(2, -2) + float2(-1, 1), 0, 1); o.uv = uv; return o;\n"
             "}\n";
    }
    if (meta.history > 0) {
        const int cols = static_cast<int>(std::ceil(std::sqrt(static_cast<double>(meta.history))));
        const int rows = (meta.history + cols - 1) / cols;
        s += std::format("#define VJ_HISTORY_N {}\n#define VJ_HISTORY_COLS {}\n#define VJ_HISTORY_ROWS {}\n", meta.history, cols, rows);
        // vj_misc.z = ring slot of the newest frame (this frame's input), vj_misc.w = frames filled.
        s += "int vj_history_count() { return max((int)vj_misc.w, 1); }\n"
             "float4 vj_history_tap(float2 uv, int age) {\n"
             "    int slot = ((int)vj_misc.z - clamp(age, 0, vj_history_count() - 1) + VJ_HISTORY_N * 4) % VJ_HISTORY_N;\n"
             "    float2 atlas; vj_history.GetDimensions(atlas.x, atlas.y);\n"
             "    float2 tile_px = atlas / float2(VJ_HISTORY_COLS, VJ_HISTORY_ROWS);\n"
             "    float2 inset = 0.5 / tile_px;\n"
             "    float2 t = clamp(uv, inset, 1.0 - inset);\n"
             "    float2 cell = float2(slot % VJ_HISTORY_COLS, slot / VJ_HISTORY_COLS);\n"
             "    return vj_history.SampleLevel(vj_clamp, (cell + t) / float2(VJ_HISTORY_COLS, VJ_HISTORY_ROWS), 0);\n"
             "}\n"
             "// age in frames (0 = this frame's input, fractional ages blend two frames)\n"
             "float4 vj_history_frame(float2 uv, float age) {\n"
             "    age = clamp(age, 0.0, (float)(vj_history_count() - 1));\n"
             "    int a0 = (int)floor(age);\n"
             "    return lerp(vj_history_tap(uv, a0), vj_history_tap(uv, a0 + 1), age - a0);\n"
             "}\n";
    }
    std::size_t slot = 0;
    for (const ParamDef& d : meta.params) {
        if (d.type == ParamType::String) {
            continue;
        }
        switch (d.type) {
        case ParamType::Float:
            s += std::format("#define {} (vj_p[{}].x)\n", d.key, slot);
            if (d.integrate) {
                s += std::format("#define {}_phase (vj_p[{}].y)\n", d.key, slot);
                s += std::format("#define {}_beat_phase (vj_p[{}].z)\n", d.key, slot);
            }
            break;
        case ParamType::Int:
        case ParamType::Enum: s += std::format("#define {} ((int)round(vj_p[{}].x))\n", d.key, slot); break;
        case ParamType::Bool: s += std::format("#define {} (vj_p[{}].x > 0.5)\n", d.key, slot); break;
        case ParamType::Color: s += std::format("#define {} (vj_p[{}])\n", d.key, slot); break;
        case ParamType::Vec2: s += std::format("#define {} (vj_p[{}].xy)\n", d.key, slot); break;
        case ParamType::String: break;
        }
        ++slot;
    }
    return s;
}

std::string build_shader_source(const ShaderMeta& meta, std::string_view source, std::string_view file_name) {
    std::string body(source);
    // Blank out the metadata block but keep its newlines so line numbers stay correct.
    const auto begin = body.find("/*@vjjjj");
    const auto end = begin == std::string::npos ? std::string::npos : body.find("*/", begin);
    if (end != std::string::npos) {
        for (auto i = begin; i < end + 2; ++i) {
            if (body[i] != '\n') body[i] = ' ';
        }
    }
    std::string name(file_name);
    std::replace(name.begin(), name.end(), '\\', '/');
    return build_prelude(meta) + std::format("#line 1 \"{}\"\n", name) + body;
}

std::expected<std::string, std::string> expand_includes(std::string_view source, const std::vector<std::filesystem::path>& lib_dirs,
                                                       std::string_view file_name) {
    std::string out;
    out.reserve(source.size());
    std::string name(file_name);
    std::replace(name.begin(), name.end(), '\\', '/');
    int line_no = 0;
    std::size_t pos = 0;
    while (pos <= source.size()) {
        const std::size_t nl = source.find('\n', pos);
        const std::string_view line = source.substr(pos, nl == std::string_view::npos ? std::string_view::npos : nl - pos);
        ++line_no;
        std::size_t i = line.find_first_not_of(" \t");
        if (i != std::string_view::npos && line.substr(i, 8) == "#include") {
            const auto q0 = line.find('"', i);
            const auto q1 = q0 == std::string_view::npos ? q0 : line.find('"', q0 + 1);
            if (q1 == std::string_view::npos) return std::unexpected(std::format("{}({}): malformed #include", name, line_no));
            const std::string inc(line.substr(q0 + 1, q1 - q0 - 1));
            std::string text;
            bool found = false;
            for (const auto& dir : lib_dirs) {
                std::ifstream f(dir / std::filesystem::path(std::u8string(inc.begin(), inc.end())), std::ios::binary);
                if (!f) continue;
                std::ostringstream ss;
                ss << f.rdbuf();
                text = ss.str();
                found = true;
                break;
            }
            if (!found) return std::unexpected(std::format("{}({}): include \"{}\" not found in shaders/lib", name, line_no, inc));
            out += std::format("#line 1 \"lib/{}\"\n", inc);
            out += text;
            if (!text.empty() && text.back() != '\n') out += '\n';
            out += std::format("#line {} \"{}\"\n", line_no + 1, name);
        } else {
            out += line;
            if (nl != std::string_view::npos) out += '\n';
        }
        if (nl == std::string_view::npos) break;
        pos = nl + 1;
    }
    return out;
}

void pack_params(const ShaderMeta& meta, const doc::ParamMap& values, std::array<float, kMaxParams * 4>& out) {
    std::size_t slot = 0;
    for (const ParamDef& d : meta.params) {
        if (d.type == ParamType::String) {
            continue;
        }
        if (slot >= kMaxParams) {
            break;
        }
        auto it = values.find(d.key);
        const std::array<float, 4>& v = (it != values.end() && !it->second.is_string) ? it->second.v : d.def;
        std::copy(v.begin(), v.end(), out.begin() + static_cast<std::ptrdiff_t>(slot * 4));
        ++slot;
    }
}

} // namespace vjjjj::graph
