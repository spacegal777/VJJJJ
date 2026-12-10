// Shader library, portable part: requests, worker thread, hot reload, disk cache and DXC.
// Pipeline creation is per backend: shader_library_d3d12.cpp, shader_library_metal.mm.
#include "vjjjj/engine/shader_library.hpp"

#include "vjjjj/core/log.hpp"
#include "vjjjj/core/platform.hpp"
#include "vjjjj/engine/dxc.hpp"

#include <chrono>
#include <cstring>
#include <cwchar>
#include <cwctype>
#include <format>
#include <fstream>
#include <functional>
#include <iterator>
#include <sstream>

namespace vjjjj::engine {
namespace fs = std::filesystem;

namespace {

std::string read_file(const fs::path& p, bool& ok) {
    std::ifstream f(p, std::ios::binary);
    ok = static_cast<bool>(f);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

fs::file_time_type mtime(const fs::path& p) {
    std::error_code ec;
    const auto t = fs::last_write_time(p, ec);
    return ec ? fs::file_time_type::min() : t;
}

} // namespace

std::uint64_t path_key(const fs::path& p) {
    std::error_code ec;
    fs::path c = fs::weakly_canonical(p, ec);
    std::wstring s = (ec ? p : c).wstring();
    for (auto& ch : s) ch = static_cast<wchar_t>(std::towlower(static_cast<std::wint_t>(ch)));
    std::uint64_t h = 1469598103934665603ULL;
    for (wchar_t ch : s) h = (h ^ static_cast<std::uint64_t>(ch)) * 1099511628211ULL;
    return h | 1;
}

bool ShaderLibrary::init(rhi::Device& device, GpuContext& gpu, std::string& error) {
    device_ = &device;
    {
        auto dxc = Dxc::create();
        if (!dxc) {
            error = dxc.error();
            return false;
        }
        compiler_id_ = dxc->compiler_id();
    }
    if (!cache_dir_.empty()) {
        std::error_code ec;
        fs::create_directories(cache_dir_, ec);
        if (ec) cache_dir_.clear(); // no cache rather than failing
    }
    if (!init_backend(gpu, error)) return false;
    running_.store(true);
    worker_ = std::thread([this] { worker_main(); });
    return true;
}

void ShaderLibrary::shutdown() {
    if (running_.exchange(false)) {
        wake_.notify_all();
        worker_.join();
        if (!cache_dir_.empty()) VJ_LOG_INFO("shader cache: {} hits, {} compiled", cache_hits(), cache_misses());
    }
    while (auto r = requests_.try_pop()) delete *r;
    while (auto r = results_.try_pop()) delete *r;
}

std::vector<std::uint8_t> ShaderLibrary::compile_sync(const std::string& source, const wchar_t* target, std::string& error,
                                                      const wchar_t* entry) {
    std::vector<std::wstring> args = {L"-E", entry, L"-T", target};
    for (std::wstring& a : backend_args()) args.push_back(std::move(a));
    // --- disk cache lookup (worker thread or start-up; never the render thread) ---
    fs::path cache_file;
    if (!cache_dir_.empty()) {
        std::uint64_t h = 1469598103934665603ULL ^ compiler_id_;
        auto mix = [&h](const void* p, std::size_t n) {
            const auto* b = static_cast<const unsigned char*>(p);
            for (std::size_t i = 0; i < n; ++i) h = (h ^ b[i]) * 1099511628211ULL;
        };
        mix(source.data(), source.size());
        for (const std::wstring& a : args) {
            mix(a.data(), a.size() * sizeof(wchar_t));
            mix("|", 1);
        }
        cache_file = cache_dir_ / std::format("{:016x}.{}", h, object_extension());
        std::ifstream in(cache_file, std::ios::binary);
        if (in) {
            std::vector<std::uint8_t> blob((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            // anything that is not a complete object (a torn write) is recompiled
            if (object_valid(blob)) {
                cache_hits_.fetch_add(1, std::memory_order_relaxed);
                return blob;
            }
        }
        cache_misses_.fetch_add(1, std::memory_order_relaxed);
    }
    auto dxc = Dxc::create();
    if (!dxc) {
        error = dxc.error();
        return {};
    }
    auto object = dxc->compile(source, args);
    if (!object) {
        error = object.error();
        return {};
    }
    if (!cache_file.empty()) {
        // write to a temporary name, then rename: a reader never sees a half-written file
        fs::path tmp = cache_file;
        tmp += std::format(".{}.tmp", std::hash<std::thread::id>{}(std::this_thread::get_id()));
        {
            std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
            out.write(reinterpret_cast<const char*>(object->data()), static_cast<std::streamsize>(object->size()));
        }
        std::error_code ec;
        fs::rename(tmp, cache_file, ec);
        if (ec) fs::remove(tmp, ec);
    }
    return std::move(*object);
}

std::unique_ptr<ShaderBuild> ShaderLibrary::build(std::uint64_t key, const fs::path& path) {
    auto b = std::make_unique<ShaderBuild>();
    b->key = key;
    bool ok = false;
    const std::string source = read_file(path, ok);
    if (!ok) {
        b->error = "cannot read " + path.string();
        return b;
    }
    auto meta = graph::parse_shader_meta(source);
    if (!meta) {
        b->error = meta.error();
        return b;
    }
    // Shared HLSL library: shaders/lib, found next to or one level above the shader's folder.
    const auto expanded = graph::expand_includes(source, {path.parent_path() / "lib", path.parent_path().parent_path() / "lib"},
                                                 path.filename().string());
    if (!expanded) {
        b->error = expanded.error();
        return b;
    }
    const std::string full = graph::build_shader_source(*meta, *expanded, path.filename().string());
    std::string err;
    const auto t0 = std::chrono::steady_clock::now();
    if (!build_pipelines(*b, *meta, full, err)) {
        b->pso = Pipeline();
        b->compute_pso = Pipeline();
        b->error = err;
        return b;
    }
    const auto ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    VJ_LOG_DEBUG("shader {} built in {:.1f} ms", path.filename().string(), ms);
    b->ok = true;
    b->meta = std::move(*meta);
    return b;
}

void ShaderLibrary::worker_main() {
    core::platform::set_thread_name("vjjjj.shaders");
    struct Watched {
        fs::path path;
        fs::file_time_type time = fs::file_time_type::min();
        bool built_once = false;
    };
    std::unordered_map<std::uint64_t, Watched> watched;
    // Newest change in a shader's lib folders, so editing an include rebuilds its users.
    auto lib_time = [](const fs::path& p) {
        fs::file_time_type newest = fs::file_time_type::min();
        for (const fs::path& dir : {p.parent_path() / "lib", p.parent_path().parent_path() / "lib"}) {
            std::error_code ec;
            for (const auto& e : fs::directory_iterator(dir, ec)) newest = std::max(newest, mtime(e.path()));
        }
        return newest;
    };
    while (running_.load(std::memory_order_acquire)) {
        while (auto r = requests_.try_pop()) {
            std::unique_ptr<Request> req(*r);
            watched.try_emplace(req->key, Watched{req->path});
        }
        for (auto& [key, w] : watched) {
            const auto t = std::max(mtime(w.path), lib_time(w.path));
            if (w.built_once && t == w.time) continue;
            // Wait a moment after a change so editors finish writing the file.
            if (w.built_once) std::this_thread::sleep_for(std::chrono::milliseconds(30));
            w.time = std::max(mtime(w.path), lib_time(w.path));
            w.built_once = true;
            auto b = build(key, w.path);
            ShaderBuild* raw = b.release();
            while (!results_.try_push(raw)) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        std::unique_lock lock(wake_mutex_);
        wake_.wait_for(lock, std::chrono::milliseconds(250));
    }
}

const ShaderLibrary::Entry& ShaderLibrary::get(const fs::path& path) {
    const std::uint64_t key = path_key(path);
    auto [it, inserted] = entries_.try_emplace(key);
    if (inserted) {
        it->second.path = path;
        if (requests_.try_push(new Request{key, path})) {
            wake_.notify_one(); // notify without holding the mutex: never blocks the render thread
        } else {
            it->second.pending = false;
            it->second.error = "shader request queue full";
        }
    }
    return it->second;
}

bool ShaderLibrary::poll() {
    bool changed = false;
    while (auto r = results_.try_pop()) {
        std::unique_ptr<ShaderBuild> b(*r);
        auto it = entries_.find(b->key);
        if (it == entries_.end()) continue;
        Entry& e = it->second;
        e.pending = false;
        if (b->ok) {
            if (e.pso) device_->defer_release(e.pso); // old pipeline may still be used by frames in flight
            if (e.compute_pso) device_->defer_release(e.compute_pso);
            e.pso = std::move(b->pso);
            e.compute_pso = std::move(b->compute_pso);
            e.meta = std::move(b->meta);
            e.error.clear();
            ++e.generation;
            VJ_LOG_INFO("shader ready: {} (build {})", e.path.filename().string(), e.generation);
        } else {
            e.error = b->error;
            VJ_LOG_WARN("shader {}: {}", e.path.filename().string(), e.error);
        }
        changed = true;
        ++changes_;
    }
    return changed;
}

} // namespace vjjjj::engine
