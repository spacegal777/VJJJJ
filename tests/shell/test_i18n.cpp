#include "i18n.hpp"

#include <imgui.h>
#include <imgui_internal.h>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <regex>
#include <set>
#include <sstream>
#include <string>
#include <vector>

using namespace vjjjj::shell::i18n;
namespace fs = std::filesystem;

namespace {
// printf conversions and std::format fields, in order.
std::vector<std::string> fields(const std::string& s) {
    std::vector<std::string> out;
    static const std::regex re(R"(%[-+ #0]*[0-9]*(?:\.[0-9]+)?(?:ll|l|z|h)?[diouxXfFeEgGcsp%]|\{[^{}]*\})");
    for (auto it = std::sregex_iterator(s.begin(), s.end(), re); it != std::sregex_iterator(); ++it) out.push_back(it->str());
    return out;
}

std::string unescape(const std::string& s) {
    std::string out;
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '\\' && i + 1 < s.size()) {
            const char c = s[++i];
            out += c == 'n' ? '\n' : c == 't' ? '\t' : c;
        } else {
            out += s[i];
        }
    }
    return out;
}

struct Restore {
    ~Restore() { set_language(Language::English); }
};
} // namespace

TEST_CASE("Japanese table: unique keys, same format fields, nothing empty", "[shell][i18n]") {
    std::set<std::string> keys;
    for (const Entry& e : japanese()) {
        INFO(e.en);
        REQUIRE(keys.insert(e.en).second);
        REQUIRE(std::string(e.ja).size() > 0);
        REQUIRE(fields(e.en) == fields(e.ja));
        REQUIRE(std::string(e.en).find("##") == std::string::npos);
    }
    REQUIRE(keys.size() > 250);
}

TEST_CASE("tr swaps labels, keeps ##ids and falls back to English", "[shell][i18n]") {
    Restore restore;
    static const char* kSave = "Save";
    static const char* kSaveId = "Save##chain";
    static const char* kUnknown = "Not in the table";
    REQUIRE(tr(kSave) == kSave); // English: the same pointer, no lookup
    set_language(Language::Japanese);
    REQUIRE(std::string(tr(kSave)) == "保存");
    REQUIRE(std::string(tr(kSaveId)) == "保存##chain");
    REQUIRE(tr(kUnknown) == kUnknown);
    REQUIRE(std::string(panel_title("Media Bin")) == "メディアビン###Media Bin");
    REQUIRE(std::string(panel_title("Unknown panel")) == "Unknown panel###Unknown panel");
    set_language(Language::English);
    REQUIRE(std::string(tr(kSaveId)) == kSaveId);
    REQUIRE(std::string(panel_title("Media Bin")) == "Media Bin###Media Bin");
    REQUIRE(language_from_code(language_code(Language::Japanese)) == Language::Japanese);
    REQUIRE(language_from_code("xx") == Language::English);
}

TEST_CASE("Old saved layouts are migrated to language-independent window ids", "[shell][i18n]") {
    char old_sel[32], new_sel[32];
    std::snprintf(old_sel, sizeof(old_sel), "Selected=0x%08X", ImHashStr("Media Bin"));
    std::snprintf(new_sel, sizeof(new_sel), "Selected=0x%08X", ImHashStr("###Media Bin"));
    const std::string ini = std::string("[Window][Media Bin]\nPos=0,0\nDockId=0x00000003,0\n\n[Window][Media Binder]\nPos=1,1\n\n"
                                        "[Docking][Data]\n  DockNode ID=0x00000003 ") + old_sel + "\n";
    const char* names[] = {"Media Bin", "Layers"};
    const std::string once = migrate_layout(ini, names);
    REQUIRE(once.find("[Window][###Media Bin]") != std::string::npos);
    REQUIRE(once.find("[Window][Media Binder]") != std::string::npos); // other windows untouched
    REQUIRE(once.find(new_sel) != std::string::npos);
    REQUIRE(once.find(old_sel) == std::string::npos);
    REQUIRE(migrate_layout(once, names) == once); // idempotent
}

TEST_CASE("Every label the GUI passes to tr() has a Japanese entry or is kept English on purpose", "[shell][i18n]") {
    // Numbers, units, ids and technical readouts stay English.
    static const std::set<std::string> kept = {
        "%.0f fps  %.2f ms", "%.1f BPM", "%d:%05.2f", "%s", "%s  %dx%d %s %.2f fps  %.1f / %.1f s  decoded %llu skipped %llu", "%s  %s",
        "%s  %ux%u  vsync %s", "%s  (%zu)", "%s -> %s", "%s = %.3f", "%s%s", "%zu", "(%s)", "1080p", "4K", "720p", "> %s", "A", "B",
        "BPM", "BPM %.1f  beat %.2f", "OSC", "OSC %s", "OSC UDP %u %s  messages %u", "S", "add_mod", "add_node", "add_search", "comp",
        "interval p50 %.2f p99 %.2f max %.2f ms  (refresh %.2f)", "missed refreshes %llu  slow frames %llu  D3D12 errors %u", "out >",
        "paste_menu", "render CPU %.2f ms  GPU %.2f ms  passes %u", "save_preset", "v", "written %llu  dropped %llu", "x", "x2",
        "~ %.3f"};
    std::set<std::string> keys;
    for (const Entry& e : japanese()) keys.insert(e.en);
    const fs::path dev = fs::path(VJJJJ_TEST_SHADER_DIR).parent_path() / "src" / "shell" / "dev";
    REQUIRE(fs::is_directory(dev));
    std::vector<std::string> missing;
    int checked = 0;
    for (const auto& e : fs::recursive_directory_iterator(dev)) {
        if (e.path().extension() != ".cpp" || e.path().filename() == "i18n_ja.cpp") continue;
        std::ifstream f(e.path(), std::ios::binary);
        std::stringstream ss;
        ss << f.rdbuf();
        const std::string src = ss.str();
        for (const char* fn : {"tr(", "trf(", "panel_title("}) {
            const std::string token(fn);
            for (std::size_t at = src.find(token); at != std::string::npos; at = src.find(token, at + 1)) {
                if (at > 0 && (std::isalnum(static_cast<unsigned char>(src[at - 1])) || src[at - 1] == '_')) continue; // e.g. str(
                // adjacent string literals form one label
                std::size_t i = at + token.size();
                std::string text;
                bool any = false;
                for (;;) {
                    while (i < src.size() && std::isspace(static_cast<unsigned char>(src[i]))) ++i;
                    if (i >= src.size() || src[i] != '"') break;
                    std::size_t j = i + 1;
                    while (j < src.size() && src[j] != '"') j += src[j] == '\\' ? 2 : 1;
                    text += src.substr(i + 1, j - i - 1);
                    any = true;
                    i = j + 1;
                }
                if (!any) continue;
                text = unescape(text.substr(0, text.find("##")));
                if (std::none_of(text.begin(), text.end(), [](char c) { return std::isalpha(static_cast<unsigned char>(c)) != 0; })) continue;
                ++checked;
                if (!keys.count(text) && !kept.count(text)) missing.push_back(e.path().filename().string() + ": " + text);
            }
        }
    }
    for (const std::string& m : missing) UNSCOPED_INFO(m);
    REQUIRE(missing.empty());
    REQUIRE(checked > 300);
}
