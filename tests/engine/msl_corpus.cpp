#include "msl_corpus.hpp"

#include "vjjjj/graph/shader_meta.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace vjjjj::test {
namespace fs = std::filesystem;

namespace {

std::string read_text(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

std::string narrow(const wchar_t* w) {
    std::string s;
    for (; *w; ++w) s += static_cast<char>(*w);
    return s;
}

} // namespace

MslCorpus translate_library(const engine::Dxc& dxc) {
    MslCorpus out;
    const fs::path root = VJJJJ_TEST_SHADER_DIR;
    std::vector<fs::path> files;
    for (const char* dir : {"builtin", "examples"}) {
        for (const auto& e : fs::directory_iterator(root / dir)) {
            if (e.path().extension() == ".hlsl") files.push_back(e.path());
        }
    }
    std::sort(files.begin(), files.end());
    out.files = files.size();
    for (const fs::path& p : files) {
        const std::string name = p.filename().string();
        const std::string src = read_text(p);
        const auto meta = graph::parse_shader_meta(src);
        if (!meta) {
            out.failures.push_back(name + " (metadata): " + meta.error());
            continue;
        }
        const auto expanded = graph::expand_includes(src, {p.parent_path() / "lib", p.parent_path().parent_path() / "lib"}, name);
        if (!expanded) {
            out.failures.push_back(name + " (include): " + expanded.error());
            continue;
        }
        const std::string full = graph::build_shader_source(*meta, *expanded, name);
        for (const engine::ShaderEntry& e : engine::shader_entries(meta->pipeline)) {
            const std::string entry = narrow(e.entry);
            const auto words = engine::compile_spirv(dxc, full, e);
            if (!words) {
                out.failures.push_back(name + " " + entry + " (SPIR-V): " + words.error());
                continue;
            }
            auto msl = engine::spirv_to_msl(*words, e.stage, entry);
            if (!msl) {
                out.failures.push_back(name + " " + entry + " (MSL): " + msl.error());
                continue;
            }
            out.stages.push_back({name, entry, e.stage, std::move(*msl)});
        }
    }
    return out;
}

} // namespace vjjjj::test
