#pragma once
// The GUI's look in one place (UI_ARCHITECTURE.md §1). Colours, sizes and fonts are runtime data
// from the active theme pack (theme_pack.hpp; edited in the Theme panel): panels read
// theme::c().<colour> and never hard-code a colour. Only layout widths stay fixed here.

#include "theme_pack.hpp"

#include <imgui.h>

#include <algorithm>

namespace vjjjj::shell::theme {

// --- layout widths (not themed) -----------------------------------------------------------------
inline constexpr float kFxCategoryWidth = 110.0f; // FX Browser category column
inline constexpr float kFxBrowserNarrow = 380.0f; // below this pane width the categories become a combo
inline constexpr float kMacroKnobWidth = 130.0f;  // FX Chain header macro sliders

inline ImU32 with_alpha(ImVec4 c, float a) { return ImGui::GetColorU32(ImVec4(c.x, c.y, c.z, a)); }
// Scales the colour's own alpha by `a`.
inline ImU32 with_alpha(ImU32 c, float a) {
    const ImVec4 v = ImGui::ColorConvertU32ToFloat4(c);
    return ImGui::GetColorU32(ImVec4(v.x, v.y, v.z, v.w * std::clamp(a, 0.0f, 1.0f)));
}

// Writes the current theme (scaled) into ImGui's style. Cheap: call whenever the theme changes.
void apply_style();

} // namespace vjjjj::shell::theme
