#include "vjjjj/core/assert.hpp"
#include "vjjjj/core/log.hpp"

#include <windows.h>

#include <atomic>
#include <cstdio>
#include <share.h>
#include <cstdlib>
#include <deque>
#include <mutex>
#include <string>

namespace vjjjj::core {
namespace {
std::mutex g_log_mutex;
std::FILE* g_file = nullptr;
std::filesystem::path g_file_path;
std::deque<LogLine> g_history;
std::atomic<std::uint64_t> g_sequence{0};

const char* level_name(LogLevel level) {
    switch (level) {
    case LogLevel::Debug: return "debug";
    case LogLevel::Info: return "info";
    case LogLevel::Warning: return "warn";
    case LogLevel::Error: return "error";
    }
    return "?";
}
} // namespace

void log_message(LogLevel level, std::string_view message) {
    std::string line = std::format("[vjjjj:{}] {}\n", level_name(level), message);
    std::scoped_lock lock(g_log_mutex);
    std::fputs(line.c_str(), stderr);
    std::fflush(stderr);
    OutputDebugStringA(line.c_str());
    if (g_file) {
        SYSTEMTIME t;
        GetLocalTime(&t);
        std::fprintf(g_file, "%02u:%02u:%02u.%03u %s", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds, line.c_str());
        std::fflush(g_file);
    }
    if (g_history.size() >= kLogHistory) g_history.pop_front();
    line.pop_back(); // newline
    g_history.push_back({level, std::move(line)});
    g_sequence.fetch_add(1, std::memory_order_release);
}

bool set_log_file(const std::filesystem::path& path) {
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    std::FILE* f = _wfsopen(path.c_str(), L"wb", _SH_DENYWR); // readable by viewers while open
    std::scoped_lock lock(g_log_mutex);
    if (g_file) std::fclose(g_file);
    g_file = f;
    g_file_path = f ? path : std::filesystem::path();
    return f != nullptr;
}

std::filesystem::path log_file_path() {
    std::scoped_lock lock(g_log_mutex);
    return g_file_path;
}

std::uint64_t log_sequence() { return g_sequence.load(std::memory_order_acquire); }

bool try_copy_log(std::vector<LogLine>& out, std::uint64_t& sequence) {
    std::unique_lock lock(g_log_mutex, std::try_to_lock);
    if (!lock.owns_lock()) return false;
    out.assign(g_history.begin(), g_history.end());
    sequence = g_sequence.load(std::memory_order_relaxed);
    return true;
}

void assert_fail(const char* expr, const char* message, const char* file, int line) {
    log(LogLevel::Error, "assertion failed: {} ({}) at {}:{}", expr, message, file, line);
    if (IsDebuggerPresent()) {
        __debugbreak();
    }
    std::abort();
}

} // namespace vjjjj::core
