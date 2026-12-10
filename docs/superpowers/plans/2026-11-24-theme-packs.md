# Theme packs Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** GUI colours, sizes and fonts become runtime data, stored in theme packs and edited live in a Theme panel.

**Architecture:**
- A new static library `vjjjj_theme` (`src/shell/dev/theme_pack.*`) holds:
  - the `Theme` data;
  - the table of editable entries;
  - JSON reading and writing;
  - pack listing.
  It is pure CPU and links only imgui and nlohmann_json.
- Panels read `theme::c()` instead of `constexpr` constants.
- The GUI applies the theme to `ImGuiStyle`. It rebuilds fonts at the frame boundary.
- Pack file writes go through `ShellServices` (window thread).

**Tech Stack:** C++23 / MSVC, Dear ImGui 1.91.9 (docking), nlohmann_json, Catch2.

**Spec:** `docs/superpowers/specs/2026-11-24-theme-packs-design.md`

## Global Constraints

- Shell layer only. No engine, app or Document changes.
- No new dependencies.
- Pack root: `%LOCALAPPDATA%\VJJJJ\themes\`. `VJJJJ_THEME_DIR` overrides it. The active pack is
  stored in `themes\active.txt`.
- Colours are `#RRGGBB` or `#RRGGBBAA` (lower-case on write).
- `"format": 1`.
- The JSON groups are `scale`, `fonts.ui{file,size}`, `fonts.japanese{file}`, `style`, `imgui` and
  `colors`.
- Unknown keys are kept on save. Missing keys take the Default value.
- Default is built in and read-only.
- A font rebuild happens only on a font choice, on releasing the size or scale slider, on a pack
  switch, or on a reload. It may call `Device::wait_idle` once.
- The render thread does no file writes. Reads happen only on explicit actions, as presets do.

## Review Focus

- A font file that is not a font (a .txt renamed to .ttf) must not crash, even with the Debug
  ImGui asserts. Check the magic bytes before adding it; fall back to the default font with a
  message. Test: `font_file_kind` rejects garbage.
- A `theme.json` with one bad colour string: the whole load is refused, with a message naming the
  key. The current theme stays. Test: `from_json` error names the key.
- A pack name with `\ / : * ? " < > |` or an empty name. `sanitize_pack_name` strips them, and
  duplicates get " 2", " 3" and so on. Test.
- Scale applied twice must not compound. The style is always derived from the unscaled
  `Theme::style`. Test: `scaled_style(t, 2)` applied to the same theme twice gives the same
  padding.
- Unknown keys, nested or not, survive a round trip. Test.

---

### Task 1: Theme data, JSON and pack listing (+ tests)

**Files:**
- Create: `src/shell/dev/theme_pack.hpp`, `src/shell/dev/theme_pack.cpp`.
- Create: `tests/shell/test_theme.cpp`.
- Modify: `src/shell/dev/CMakeLists.txt` (library `vjjjj_theme`).
- Modify: `tests/CMakeLists.txt` (`vjjjj_shell_tests`).

**Interfaces (produces):**
- `struct Palette`:
  - The ImVec4 fields are the former ImVec4 constants (`error_text`, `warning_text`, ...).
  - The ImU32 fields are the former ImU32 constants (`playing`, `cell_empty`, ...).
  - It also has `float cell_rounding`.
- `struct Theme { std::string name; float scale; float font_size; std::string ui_font, jp_font; ImGuiStyle style; Palette pal; nlohmann::json extra; }`.
- `Theme default_theme()`.
- `std::string to_json(const Theme&)`.
- `std::expected<Theme, std::string> from_json(std::string_view)`.
- `std::optional<ImVec4> parse_color(std::string_view)` and `std::string format_color(ImVec4)`.
- `struct ColorEntry { const char* key; const char* label; const char* group; ImVec4 Palette::* v4; ImU32 Palette::* u32; }` and `std::span<const ColorEntry> color_entries()`.
- `struct SizeEntry { const char* key; const char* label; float ImGuiStyle::* f; ImVec2 ImGuiStyle::* v2; float min, max; }` and `std::span<const SizeEntry> size_entries()`.
- `ImGuiStyle scaled_style(const Theme&)`.
- `enum class FontKind { None, Ttf, Otf, Ttc }` and `FontKind font_file_kind(const std::filesystem::path&)`.
- `std::filesystem::path resolve_font(const std::string& file, const std::filesystem::path& pack_dir, const std::filesystem::path& windows_fonts)`.
- `struct PackInfo { std::string name; std::filesystem::path dir; bool builtin; }` and `std::vector<PackInfo> list_packs(const std::filesystem::path& root)` (Default first, then alphabetical).
- `std::string sanitize_pack_name(std::string_view, const std::vector<PackInfo>& existing)`.
- `Theme& current()` and `const Palette& c()`.

