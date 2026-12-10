#pragma once
// File copy with progress and cancel for Collect Media, one file per platform:
// file_copy_win.cpp (CopyFileExW) and file_copy_mac.cpp (read/write loop).

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <string>

namespace vjjjj::app::detail {

enum class CopyOutcome { Ok, Cancelled, Failed };
struct CopyResult {
    CopyOutcome outcome = CopyOutcome::Failed;
    std::string error; // when Failed
};

// Copies `src` to `dest` through "<dest>.part", renamed to `dest` once complete (the .part file is
// removed on failure or cancel). `bytes_done` is set to base + bytes copied of this file.
CopyResult copy_with_progress(const std::filesystem::path& src, const std::filesystem::path& dest, const std::atomic<bool>& cancel,
                              std::atomic<std::uint64_t>& bytes_done, std::uint64_t base);

} // namespace vjjjj::app::detail
