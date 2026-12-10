#include "vjjjj/graph/registry.hpp"

#include <algorithm>
#include <fstream>
#include <sstream>

namespace vjjjj::graph {
namespace fs = std::filesystem;

namespace {
ParamDef param(std::string key, ParamType t, std::array<float, 4> def, float mn = 0, float mx = 1,
               std::vector<std::string> options = {}, std::string filter = {}) {
    ParamDef d;
    d.key = key;
    d.label = std::move(key);
    d.type = t;
    d.def = def;
    d.min = mn;
    d.max = mx;
    d.options = std::move(options);
    if (!d.options.empty()) d.max = static_cast<float>(d.options.size() - 1);
    d.file_filter = std::move(filter);
    return d;
}

// The patterns of shaders/lib/vj_wipe.hlsli, in its order (ADR-046).
std::vector<std::string> wipe_patterns() {
    return {"Left to right", "Right to left", "Top to bottom", "Bottom to top", "Diagonal", "Diagonal (other way)",
            "Barn door (sideways)", "Barn door (up and down)", "Box", "Iris (circle)", "Diamond", "Cross", "Star", "Heart", "Clock",
            "Fan", "Spiral", "Rays", "Rings", "Blinds (horizontal)", "Blinds (vertical)", "Diagonal stripes", "Checkerboard",
            "Random blocks", "Pixel dissolve", "Zigzag", "Wave", "Noise curtain", "Rain", "Corners"};
}
} // namespace

std::vector<std::string> NodeRegistry::load(const fs::path& shader_dir) {
    std::vector<std::string> problems;
    types_.clear();
    shader_dir_ = shader_dir;

    std::error_code ec;
    for (const auto& entry : fs::directory_iterator(shader_dir / "builtin", ec)) {
        if (entry.path().extension() != ".hlsl") continue;
        std::ifstream f(entry.path(), std::ios::binary);
        std::stringstream ss;
        ss << f.rdbuf();
        auto meta = parse_shader_meta(ss.str());
        if (!meta) {
            problems.push_back(entry.path().filename().string() + ": " + meta.error());
            continue;
        }
        if (meta->internal) continue;
        if (meta->type.empty()) {
            problems.push_back(entry.path().filename().string() + ": built-in shader without \"type\"");
            continue;
        }
        NodeTypeDesc d;
        d.type = meta->type;
        d.name = meta->name;
        d.category = meta->category;
        d.kind = NodeKind::Shader;
        d.shader_path = entry.path();
        d.meta = std::move(*meta);
        types_.push_back(std::move(d));
    }
    if (ec) {
        problems.push_back("cannot read " + (shader_dir / "builtin").string() + ": " + ec.message());
    }

    {
        NodeTypeDesc d;
        d.type = kVideoType;
        d.name = "Video / Image";
        d.category = "Source";
        d.kind = NodeKind::Video;
        d.meta.params = {
            param("path", ParamType::String, {}, 0, 1, {}, "media"),
            param("play", ParamType::Bool, {1}),
            param("loop", ParamType::Bool, {1}),
            param("speed", ParamType::Float, {1}, 0, 4),
            param("fit", ParamType::Enum, {0}, 0, 2, {"Fill", "Fit", "Stretch"}),
            param("opacity", ParamType::Float, {1}, 0, 1),
        };
        types_.push_back(std::move(d));
    }
    {
        NodeTypeDesc d;
        d.type = kDeckType;
        d.name = "Clip Deck";
        d.category = "Source";
        d.kind = NodeKind::Deck;
        // The clip list itself lives in "clip.N" string parameters (doc::deck_clips).
        d.meta.params = {
            param("active", ParamType::Int, {0}, 0, 63),
            param("transition", ParamType::Enum, {1}, 0, 3, {"Cut", "Crossfade", "Through black", "Wipe"}),
            param("duration", ParamType::Float, {1}, 0, 16),
            param("launch", ParamType::Enum, {0}, 0, 2, {"Now", "Next beat", "Next bar"}),
            param("play", ParamType::Bool, {1}),
            param("loop", ParamType::Bool, {1}),
            param("speed", ParamType::Float, {1}, 0, 4),
            param("fit", ParamType::Enum, {0}, 0, 2, {"Fill", "Fit", "Stretch"}),
            param("opacity", ParamType::Float, {1}, 0, 1),
            param("wipe", ParamType::Enum, {0}, 0, 29, wipe_patterns()),
            param("wipe_softness", ParamType::Float, {0.03f}, 0, 0.5f),
        };
        d.meta.params[2].label = "duration (beats)";
        types_.push_back(std::move(d));
    }
    {
        NodeTypeDesc d;
        d.type = kShaderFileType;
        d.name = "Shader File";
        d.category = "Shader";
        d.kind = NodeKind::ShaderFile;
        d.meta.params = {param("path", ParamType::String, {}, 0, 1, {}, "hlsl")};
        types_.push_back(std::move(d));
    }
    {
        NodeTypeDesc d;
        d.type = kTextType;
        d.name = "Text";
        d.category = "Generator";
        d.kind = NodeKind::Text;
        ParamDef text = param("text", ParamType::String, {});
        text.file_filter = "multiline";
        text.default_string = "VJJJJ";
        ParamDef font = param("font", ParamType::String, {});
        font.default_string = "Segoe UI";
        d.meta.params = {
            text,
            font,
            param("size", ParamType::Float, {120}, 8, 600),
            param("bold", ParamType::Bool, {1}),
            param("italic", ParamType::Bool, {0}),
            param("align", ParamType::Enum, {1}, 0, 2, {"Left", "Center", "Right"}),
            param("wrap", ParamType::Float, {0.9f}, 0.1f, 1),
            param("color", ParamType::Color, {1, 1, 1, 1}),
            param("position", ParamType::Vec2, {0, 0}, -1, 1),
            param("scale", ParamType::Float, {1}, 0.05f, 8),
            param("rotation", ParamType::Float, {0}, -1, 1),
            param("background", ParamType::Color, {0, 0, 0, 0}),
        };
        types_.push_back(std::move(d));
    }
    {
        NodeTypeDesc d;
        d.type = kOutputType;
        d.name = "Output";
        d.category = "Output";
        d.kind = NodeKind::Output;
        d.meta.inputs = {"src"};
        types_.push_back(std::move(d));
    }
    std::stable_sort(types_.begin(), types_.end(), [](const NodeTypeDesc& a, const NodeTypeDesc& b) {
        return a.category == b.category ? a.name < b.name : a.category < b.category;
    });
    return problems;
}

const NodeTypeDesc* NodeRegistry::find(const std::string& type) const {
    auto it = std::find_if(types_.begin(), types_.end(), [&](const NodeTypeDesc& d) { return d.type == type; });
    return it == types_.end() ? nullptr : &*it;
}

} // namespace vjjjj::graph