- [ ] Tests:
  - `default_theme` round-trips through JSON, and the output equals the input.
  - Missing keys take defaults: `{"colors":{"playing":"#ff0000"}}` gives `playing == IM_COL32(255,0,0,255)`, with the others at their defaults.
  - Unknown keys survive (`{"mine":{"x":1},"colors":{"zzz":"#000"}}`).
  - A bad colour gives an error containing `"colors.playing"`.
  - Bad JSON is an error.
  - `parse_color` accepts `#abc`? **No.** Only 6 or 8 hex digits are accepted.
  - The ImGui colour names come from `ImGui::GetStyleColorName`.
  - `scaled_style` does not compound.
  - `font_file_kind` reads a temporary garbage file as `None`, and `C:/Windows/Fonts/arial.ttf` as `Ttf` if it exists.
  - `sanitize_pack_name("a/b:c", {})` gives `"abc"`; with `"abc"` already present it gives `"abc 2"`; `""` gives `"Theme"`.
  - `list_packs` on a temporary folder: Default first, folders without `theme.json` are ignored.
- [ ] Implement it.
- [ ] Build and run the tests: `scripts/build.ps1`; `vjjjj_shell_tests` passes.

### Task 2: Panels read runtime theme values

**Files:**
- Modify: `src/shell/dev/theme.hpp`. Keep the layout widths `constexpr`. Remove the colour
  constants and include `theme_pack.hpp`.
- Modify: `src/shell/dev/theme.cpp`. It becomes `apply_style()`, which writes
  `scaled_style(current())` into `ImGui::GetStyle()`.
- Modify: `src/shell/dev/panels/*.cpp` and `src/shell/dev/gui.cpp`. Mechanical edits:
  - `theme::kXxx` becomes `theme::c().xxx` (snake case);
  - `kCellRounding` becomes `c().cell_rounding`;
  - `kFontSize` becomes `current().font_size`.
- [ ] Build. The app looks identical with the Default theme (screenshot compared with the current
  build).

### Task 3: Fonts, packs and persistence in the GUI

**Files:**
- Modify: `gui.hpp` and `gui.cpp`.
  - Font building moves into `void Gui::build_fonts()`.
  - Before `ImGui_ImplDX12_NewFrame`, when `font_request_` is set:
    `device_->wait_idle(); ImGui_ImplDX12_InvalidateDeviceObjects(); build_fonts(); ImGui_ImplDX12_CreateDeviceObjects();`
- Modify: `shell_services.hpp` and `shell_services.cpp`. `FileWrite` gains
  `enum class Op { Write, Remove, Copy, Recycle, Rename }` and `std::wstring other`:
  - Copy and Rename take a source or a target;
  - Recycle uses `SHFileOperationW` with `FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_SILENT`.
- Create: `src/shell/dev/panels/theme.cpp`. It holds the load, save, switch, duplicate, rename,
  delete and reload logic, and the panel.
- [ ] Start-up loads `active.txt` and that pack. A failure falls back to Default with a log
  warning, shown in the panel.

### Task 4: Theme panel

- Add `show_theme_` to `panels()` as "Theme", with the dock home
  `{"Inspector","FX Browser","Program"}`.
- The panel follows the spec sketch:
  - a pack combo with Duplicate / Rename / Delete / Open folder;
  - a dirty marker with Save (on Default: "Save as new pack...") / Revert / Reload;
  - Fonts, Size, Base (ImGui colours), States (VJJJJ colours) and a filter;
  - right-clicking an entry offers "Reset to Default".
- Switching or reloading while dirty opens the "Discard unsaved changes?" popup.
- [ ] In-app check (Release):
  - duplicate, edit a colour and the font, save;
  - restart: the pack is active;
  - a broken JSON gives a message;
  - a screenshot of the VJJJJ window.
  - Use `VJJJJ_THEME_DIR`, `VJJJJ_WORKSPACE_DIR` and `VJJJJ_PRESET_DIR` scratch folders.

### Task 5: Docs

- UI_ARCHITECTURE.md (themes).
- WORKSPACE_SYSTEM.md (panel).
- TECHNICAL_DECISIONS.md: ADR-037, Accepted.
- KNOWN_LIMITATIONS.md.
- ROADMAP.md (UI-T row and its verification).
- CLAUDE.md (`VJJJJ_THEME_DIR`).
