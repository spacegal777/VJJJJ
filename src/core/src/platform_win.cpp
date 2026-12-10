#include "vjjjj/core/platform.hpp"

#include <windows.h>
#include <share.h>

#include <cstdio>
#include <string>

namespace vjjjj::core::platform {

void debugger_output(const char* line) { OutputDebugStringA(line); }

bool debugger_present() { return IsDebuggerPresent() != FALSE; }

void debug_break() { __debugbreak(); }

std::string local_time_text() {
    SYSTEMTIME t;
    GetLocalTime(&t);
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%02u:%02u:%02u.%03u", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds);
    return buf;
}

std::FILE* open_shared_write(const std::filesystem::path& path) {
    return _wfsopen(path.c_str(), L"wb", _SH_DENYWR); // readable by viewers while open
}

std::expected<void, std::string> replace_file(const std::filesystem::path& source, const std::filesystem::path& target) {
    if (!MoveFileExW(source.wstring().c_str(), target.wstring().c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        return std::unexpected("error " + std::to_string(GetLastError()));
    }
    return {};
}

} // namespace vjjjj::core::platform
