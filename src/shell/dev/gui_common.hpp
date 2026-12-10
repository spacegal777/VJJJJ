#pragma once
// Helpers shared by the GUI source files (gui.cpp and panels/*.cpp). Shell layer only.

#include "gui.hpp"
#include "i18n.hpp"
#include "shell_platform.hpp"
#include "theme.hpp"

#include "vjjjj/core/log.hpp"
#include "vjjjj/core/platform.hpp"
#include "vjjjj/doc/serialize.hpp"
#include "vjjjj/graph/layout.hpp"
#include "vjjjj/control/modulation.hpp"
#include "vjjjj/control/sequencer.hpp"
#include "vjjjj/control/timeline.hpp"

#include <imgui.h>
#include <imgui_node_editor.h>
#include <imgui_stdlib.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <format>

namespace ed = ax::NodeEditor;

namespace vjjjj::shell {

using i18n::panel_title;
using i18n::tr;
// std::format with a translated format string.
template <typename... A>
std::string trf(const char* fmt, const A&... a) {
    return std::vformat(tr(fmt), std::make_format_args(a...));
}

inline constexpr int kAtlasSize = 2048;
inline constexpr int kThumbCols = kAtlasSize / media::ThumbnailCache::kWidth;
inline constexpr int kThumbRows = kAtlasSize / media::ThumbnailCache::kHeight;

inline std::string file_label(const std::string& path) {
    const std::filesystem::path p(std::u8string(path.begin(), path.end()));
    const std::u8string stem = p.stem().u8string();
    return std::string(stem.begin(), stem.end());
}

inline std::vector<std::string> split_lines(const std::string& s) {
    std::vector<std::string> out;
    std::size_t start = 0;
    while (start <= s.size()) {
        const std::size_t end = s.find('\n', start);
        std::string line = s.substr(start, end == std::string::npos ? std::string::npos : end - start);
        if (!line.empty()) out.push_back(std::move(line));
        if (end == std::string::npos) break;
        start = end + 1;
    }
    return out;
}

inline bool is_media_file(const std::string& path) {
    std::string ext = std::filesystem::path(std::u8string(path.begin(), path.end())).extension().string();
    for (char& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    for (const char* e : {".mp4", ".mov", ".mkv", ".avi", ".webm", ".m4v", ".wmv", ".gif", ".png", ".jpg", ".jpeg", ".bmp", ".tif", ".tiff", ".webp"})
        if (ext == e) return true;
    return false;
}

inline std::wstring widen(const std::string& s) {
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<std::size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}

inline std::uint64_t pin_id(doc::ObjectId node, int index, bool output) {
    std::uint64_t h = node.value * 0x9E3779B97F4A7C15ULL;
    h ^= (static_cast<std::uint64_t>(index + 1) * 0xBF58476D1CE4E5B9ULL);
    h = (h << 1) | (output ? 1u : 0u);
    return h ? h : 2;
}

inline const char* kModTypes[] = {"lfo", "random", "midi_cc", "osc", "audio", "macro", "key", "pointer"};
inline const char* kModNames[] = {"LFO", "Random", "MIDI CC / Note", "OSC", "Audio", "Macro", "Key", "Pointer"};
inline constexpr int kModTypeCount = 8;
inline const char* kCurveNames[] = {"linear", "exponential", "logarithmic", "S-curve"};

inline graph::ParamDef def(const char* key, graph::ParamType t, float d, float mn, float mx, std::vector<std::string> opts = {}) {
    graph::ParamDef p;
    p.key = key;
    p.label = key;
    p.type = t;
    p.def = {d, 0, 0, 0};
    p.min = mn;
    p.max = mx;
    p.options = std::move(opts);
    return p;
}

inline std::vector<graph::ParamDef> modulator_params(const std::string& type) {
    using T = graph::ParamType;
    if (type == "lfo") return {def("shape", T::Enum, 0, 0, 4, {"Sine", "Triangle", "Saw", "Square", "Sample & Hold"}),
                               def("rate", T::Float, 0.5f, 0.01f, 10), def("sync", T::Bool, 0, 0, 1), def("phase", T::Float, 0, 0, 1)};
    if (type == "random") return {def("rate", T::Float, 1, 0.01f, 20), def("smooth", T::Bool, 1, 0, 1)};
    if (type == "midi_cc") return {def("channel", T::Int, 0, 0, 16), def("number", T::Int, 1, 0, 127), def("kind", T::Enum, 0, 0, 1, {"CC", "Note velocity"})};
    if (type == "osc") {
        auto p = def("address", T::String, 0, 0, 1);
        return {p};
    }
    if (type == "audio") {
        std::vector<std::string> bands = {"Low", "Mid", "High", "Level", "Beat (onset)"};
        for (int k = 0; k < 8; ++k)
            bands.push_back(std::format("Band {} ({:.0f}-{:.0f} Hz)", k + 1, control::audio_band_edge(k), control::audio_band_edge(k + 1)));
        return {def("band", T::Enum, 0, 0, 12, std::move(bands))};
    }
    if (type == "macro") return {def("value", T::Float, 0, 0, 1)};
    if (type == "key") return {def("key", T::String, 0, 0, 1), def("mode", T::Enum, 0, 0, 2, {"Hold", "Toggle", "One-shot"}),
                               def("attack", T::Float, 0, 0, 8), def("release", T::Float, 0, 0, 8)};
    if (type == "pointer") return {def("output", T::Enum, 0, 0, 3, {"X", "Y", "Pressed", "Speed"})};
    return {};
}

inline std::string timestamp_name() {
    const std::time_t t = std::time(nullptr);
    std::tm tm{};
    localtime_s(&tm, &t);
    char buf[64];
    std::strftime(buf, sizeof(buf), "vjjjj_%Y%m%d_%H%M%S.mp4", &tm);
    return buf;
}


// Blender-style number field: drag to change (full range across the field), Shift = 10x finer,
// Shift+Alt = 100x finer, click without dragging (or Ctrl+click) to type an exact value, which may go
// beyond the soft range. A bar shows where the value sits in the range.
inline bool fine_drag(const char* label, float* v, int components, float mn, float mx) {
    ImGuiIO& io = ImGui::GetIO();
    const float width = std::max(40.0f, ImGui::CalcItemWidth() / static_cast<float>(components));
    float speed = (mx - mn) / width;
    if (io.KeyShift) speed *= io.KeyAlt ? 0.01f : 0.1f;
    const int digits = std::clamp(static_cast<int>(std::ceil(-std::log10(std::max(speed, 1e-7f)))), 2, 6);
    char fmt[8];
    std::snprintf(fmt, sizeof(fmt), "%%.%df", digits);
    const ImGuiSliderFlags flags = ImGuiSliderFlags_NoSpeedTweaks | ImGuiSliderFlags_NoRoundToFormat;
    const bool changed = components == 1 ? ImGui::DragFloat(label, v, speed, mn, mx, fmt, flags)
                                         : ImGui::DragFloat2(label, v, speed, mn, mx, fmt, flags);
    if (components == 1 && mx > mn) {
        const ImVec2 a = ImGui::GetItemRectMin();
        const float t = std::clamp((*v - mn) / (mx - mn), 0.0f, 1.0f);
        const float h = ImGui::GetFrameHeight();
        ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(a.x, a.y + h - 3.0f), ImVec2(a.x + ImGui::CalcItemWidth() * t, a.y + h),
                                                  ImGui::GetColorU32(ImGuiCol_SliderGrabActive), 1.5f);
    }
    return changed;
}

} // namespace vjjjj::shell
