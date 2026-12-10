#pragma once

#include <cstdint>
#include <filesystem>
#include <format>
#include <string>
#include <string_view>
#include <vector>

namespace vjjjj::core {

enum class LogLevel { Debug, Info, Warning, Error };

// Thread-safe logging to stderr (when the process has one), the debugger output, an optional log
// file and an in-memory history shown in the GUI.
// NOT for render/audio hot paths: it formats, allocates and takes a lock.
void log_message(LogLevel level, std::string_view message);

template <typename... Args>
void log(LogLevel level, std::format_string<Args...> fmt, Args&&... args) {
    log_message(level, std::format(fmt, std::forward<Args>(args)...));
}

// Also write every line to `path` (truncated). Returns false if the file cannot be opened.
bool set_log_file(const std::filesystem::path& path);
[[nodiscard]] std::filesystem::path log_file_path();

struct LogLine {
    LogLevel level = LogLevel::Info;
    std::string text;
};
inline constexpr std::size_t kLogHistory = 512;

// Number of lines logged so far (monotonic). Cheap: lets a viewer skip copying when nothing changed.
[[nodiscard]] std::uint64_t log_sequence();
// Copies the retained history (oldest first) if the lock is free; returns false (out unchanged)
// if another thread is logging right now. Never blocks.
bool try_copy_log(std::vector<LogLine>& out, std::uint64_t& sequence);

} // namespace vjjjj::core

#define VJ_LOG_DEBUG(...) ::vjjjj::core::log(::vjjjj::core::LogLevel::Debug, __VA_ARGS__)
#define VJ_LOG_INFO(...) ::vjjjj::core::log(::vjjjj::core::LogLevel::Info, __VA_ARGS__)
#define VJ_LOG_WARN(...) ::vjjjj::core::log(::vjjjj::core::LogLevel::Warning, __VA_ARGS__)
#define VJ_LOG_ERROR(...) ::vjjjj::core::log(::vjjjj::core::LogLevel::Error, __VA_ARGS__)
