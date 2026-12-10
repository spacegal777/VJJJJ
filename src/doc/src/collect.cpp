#include "vjjjj/doc/collect.hpp"

#include "vjjjj/doc/serialize.hpp"

#include <algorithm>
#include <cwctype>
#include <filesystem>
#include <map>
#include <set>
#include <system_error>

namespace vjjjj::doc {
namespace {

namespace fs = std::filesystem;

fs::path utf8_path(const std::string& s) {
    return fs::path(std::u8string(s.begin(), s.end()));
}
std::string path_utf8(const fs::path& p) {
    const std::u8string u = p.generic_u8string();
    return std::string(u.begin(), u.end());
}

// Windows paths compare without case.
std::wstring fold(const fs::path& p) {
    std::wstring w = p.lexically_normal().generic_wstring();
    for (wchar_t& c : w) c = static_cast<wchar_t>(std::towlower(c));
    return w;
}

bool is_shader_file(const std::string& path) {
    std::wstring ext = utf8_path(path).extension().wstring();
    for (wchar_t& c : ext) c = static_cast<wchar_t>(std::towlower(c));
    return ext == L".hlsl" || ext == L".hlsli" || ext == L".fx";
}

// True when `p` is `base` or below it.
bool is_inside(const fs::path& p, const fs::path& base) {
    const std::wstring a = fold(p), b = fold(base);
    if (b.empty() || a.size() < b.size() || a.compare(0, b.size(), b) != 0) return false;
    return a.size() == b.size() || b.back() == L'/' || a[b.size()] == L'/';
}

} // namespace

std::vector<std::string> referenced_media(const Document& d) {
    std::vector<std::string> out;
    std::set<std::wstring> seen;
    auto add = [&](const std::string& stored) {
        if (stored.empty() || is_shader_file(stored)) return;
        const std::string abs = resolve_media_path(d, stored);
        if (seen.insert(fold(utf8_path(abs))).second) out.push_back(abs);
    };
    for (const Node& n : d.nodes) {
        // Deck clips in clip order first, then the other media params (map order).
        for (const std::string& c : deck_clips(n)) add(c);
        for (const auto& [key, value] : n.params) {
            if (is_media_path_key(key) && value.is_string) add(value.s);
        }
    }
    for (const MediaBin& b : d.bins) {
        for (const BinSlot& s : b.slots) add(s.path);
    }
    for (const std::string& t : d.music.tracks) add(t);
    return out;
}

std::string collect_folder(const std::string& project_path) {
    const fs::path p = utf8_path(project_path);
    return path_utf8(p.parent_path() / (p.stem().wstring() + L"_media"));
}

CollectPlan plan_collect(const std::vector<std::string>& sources, const std::string& project_path) {
    CollectPlan plan;
    if (project_path.empty()) return plan;
    plan.folder = collect_folder(project_path);
    const fs::path folder = utf8_path(plan.folder);
    const fs::path project_dir = utf8_path(project_path).parent_path();
    std::set<std::wstring> taken; // destination names used by this plan
    for (const std::string& src : sources) {
        const fs::path s = utf8_path(src);
        std::error_code ec;
        if (!fs::is_regular_file(s, ec)) {
            plan.missing.push_back(src);
            continue;
        }
        if (is_inside(s, project_dir)) {
            ++plan.already_inside;
            continue;
        }
        const std::uint64_t bytes = fs::file_size(s, ec);
        if (ec) {
            plan.missing.push_back(src);
            continue;
        }
        const std::wstring stem = s.stem().wstring(), ext = s.extension().wstring();
        MediaCopy c{src, {}, bytes, false};
        for (int n = 1;; ++n) {
            const fs::path dest = folder / (n == 1 ? stem + ext : stem + L" (" + std::to_wstring(n) + L")" + ext);
            if (taken.count(fold(dest))) continue;
            std::error_code e2;
            if (fs::exists(dest, e2)) {
                // A copy from an earlier collect: reuse it when the size matches, else pick another name.
                if (fs::is_regular_file(dest, e2) && fs::file_size(dest, e2) == bytes) c.reuse = true;
                else continue;
            }
            taken.insert(fold(dest));
            c.dest = path_utf8(dest);
            break;
        }
        if (!c.reuse) plan.bytes_to_copy += bytes;
        plan.copies.push_back(std::move(c));
    }
    return plan;
}

CommandPtr relink_media(std::vector<MediaCopy> copies) {
    auto c = std::make_unique<Command>();
    c->label = "Collect media";
    c->edit = [copies = std::move(copies)](Document& d) {
        std::map<std::wstring, std::string> to;
        for (const MediaCopy& m : copies) to[fold(utf8_path(m.source))] = m.dest;
        bool changed = false;
        auto relink = [&](std::string& stored) {
            if (stored.empty()) return;
            const auto it = to.find(fold(utf8_path(resolve_media_path(d, stored))));
            if (it == to.end()) return;
            stored = make_stored_path(d.file_path, it->second);
            changed = true;
        };
        for (Node& n : d.nodes) {
            for (auto& [key, value] : n.params) {
                if (is_media_path_key(key) && value.is_string) relink(value.s);
            }
        }
        for (MediaBin& b : d.bins) {
            for (BinSlot& s : b.slots) relink(s.path);
        }
        for (std::string& t : d.music.tracks) relink(t);
        if (changed) ++d.value_version;
        return changed;
    };
    return c;
}

} // namespace vjjjj::doc
