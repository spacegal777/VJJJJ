#include "i18n.hpp"

#include <imgui.h> // ImHashStr (pure function, no context needed)
#include <imgui_internal.h>

#include <cstdio>
#include <deque>
#include <string>
#include <unordered_map>

namespace vjjjj::shell::i18n {
namespace {

Language g_language = Language::English;

// Translated strings live here for the whole run (pointers handed out stay valid).
struct Cache {
    std::unordered_map<std::string_view, const char*> table; // English -> Japanese
    std::unordered_map<const char*, const char*> tr;          // literal address -> result
    std::unordered_map<const char*, const char*> titles;
    std::deque<std::string> storage;
};

Cache& cache() {
    static Cache c = [] {
        Cache k;
        for (const Entry& e : japanese()) k.table.emplace(e.en, e.ja);
        return k;
    }();
    return c;
}

const char* translate(const char* en) {
    Cache& c = cache();
    const std::string_view s(en);
    const std::size_t cut = s.find("##");
    const std::string_view base = s.substr(0, cut);
    const auto it = c.table.find(base);
    if (it == c.table.end()) return en;
    if (cut == std::string_view::npos) return it->second;
    return c.storage.emplace_back(std::string(it->second) + std::string(s.substr(cut))).c_str();
}

} // namespace

void set_language(Language l) {
    if (l == g_language) return;
    g_language = l;
    Cache& c = cache();
    c.tr.clear();
    c.titles.clear(); // storage is kept: pointers from this frame may still be in use
}

Language language() { return g_language; }

const char* language_code(Language l) { return l == Language::Japanese ? "ja" : "en"; }

Language language_from_code(std::string_view code) { return code == "ja" ? Language::Japanese : Language::English; }

const char* tr(const char* en) {
    if (g_language == Language::English || !en) return en;
    Cache& c = cache();
    if (const auto it = c.tr.find(en); it != c.tr.end()) return it->second;
    const char* r = translate(en);
    c.tr.emplace(en, r);
    return r;
}

const char* panel_title(const char* name) {
    Cache& c = cache();
    if (const auto it = c.titles.find(name); it != c.titles.end()) return it->second;
    const char* r = c.storage.emplace_back(std::string(tr(name)) + "###" + name).c_str();
    c.titles.emplace(name, r);
    return r;
}

std::string panel_window(const char* name) { return std::string("###") + name; }

std::string migrate_layout(std::string ini, std::span<const char* const> panel_names) {
    for (const char* name : panel_names) {
        const std::string old_head = std::string("[Window][") + name + "]";
        const std::string new_head = std::string("[Window][###") + name + "]";
        for (std::size_t at = ini.find(old_head); at != std::string::npos; at = ini.find(old_head, at + new_head.size()))
            ini.replace(at, old_head.size(), new_head);
        char old_id[24], new_id[24];
        std::snprintf(old_id, sizeof(old_id), "Selected=0x%08X", ImHashStr(name));
        std::snprintf(new_id, sizeof(new_id), "Selected=0x%08X", ImHashStr(panel_window(name).c_str()));
        for (std::size_t at = ini.find(old_id); at != std::string::npos; at = ini.find(old_id, at + 1))
            ini.replace(at, std::string_view(old_id).size(), new_id);
    }
    return ini;
}

} // namespace vjjjj::shell::i18n
