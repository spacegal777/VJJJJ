#pragma once
// Small OS-specific pieces of the GUI, one file per platform: shell_platform_win.cpp,
// shell_platform_mac.mm. Window, input and dialogs live in main_*.cpp / shell_services_*.cpp.

#include <cstdint>
#include <filesystem>
#include <vector>

namespace vjjjj::shell {

// Folder the system's fonts are in (theme packs name fonts relative to it).
std::filesystem::path system_fonts_dir();
// Fonts with Japanese glyphs, best first (the GUI merges the first usable one).
std::vector<std::filesystem::path> japanese_font_files();
// A PNG built into the executable ("LOGO", "BOSS"), decoded to RGBA8. False if missing.
bool load_embedded_png(const char* name, std::vector<std::uint8_t>& rgba, std::uint32_t& w, std::uint32_t& h);

extern const char* const kQuitShortcut;      // shown next to File > Quit
extern const char* const kSystemFontsLabel;  // heading of the system font list (has a tr() entry)

} // namespace vjjjj::shell
