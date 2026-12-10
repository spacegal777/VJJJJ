#include "theme_pack.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <format>
#include <fstream>

namespace vjjjj::shell::theme {

namespace {

using json = nlohmann::json;

ImVec4 v4(ImU32 c) { return ImGui::ColorConvertU32ToFloat4(c); }

constexpr std::array kColors = {
    ColorEntry{"error_text", "Error text", "Text", &Palette::error_text},
    ColorEntry{"warning_text", "Warning text", "Text", &Palette::warning_text},
    ColorEntry{"muted_text", "Muted text", "Text", &Palette::muted_text},
    ColorEntry{"accent_text", "Accent text", "Text", &Palette::accent_text},
    ColorEntry{"strong_text", "Strong text", "Text", &Palette::strong_text},
    ColorEntry{"playing_text", "Playing text", "Text", &Palette::playing_text},
    ColorEntry{"record_text", "Record text", "Text", &Palette::record_text},
    ColorEntry{"solo_button", "Solo button", "Text", &Palette::solo_button},
    ColorEntry{"playing", "Playing", "States", nullptr, &Palette::playing},
    ColorEntry{"playing_badge", "Playing badge", "States", nullptr, &Palette::playing_badge},
    ColorEntry{"playing_fill", "Playing fill", "States", nullptr, &Palette::playing_fill},
    ColorEntry{"pending", "Pending", "States", nullptr, &Palette::pending},
    ColorEntry{"pending_badge", "Pending badge", "States", nullptr, &Palette::pending_badge},
    ColorEntry{"target", "Target layer / focus", "States", nullptr, &Palette::target},
    ColorEntry{"trigger_badge", "MIDI / OSC badge", "States", nullptr, &Palette::trigger_badge},
    ColorEntry{"badge_text", "Badge text", "States", nullptr, &Palette::badge_text},
    ColorEntry{"cut", "Knife gesture", "States", nullptr, &Palette::cut},
    ColorEntry{"connect", "Connect gesture", "States", nullptr, &Palette::connect},
    ColorEntry{"beat_downbeat", "Downbeat light", "States", &Palette::beat_downbeat},
    ColorEntry{"beat", "Beat light", "States", &Palette::beat},
    ColorEntry{"cell_empty", "Empty cell", "Surfaces", nullptr, &Palette::cell_empty},
    ColorEntry{"cell_border", "Cell border", "Surfaces", nullptr, &Palette::cell_border},
    ColorEntry{"cell_text", "Cell text", "Surfaces", nullptr, &Palette::cell_text},
    ColorEntry{"cell_text_dim", "Cell text (dim)", "Surfaces", nullptr, &Palette::cell_text_dim},
    ColorEntry{"thumb_placeholder", "Thumbnail placeholder", "Surfaces", nullptr, &Palette::thumb_placeholder},
    ColorEntry{"hover_overlay", "Hover overlay", "Surfaces", nullptr, &Palette::hover_overlay},
    ColorEntry{"shade", "Shade (labels, bypassed)", "Surfaces", nullptr, &Palette::shade},
    ColorEntry{"key_label", "Key label", "Surfaces", nullptr, &Palette::key_label},
    ColorEntry{"track_bg", "Track background", "Timeline", nullptr, &Palette::track_bg},
    ColorEntry{"lane_bg", "Lane background", "Timeline", nullptr, &Palette::lane_bg},
    ColorEntry{"lane_active_bg", "Active lane", "Timeline", nullptr, &Palette::lane_active_bg},
    ColorEntry{"playhead", "Playhead", "Timeline", nullptr, &Palette::playhead},
    ColorEntry{"record_head", "Record head", "Timeline", nullptr, &Palette::record_head},
    ColorEntry{"grid_major", "Grid (major)", "Timeline", nullptr, &Palette::grid_major},
    ColorEntry{"grid_minor", "Grid (minor)", "Timeline", nullptr, &Palette::grid_minor},
    ColorEntry{"ruler_text", "Ruler text", "Timeline", nullptr, &Palette::ruler_text},
    ColorEntry{"curve", "Curve", "Timeline", nullptr, &Palette::curve},
    ColorEntry{"key", "Key", "Timeline", nullptr, &Palette::key},
    ColorEntry{"game_bg", "Field", "Beat Barrage", nullptr, &Palette::game_bg},
    ColorEntry{"game_frame", "Field frame", "Beat Barrage", nullptr, &Palette::game_frame},
    ColorEntry{"game_player", "Player", "Beat Barrage", nullptr, &Palette::game_player},
    ColorEntry{"game_hitbox", "Hitbox", "Beat Barrage", nullptr, &Palette::game_hitbox},
    ColorEntry{"game_shot", "Player shots", "Beat Barrage", nullptr, &Palette::game_shot},
    ColorEntry{"game_bullet_core", "Bullet core", "Beat Barrage", nullptr, &Palette::game_bullet_core},
    ColorEntry{"game_text", "Game text", "Beat Barrage", nullptr, &Palette::game_text},
    ColorEntry{"game_bullet_a", "Bullets 1", "Beat Barrage", nullptr, &Palette::game_bullet_a},
    ColorEntry{"game_bullet_b", "Bullets 2", "Beat Barrage", nullptr, &Palette::game_bullet_b},
    ColorEntry{"game_bullet_c", "Bullets 3", "Beat Barrage", nullptr, &Palette::game_bullet_c},
    ColorEntry{"game_bullet_d", "Bullets 4", "Beat Barrage", nullptr, &Palette::game_bullet_d},
    ColorEntry{"music_vinyl", "Vinyl", "Music", nullptr, &Palette::music_vinyl},
    ColorEntry{"music_groove", "Grooves", "Music", nullptr, &Palette::music_groove},
    ColorEntry{"music_sheen", "Reflections", "Music", nullptr, &Palette::music_sheen},
    ColorEntry{"music_label", "Label (no cover)", "Music", nullptr, &Palette::music_label},
    ColorEntry{"music_arm", "Tonearm", "Music", nullptr, &Palette::music_arm},
    ColorEntry{"music_spectrum", "Spectrum ring", "Music", nullptr, &Palette::music_spectrum},
    ColorEntry{"kb_key", "Key", "Keyboard", nullptr, &Palette::kb_key},
    ColorEntry{"kb_key_down", "Key held", "Keyboard", nullptr, &Palette::kb_key_down},
    ColorEntry{"kb_text", "Key text", "Keyboard", nullptr, &Palette::kb_text},
    ColorEntry{"kb_text_dim", "Key text (unassigned)", "Keyboard", nullptr, &Palette::kb_text_dim},
    ColorEntry{"kb_param", "Parameter keys", "Keyboard", nullptr, &Palette::kb_param},
    ColorEntry{"kb_cue", "Cue keys", "Keyboard", nullptr, &Palette::kb_cue},
    ColorEntry{"kb_clip", "Clip keys", "Keyboard", nullptr, &Palette::kb_clip},
    ColorEntry{"kb_seq", "Sequencer keys", "Keyboard", nullptr, &Palette::kb_seq},
    ColorEntry{"kb_section", "Section keys", "Keyboard", nullptr, &Palette::kb_section},
    ColorEntry{"kb_perform", "Perform mode", "Keyboard", nullptr, &Palette::kb_perform},
    ColorEntry{"maze_sky", "Ceiling", "Signal Maze", nullptr, &Palette::maze_sky},
    ColorEntry{"maze_floor", "Floor", "Signal Maze", nullptr, &Palette::maze_floor},
    ColorEntry{"maze_fog", "Fog", "Signal Maze", nullptr, &Palette::maze_fog},
    ColorEntry{"maze_wall", "Wall tint", "Signal Maze", nullptr, &Palette::maze_wall},
    ColorEntry{"maze_accent", "Accent wall tint", "Signal Maze", nullptr, &Palette::maze_accent},
    ColorEntry{"maze_exit", "Exit", "Signal Maze", nullptr, &Palette::maze_exit},
    ColorEntry{"maze_enemy_a", "Static", "Signal Maze", nullptr, &Palette::maze_enemy_a},
    ColorEntry{"maze_enemy_b", "Glitch", "Signal Maze", nullptr, &Palette::maze_enemy_b},
    ColorEntry{"maze_enemy_c", "Feedback", "Signal Maze", nullptr, &Palette::maze_enemy_c},
    ColorEntry{"maze_tape", "Tapes", "Signal Maze", nullptr, &Palette::maze_tape},
    ColorEntry{"maze_hud", "HUD", "Signal Maze", nullptr, &Palette::maze_hud},
};

constexpr std::array kSizes = {
    SizeEntry{"WindowPadding", "Window padding", nullptr, &ImGuiStyle::WindowPadding, 0, 30},
    SizeEntry{"FramePadding", "Frame padding", nullptr, &ImGuiStyle::FramePadding, 0, 20},
    SizeEntry{"ItemSpacing", "Item spacing", nullptr, &ImGuiStyle::ItemSpacing, 0, 20},
    SizeEntry{"ItemInnerSpacing", "Inner spacing", nullptr, &ImGuiStyle::ItemInnerSpacing, 0, 20},
    SizeEntry{"IndentSpacing", "Indent", &ImGuiStyle::IndentSpacing, nullptr, 0, 40},
    SizeEntry{"ScrollbarSize", "Scrollbar size", &ImGuiStyle::ScrollbarSize, nullptr, 4, 30},
    SizeEntry{"GrabMinSize", "Slider grab size", &ImGuiStyle::GrabMinSize, nullptr, 4, 30},
    SizeEntry{"WindowRounding", "Window rounding", &ImGuiStyle::WindowRounding, nullptr, 0, 16},
    SizeEntry{"ChildRounding", "Child rounding", &ImGuiStyle::ChildRounding, nullptr, 0, 16},
    SizeEntry{"FrameRounding", "Frame rounding", &ImGuiStyle::FrameRounding, nullptr, 0, 16},
    SizeEntry{"PopupRounding", "Popup rounding", &ImGuiStyle::PopupRounding, nullptr, 0, 16},
    SizeEntry{"ScrollbarRounding", "Scrollbar rounding", &ImGuiStyle::ScrollbarRounding, nullptr, 0, 16},
    SizeEntry{"GrabRounding", "Grab rounding", &ImGuiStyle::GrabRounding, nullptr, 0, 16},
    SizeEntry{"TabRounding", "Tab rounding", &ImGuiStyle::TabRounding, nullptr, 0, 16},
    SizeEntry{"WindowBorderSize", "Window border", &ImGuiStyle::WindowBorderSize, nullptr, 0, 3},
    SizeEntry{"FrameBorderSize", "Frame border", &ImGuiStyle::FrameBorderSize, nullptr, 0, 3},
    SizeEntry{"PopupBorderSize", "Popup border", &ImGuiStyle::PopupBorderSize, nullptr, 0, 3},
    SizeEntry{"TabBorderSize", "Tab border", &ImGuiStyle::TabBorderSize, nullptr, 0, 3},
};

const json* find(const json& j, const char* key) {
    if (!j.is_object()) return nullptr;
    auto it = j.find(key);
    return it == j.end() ? nullptr : &*it;
}

bool read_number(const json& parent, const char* key, const std::string& where, float& out, std::string& err) {
    const json* v = find(parent, key);
    if (!v) return true;
    if (!v->is_number()) {
        err = std::format("{}: expected a number", where);
        return false;
    }
    out = v->get<float>();
    return true;
}

bool read_color(const json& parent, const char* key, const std::string& where, ImVec4& out, std::string& err) {
    const json* v = find(parent, key);
    if (!v) return true;
    std::optional<ImVec4> c;
    if (v->is_string()) c = parse_color(v->get_ref<const std::string&>());
    if (!c) {
        err = std::format("{}: expected a colour like \"#RRGGBB\" or \"#RRGGBBAA\"", where);
        return false;
    }
    out = *c;
    return true;
}

bool read_string(const json& parent, const char* key, const std::string& where, std::string& out, std::string& err) {
    const json* v = find(parent, key);
    if (!v) return true;
    if (!v->is_string()) {
        err = std::format("{}: expected text", where);
        return false;
    }
    out = v->get<std::string>();
    return true;
}

int hex(char ch) {
    if (ch >= '0' && ch <= '9') return ch - '0';
    if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
    if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
    return -1;
}

std::string lower(std::string s) {
    for (char& ch : s) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return s;
}

} // namespace

std::span<const ColorEntry> color_entries() { return kColors; }
std::span<const SizeEntry> size_entries() { return kSizes; }

Theme default_theme() {
    Theme t;
    ImGui::StyleColorsDark(&t.style);
    t.style.WindowRounding = 3.0f;
    t.style.Colors[ImGuiCol_WindowBg].w = 0.92f; // floating panels over the output
    Palette& p = t.pal;
    p.error_text = {1.0f, 0.42f, 0.38f, 1.0f};
    p.solo_button = {0.85f, 0.62f, 0.12f, 1.0f};
    p.warning_text = {1.0f, 0.8f, 0.25f, 1.0f};
    p.muted_text = {0.6f, 0.6f, 0.6f, 1.0f};
    p.accent_text = {0.4f, 0.9f, 1.0f, 1.0f};
    p.playing_text = {0.45f, 0.9f, 0.55f, 1.0f};
    p.record_text = {1.0f, 0.25f, 0.25f, 1.0f};
    p.strong_text = {1.0f, 1.0f, 1.0f, 1.0f};
    p.beat_downbeat = {1.0f, 0.55f, 0.2f, 1.0f};
    p.beat = {0.4f, 0.85f, 1.0f, 1.0f};
    p.playing = IM_COL32(70, 220, 120, 255);
    p.playing_badge = IM_COL32(40, 150, 90, 230);
    p.playing_fill = IM_COL32(60, 200, 120, 110);
    p.pending = IM_COL32(255, 170, 40, 255);
    p.pending_badge = IM_COL32(200, 130, 30, 230);
    p.target = IM_COL32(255, 220, 120, 255);
    p.playhead = IM_COL32(255, 200, 60, 255);
    p.trigger_badge = IM_COL32(60, 90, 200, 220);
    p.cut = IM_COL32(255, 90, 80, 230);
    p.connect = IM_COL32(120, 220, 255, 230);
    p.badge_text = IM_COL32(255, 255, 255, 255);
    p.cell_empty = IM_COL32(28, 28, 32, 255);
    p.cell_border = IM_COL32(60, 60, 68, 255);
    p.thumb_placeholder = IM_COL32(40, 40, 46, 255);
    p.hover_overlay = IM_COL32(255, 255, 255, 28);
    p.shade = IM_COL32(0, 0, 0, 150);
    p.cell_text = IM_COL32(210, 210, 215, 255);
    p.cell_text_dim = IM_COL32(150, 150, 160, 255);
    p.key_label = IM_COL32(200, 200, 200, 200);
    p.track_bg = IM_COL32(40, 40, 48, 255);
    p.lane_bg = IM_COL32(22, 22, 24, 255);
    p.lane_active_bg = IM_COL32(28, 30, 38, 255);
    p.record_head = IM_COL32(255, 70, 70, 255);
    p.grid_major = IM_COL32(150, 150, 160, 255);
    p.grid_minor = IM_COL32(150, 150, 160, 120);
    p.ruler_text = IM_COL32(200, 200, 210, 255);
    p.curve = IM_COL32(90, 90, 100, 255);
    p.key = IM_COL32(240, 240, 250, 255);
    p.game_bg = IM_COL32(10, 8, 20, 235);
    p.game_frame = IM_COL32(120, 90, 200, 255);
    p.game_player = IM_COL32(255, 245, 230, 255);
    p.game_hitbox = IM_COL32(255, 60, 90, 255);
    p.game_shot = IM_COL32(140, 230, 255, 180);
    p.game_bullet_core = IM_COL32(255, 255, 255, 255);
    p.game_text = IM_COL32(235, 230, 255, 255);
    p.game_bullet_a = IM_COL32(255, 80, 150, 255);
    p.game_bullet_b = IM_COL32(90, 170, 255, 255);
    p.game_bullet_c = IM_COL32(120, 255, 170, 255);
    p.game_bullet_d = IM_COL32(255, 200, 70, 255);
    p.music_vinyl = IM_COL32(16, 16, 19, 255);
    p.music_groove = IM_COL32(70, 70, 82, 255);
    p.music_sheen = IM_COL32(220, 225, 255, 255);
    p.music_label = IM_COL32(200, 60, 90, 255);
    p.music_arm = IM_COL32(190, 192, 200, 255);
    p.music_spectrum = IM_COL32(120, 200, 255, 255);
    p.kb_key = IM_COL32(52, 54, 62, 255);
    p.kb_key_down = IM_COL32(255, 255, 255, 120);
    p.kb_text = IM_COL32(240, 240, 245, 255);
    p.kb_text_dim = IM_COL32(130, 132, 140, 255);
    p.kb_param = IM_COL32(150, 70, 200, 255);
    p.kb_cue = IM_COL32(40, 130, 210, 255);
    p.kb_clip = IM_COL32(40, 160, 110, 255);
    p.kb_seq = IM_COL32(210, 130, 30, 255);
    p.kb_section = IM_COL32(200, 50, 80, 255);
    p.kb_perform = IM_COL32(255, 70, 110, 255);
    p.maze_sky = IM_COL32(8, 6, 22, 255);
    p.maze_floor = IM_COL32(18, 10, 30, 255);
    p.maze_fog = IM_COL32(10, 6, 24, 255);
    p.maze_wall = IM_COL32(255, 255, 255, 255);
    p.maze_accent = IM_COL32(255, 120, 200, 255);
    p.maze_exit = IM_COL32(90, 255, 170, 255);
    p.maze_enemy_a = IM_COL32(200, 210, 255, 255);
    p.maze_enemy_b = IM_COL32(255, 70, 160, 255);
    p.maze_enemy_c = IM_COL32(255, 180, 40, 255);
    p.maze_tape = IM_COL32(120, 220, 255, 255);
    p.maze_hud = IM_COL32(235, 230, 255, 255);
    p.cell_rounding = 3.0f;
    t.extra = json::object();
    return t;
}

std::optional<ImVec4> parse_color(std::string_view s) {
    if (s.size() != 7 && s.size() != 9) return std::nullopt;
    if (s[0] != '#') return std::nullopt;
    int b[4] = {0, 0, 0, 255};
    for (std::size_t i = 0; i * 2 + 1 < s.size(); ++i) {
        const int hi = hex(s[1 + i * 2]), lo = hex(s[2 + i * 2]);
        if (hi < 0 || lo < 0) return std::nullopt;
        b[i] = hi * 16 + lo;
    }
    return ImVec4(b[0] / 255.0f, b[1] / 255.0f, b[2] / 255.0f, b[3] / 255.0f);
}

std::string format_color(ImVec4 c) {
    auto byte = [](float v) { return static_cast<int>(std::lround(std::clamp(v, 0.0f, 1.0f) * 255.0f)); };
    return std::format("#{:02x}{:02x}{:02x}{:02x}", byte(c.x), byte(c.y), byte(c.z), byte(c.w));
}

std::string to_json(const Theme& t) {
    json j = t.extra.is_object() ? t.extra : json::object();
    j["format"] = 1;
    j["name"] = t.name;
    j["scale"] = t.scale;
    json& fonts = j["fonts"];
    if (!fonts.is_object()) fonts = json::object();
    if (!fonts["ui"].is_object()) fonts["ui"] = json::object();
    if (!fonts["japanese"].is_object()) fonts["japanese"] = json::object();
    fonts["ui"]["file"] = t.ui_font;
    fonts["ui"]["size"] = t.font_size;
    fonts["japanese"]["file"] = t.jp_font;
    json& style = j["style"];
    if (!style.is_object()) style = json::object();
    for (const SizeEntry& e : kSizes) {
        if (e.f) style[e.key] = t.style.*(e.f);
        else style[e.key] = json::array({(t.style.*(e.v2)).x, (t.style.*(e.v2)).y});
    }
    style["CellRounding"] = t.pal.cell_rounding;
    json& imgui = j["imgui"];
    if (!imgui.is_object()) imgui = json::object();
    for (int i = 0; i < ImGuiCol_COUNT; ++i) imgui[ImGui::GetStyleColorName(i)] = format_color(t.style.Colors[i]);
    json& colors = j["colors"];
    if (!colors.is_object()) colors = json::object();
    for (const ColorEntry& e : kColors) colors[e.key] = format_color(e.v4 ? t.pal.*(e.v4) : v4(t.pal.*(e.u32)));
    return j.dump(2);
}

std::expected<Theme, std::string> from_json(std::string_view text) {
    json j = json::parse(text.begin(), text.end(), nullptr, false);
    if (j.is_discarded()) return std::unexpected(std::string("theme.json is not valid JSON"));
    if (!j.is_object()) return std::unexpected(std::string("theme.json must be a JSON object"));
    Theme t = default_theme();
    std::string err;
    if (!read_string(j, "name", "name", t.name, err)) return std::unexpected(err);
    if (!read_number(j, "scale", "scale", t.scale, err)) return std::unexpected(err);
    t.scale = std::clamp(t.scale, 0.5f, 3.0f);
    if (const json* fonts = find(j, "fonts")) {
        if (const json* ui = find(*fonts, "ui")) {
            if (!read_string(*ui, "file", "fonts.ui.file", t.ui_font, err)) return std::unexpected(err);
            if (!read_number(*ui, "size", "fonts.ui.size", t.font_size, err)) return std::unexpected(err);
        }
        if (const json* jp = find(*fonts, "japanese"))
            if (!read_string(*jp, "file", "fonts.japanese.file", t.jp_font, err)) return std::unexpected(err);
    }
    t.font_size = std::clamp(t.font_size, 6.0f, 48.0f);
    if (const json* style = find(j, "style")) {
        for (const SizeEntry& e : kSizes) {
            const std::string where = std::string("style.") + e.key;
            if (e.f) {
                if (!read_number(*style, e.key, where, t.style.*(e.f), err)) return std::unexpected(err);
                t.style.*(e.f) = std::clamp(t.style.*(e.f), e.min, e.max);
            } else if (const json* v = find(*style, e.key)) {
                if (!v->is_array() || v->size() != 2 || !(*v)[0].is_number() || !(*v)[1].is_number())
                    return std::unexpected(where + ": expected [x, y]");
                t.style.*(e.v2) = ImVec2(std::clamp((*v)[0].get<float>(), e.min, e.max), std::clamp((*v)[1].get<float>(), e.min, e.max));
            }
        }
        if (!read_number(*style, "CellRounding", "style.CellRounding", t.pal.cell_rounding, err)) return std::unexpected(err);
    }
    if (const json* imgui = find(j, "imgui")) {
        for (int i = 0; i < ImGuiCol_COUNT; ++i) {
            const char* name = ImGui::GetStyleColorName(i);
            if (!read_color(*imgui, name, std::string("imgui.") + name, t.style.Colors[i], err)) return std::unexpected(err);
        }
    }
    if (const json* colors = find(j, "colors")) {
        for (const ColorEntry& e : kColors) {
            const std::string where = std::string("colors.") + e.key;
            if (e.v4) {
                if (!read_color(*colors, e.key, where, t.pal.*(e.v4), err)) return std::unexpected(err);
            } else {
                ImVec4 c = v4(t.pal.*(e.u32));
                if (!read_color(*colors, e.key, where, c, err)) return std::unexpected(err);
                t.pal.*(e.u32) = ImGui::ColorConvertFloat4ToU32(c);
            }
        }
    }
    t.extra = std::move(j);
    return t;
}

ImGuiStyle scaled_style(const Theme& t) {
    ImGuiStyle s = t.style;
    if (t.scale != 1.0f) s.ScaleAllSizes(t.scale);
    return s;
}

FontKind font_file_kind(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    unsigned char m[4] = {};
    if (!in.read(reinterpret_cast<char*>(m), 4)) return FontKind::None;
    if (m[0] == 0 && m[1] == 1 && m[2] == 0 && m[3] == 0) return FontKind::Ttf;
    if (std::memcmp(m, "true", 4) == 0) return FontKind::Ttf;
    if (std::memcmp(m, "OTTO", 4) == 0) return FontKind::Otf;
    if (std::memcmp(m, "ttcf", 4) == 0) return FontKind::Ttc;
    return FontKind::None;
}

std::filesystem::path resolve_font(const std::string& file, const std::filesystem::path& pack_dir,
                                   const std::filesystem::path& windows_fonts) {
    if (file.empty()) return {};
    std::error_code ec;
    const std::filesystem::path p = u8path(file);
    if (p.is_absolute()) return std::filesystem::is_regular_file(p, ec) ? p : std::filesystem::path();
    for (const std::filesystem::path& base : {pack_dir, windows_fonts}) {
        if (base.empty()) continue;
        const std::filesystem::path q = base / p;
        if (std::filesystem::is_regular_file(q, ec)) return q;
    }
    return {};
}

std::vector<PackInfo> list_packs(const std::filesystem::path& root) {
    std::vector<PackInfo> out{{"Default", {}, true}};
    std::error_code ec;
    std::vector<PackInfo> found;
    if (!root.empty()) {
        for (const auto& e : std::filesystem::directory_iterator(root, ec)) {
            if (!e.is_directory(ec)) continue;
            if (!std::filesystem::is_regular_file(e.path() / L"theme.json", ec)) continue;
            std::string name = utf8(e.path().filename());
            if (lower(name) == "default") continue; // the built-in pack wins
            found.push_back({std::move(name), e.path(), false});
        }
    }
    std::ranges::sort(found, [](const PackInfo& a, const PackInfo& b) { return lower(a.name) < lower(b.name); });
    out.insert(out.end(), found.begin(), found.end());
    return out;
}

std::string sanitize_pack_name(std::string_view wanted, const std::vector<PackInfo>& existing) {
    std::string s;
    for (char ch : wanted) {
        const auto u = static_cast<unsigned char>(ch);
        if (u < 32 || std::string_view("\\/:*?\"<>|").find(ch) != std::string_view::npos) continue;
        s += ch;
    }
    while (!s.empty() && (s.back() == ' ' || s.back() == '.')) s.pop_back();
    while (!s.empty() && s.front() == ' ') s.erase(s.begin());
    if (s.empty()) s = "Theme";
    auto taken = [&](const std::string& n) {
        if (lower(n) == "default") return true;
        return std::ranges::any_of(existing, [&](const PackInfo& p) { return lower(p.name) == lower(n); });
    };
    if (!taken(s)) return s;
    for (int i = 2;; ++i) {
        std::string candidate = std::format("{} {}", s, i);
        if (!taken(candidate)) return candidate;
    }
}

std::filesystem::path u8path(std::string_view s) {
    return std::filesystem::path(std::u8string(reinterpret_cast<const char8_t*>(s.data()), s.size()));
}

std::string utf8(const std::filesystem::path& p) {
    const std::u8string u = p.u8string();
    return std::string(reinterpret_cast<const char*>(u.data()), u.size());
}

Theme& current() {
    static Theme t = default_theme();
    return t;
}

} // namespace vjjjj::shell::theme
