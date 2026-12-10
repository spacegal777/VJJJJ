#include "vjjjj/core/platform.hpp"

#include <windows.h>
#include <share.h>
#include <shlobj.h>

#include <cstdlib>

#include <cstdio>
#include <string>

namespace vjjjj::core::platform {

void debugger_output(const char* line) { OutputDebugStringA(line); }

bool debugger_present() { return IsDebuggerPresent() != FALSE; }

void debug_break() { __debugbreak(); }

void set_thread_name(const char* name) {
    wchar_t wide[64] = {};
    for (int i = 0; i < 63 && name[i]; ++i) wide[i] = static_cast<wchar_t>(static_cast<unsigned char>(name[i]));
    SetThreadDescription(GetCurrentThread(), wide);
}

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

std::filesystem::path env_path(const char* name) {
    std::wstring wname;
    for (const char* c = name; *c; ++c) wname.push_back(static_cast<wchar_t>(static_cast<unsigned char>(*c)));
    wchar_t* v = nullptr;
    std::size_t len = 0;
    std::filesystem::path p;
    if (_wdupenv_s(&v, &len, wname.c_str()) == 0 && v && *v) p = v;
    std::free(v);
    return p;
}

namespace {
std::filesystem::path known_folder(REFKNOWNFOLDERID id) {
    PWSTR base = nullptr;
    std::filesystem::path p;
    if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &base))) p = base;
    CoTaskMemFree(base);
    return p;
}
} // namespace

std::filesystem::path user_data_dir() {
    std::filesystem::path base = env_path("LOCALAPPDATA");
    if (base.empty()) base = known_folder(FOLDERID_LocalAppData);
    return base.empty() ? base : base / L"VJJJJ";
}

std::filesystem::path user_cache_dir() { return user_data_dir(); }

std::filesystem::path documents_dir() {
    const std::filesystem::path docs = known_folder(FOLDERID_Documents);
    return docs.empty() ? docs : docs / L"VJJJJ";
}

std::expected<void, std::string> replace_file(const std::filesystem::path& source, const std::filesystem::path& target) {
    if (!MoveFileExW(source.wstring().c_str(), target.wstring().c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        return std::unexpected("error " + std::to_string(GetLastError()));
    }
    return {};
}

} // namespace vjjjj::core::platform
