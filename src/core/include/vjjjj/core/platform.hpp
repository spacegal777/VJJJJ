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

// Local wall-clock time as "HH:MM:SS.mmm" (log file prefix only; nodes never read the wall clock).
[[nodiscard]] std::string local_time_text();

// Opens `path` for writing (truncated) so that other programs can read it while it is open.
[[nodiscard]] std::FILE* open_shared_write(const std::filesystem::path& path);

// Atomically replaces `target` with `source` (same folder), flushing the data to disk first.
[[nodiscard]] std::expected<void, std::string> replace_file(const std::filesystem::path& source,
                                                            const std::filesystem::path& target);

} // namespace vjjjj::core::platform
