#include "vjjjj/core/platform.hpp"

#include <fcntl.h>
#include <pthread.h>
#include <sys/sysctl.h>
#include <sys/time.h>
#include <unistd.h>

#include <cerrno>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <string>

namespace vjjjj::core::platform {

void debugger_output(const char*) {} // stderr already reaches Xcode / lldb

bool debugger_present() {
    // Apple Technical Q&A QA1361.
    int mib[4] = {CTL_KERN, KERN_PROC, KERN_PROC_PID, static_cast<int>(getpid())};
    kinfo_proc info{};
    std::size_t size = sizeof(info);
    if (sysctl(mib, 4, &info, &size, nullptr, 0) != 0) return false;
    return (info.kp_proc.p_flag & P_TRACED) != 0;
}

void debug_break() { __builtin_debugtrap(); }

void set_thread_name(const char* name) { pthread_setname_np(name); }

std::string local_time_text() {
    timeval tv{};
    gettimeofday(&tv, nullptr);
    std::tm t{};
    const std::time_t secs = tv.tv_sec;
    localtime_r(&secs, &t);
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%02d:%02d:%02d.%03d", t.tm_hour, t.tm_min, t.tm_sec, static_cast<int>(tv.tv_usec / 1000));
    return buf;
}

std::FILE* open_shared_write(const std::filesystem::path& path) {
    return std::fopen(path.c_str(), "wb"); // POSIX files are always readable by others while open
}

std::filesystem::path env_path(const char* name) {
    const char* v = std::getenv(name);
    return v && *v ? std::filesystem::path(v) : std::filesystem::path();
}

namespace {
std::filesystem::path home() { return env_path("HOME"); }
} // namespace

std::filesystem::path user_data_dir() {
    const auto h = home();
    return h.empty() ? h : h / "Library" / "Application Support" / "VJJJJ";
}

std::filesystem::path user_cache_dir() {
    const auto h = home();
    return h.empty() ? h : h / "Library" / "Caches" / "VJJJJ";
}

std::filesystem::path documents_dir() {
    const auto h = home();
    return h.empty() ? h : h / "Documents" / "VJJJJ";
}

std::expected<void, std::string> replace_file(const std::filesystem::path& source, const std::filesystem::path& target) {
    // Flush the data before the rename so a crash never leaves an empty project file.
    const int fd = ::open(source.c_str(), O_RDONLY);
    if (fd < 0) return std::unexpected(std::string(std::strerror(errno)));
    const bool synced = ::fcntl(fd, F_FULLFSYNC) == 0 || ::fsync(fd) == 0;
    ::close(fd);
    if (!synced) return std::unexpected(std::string("fsync: ") + std::strerror(errno));
    if (std::rename(source.c_str(), target.c_str()) != 0) return std::unexpected(std::string(std::strerror(errno)));
    return {};
}

} // namespace vjjjj::core::platform
