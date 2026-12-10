#include "vjjjj/app/session_store.hpp"

#include "vjjjj/core/log.hpp"
#include "vjjjj/doc/serialize.hpp"

#include <fstream>
#include <sstream>
#include <system_error>

namespace vjjjj::app {
namespace {

namespace fs = std::filesystem;

std::string u8(const fs::path& p) {
    const std::u8string s = p.u8string();
    return std::string(s.begin(), s.end());
}
fs::path from_u8(const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); }

} // namespace

bool save_last_session(const fs::path& dir, const doc::Document& d, bool dirty) {
    std::error_code ec;
    fs::create_directories(dir, ec);
    doc::Document copy = d;
    doc::make_media_absolute(copy); // resolved against the project before file_path changes meaning
    if (auto r = doc::save_file(copy, u8(dir / L"last.vjjjj")); !r) {
        VJ_LOG_WARN("last session: {}", r.error());
        return false;
    }
    const fs::path meta = dir / L"last_session.txt", tmp = dir / L"last_session.txt.tmp";
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        f << "origin=" << d.file_path << "\n" << "dirty=" << (dirty ? 1 : 0) << "\n";
        if (!f) {
            VJ_LOG_WARN("last session: cannot write {}", u8(tmp));
            return false;
        }
    }
    fs::rename(tmp, meta, ec);
    if (ec) VJ_LOG_WARN("last session: cannot replace {} ({})", u8(meta), ec.message());
    return !ec;
}

std::optional<RestoredSession> load_last_session(const fs::path& dir) {
    std::ifstream f(dir / L"last_session.txt", std::ios::binary);
    if (!f) return std::nullopt;
    std::string origin, line;
    bool dirty = false;
    while (std::getline(f, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.rfind("origin=", 0) == 0) origin = line.substr(7);
        if (line == "dirty=1") dirty = true;
    }
    std::error_code ec;
    if (!dirty && !origin.empty() && fs::is_regular_file(from_u8(origin), ec)) {
        if (auto p = doc::load_file(origin)) return RestoredSession{std::move(*p), false};
    }
    auto d = doc::load_file(u8(dir / L"last.vjjjj"));
    if (!d) {
        VJ_LOG_WARN("last session: {}", d.error());
        return std::nullopt;
    }
    d->file_path = origin; // media paths are absolute, so this changes no reference
    return RestoredSession{std::move(*d), dirty};
}

} // namespace vjjjj::app
