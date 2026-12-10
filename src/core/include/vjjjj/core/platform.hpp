#pragma once

// Small OS services used by portable code (MAC_PORT.md step 1-2, ADR-049).
// One implementation file per platform: src/core/src/platform_win.cpp, platform_mac.cpp.
// None of these are for render/audio hot paths.

#include <cstdio>
#include <expected>
#include <filesystem>
#include <string>

namespace vjjjj::core::platform {

// Sends a line to the attached debugger's output window (no-op where there is none).
void debugger_output(const char* line);
[[nodiscard]] bool debugger_present();
// Breaks into the debugger. Only call when debugger_present() is true.
void debug_break();

// Names the calling thread for debuggers and profilers (ASCII, e.g. "vjjjj.render").
void set_thread_name(const char* name);

// Local wall-clock time as "HH:MM:SS.mmm" (log file prefix only; nodes never read the wall clock).
[[nodiscard]] std::string local_time_text();

// Opens `path` for writing (truncated) so that other programs can read it while it is open.
[[nodiscard]] std::FILE* open_shared_write(const std::filesystem::path& path);

// Value of an environment variable as a path; empty if unset or empty.
[[nodiscard]] std::filesystem::path env_path(const char* name);

// Per-user folders (created on demand by callers):
//   Windows: %LOCALAPPDATA%\VJJJJ for both; Documents\VJJJJ.
//   macOS:   ~/Library/Application Support/VJJJJ, ~/Library/Caches/VJJJJ, ~/Documents/VJJJJ.
// Empty if the base folder cannot be determined.
[[nodiscard]] std::filesystem::path user_data_dir();  // settings, session, themes, layouts, log
[[nodiscard]] std::filesystem::path user_cache_dir(); // shader cache and other rebuildable data
[[nodiscard]] std::filesystem::path documents_dir();  // user-visible files (FX presets)

// Atomically replaces `target` with `source` (same folder), flushing the data to disk first.
[[nodiscard]] std::expected<void, std::string> replace_file(const std::filesystem::path& source,
                                                            const std::filesystem::path& target);

} // namespace vjjjj::core::platform
