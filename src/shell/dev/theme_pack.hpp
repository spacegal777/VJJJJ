#pragma once
// Theme packs (UI-T, ADR-037): the GUI's colours, sizes and fonts as runtime data.
// A pack is a folder <themes>/<name>/theme.json plus the font files it uses. "Default" is built
// in and read-only. Pure CPU: no ImGui context, no drawing, no Win32 (unit-tested).

#include <imgui.h>

#include <nlohmann/json.hpp>

#include <expected>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vjjjj::shell::theme {

// VJJJJ's own colours (the ImGui widget colours live in Theme::style.Colors).
struct Palette {
    // text colours (TextColored)
    ImVec4 error_text, solo_button, warning_text, muted_text, accent_text, playing_text, record_text, strong_text;
    ImVec4 beat_downbeat, beat; // tempo lights (alpha = glow)
    // state colours (draw lists)
    ImU32 playing, playing_badge, playing_fill, pending, pending_badge, target, playhead, trigger_badge, cut, connect, badge_text;
    // surfaces
    ImU32 cell_empty, cell_border, thumb_placeholder, hover_overlay, shade, cell_text, cell_text_dim, key_label;
    ImU32 track_bg, lane_bg, lane_active_bg, record_head, grid_major, grid_minor, ruler_text, curve, key;
    // Beat Barrage mini game
    ImU32 game_bg, game_frame, game_player, game_hitbox, game_shot, game_bullet_core, game_text;
    ImU32 game_bullet_a, game_bullet_b, game_bullet_c, game_bullet_d; // pattern colours
    // Music panel record
    ImU32 music_vinyl, music_groove, music_sheen, music_label, music_arm, music_spectrum;
    // Keyboard panel (ADR-044)
    ImU32 kb_key, kb_key_down, kb_text, kb_text_dim, kb_param, kb_cue, kb_clip, kb_seq, kb_section, kb_perform;
    // Signal Maze mini game (ADR-047)
    ImU32 maze_sky, maze_floor, maze_fog, maze_wall, maze_accent, maze_exit, maze_enemy_a, maze_enemy_b, maze_enemy_c, maze_tape, maze_hud;
    float cell_rounding = 3.0f; // clip / bin cells
};

struct Theme {
    std::string name = "Default";
    float scale = 1.0f;      // whole GUI (sizes and font)
    float font_size = 14.0f; // pixels at scale 1
    std::string ui_font;     // file name or path; empty = ImGui's built-in font
    std::string jp_font;     // merged Japanese glyphs; empty = Yu Gothic / Meiryo / MS Gothic
    ImGuiStyle style;        // unscaled sizes + ImGui colours
    Palette pal;
    nlohmann::json extra;    // the file as read: unknown keys are written back unchanged
};

// Today's development skin.
Theme default_theme();

std::string to_json(const Theme& t);
// Missing keys take the Default value; a key of the wrong type is an error naming that key.
std::expected<Theme, std::string> from_json(std::string_view text);

// "#RRGGBB" or "#RRGGBBAA" (hex, any case).
std::optional<ImVec4> parse_color(std::string_view s);
std::string format_color(ImVec4 c); // "#rrggbbaa"

// Every editable VJJJJ colour: exactly one of v4 / u32 is set.
struct ColorEntry {
    const char* key;   // JSON key under "colors"
    const char* label; // shown in the Theme panel
    const char* group;
    ImVec4 Palette::* v4 = nullptr;
    ImU32 Palette::* u32 = nullptr;
};
std::span<const ColorEntry> color_entries();

// Every editable size in ImGuiStyle: exactly one of f / v2 is set.
struct SizeEntry {
    const char* key; // JSON key under "style" (ImGuiStyle field name)
    const char* label;
    float ImGuiStyle::* f = nullptr;
    ImVec2 ImGuiStyle::* v2 = nullptr;
    float min = 0.0f, max = 20.0f;
};
std::span<const SizeEntry> size_entries();

// The style with the theme's scale applied (always from the unscaled style: never compounds).
ImGuiStyle scaled_style(const Theme& t);

// What a font file is, from its first bytes; None for anything else (never handed to ImGui).
enum class FontKind { None, Ttf, Otf, Ttc };
FontKind font_file_kind(const std::filesystem::path& file);
// A bare file name is looked up in the pack folder, then in the Windows fonts folder. Empty if
// not found.
std::filesystem::path resolve_font(const std::string& file, const std::filesystem::path& pack_dir,
                                   const std::filesystem::path& windows_fonts);

struct PackInfo {
    std::string name; // folder name (UTF-8)
    std::filesystem::path dir;
    bool builtin = false;
};
// Default first, then the folders of `root` that hold a theme.json, by name.
std::vector<PackInfo> list_packs(const std::filesystem::path& root);
// A folder name: no \ / : * ? " < > | or control characters, not empty, not taken.
std::string sanitize_pack_name(std::string_view wanted, const std::vector<PackInfo>& existing);

std::filesystem::path u8path(std::string_view utf8);
std::string utf8(const std::filesystem::path& p);

// The theme the GUI is drawn with (render thread only).
Theme& current();
inline const Palette& c() { return current().pal; }

} // namespace vjjjj::shell::theme
