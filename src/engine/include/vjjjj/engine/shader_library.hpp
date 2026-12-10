#pragma once

#include "vjjjj/core/mpmc_queue.hpp"
#include "vjjjj/graph/shader_meta.hpp"
#include "vjjjj/engine/gpu_context.hpp"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace vjjjj::engine {


// Result of compiling one shader file.
struct ShaderBuild {
    std::uint64_t key = 0;
    std::uint64_t generation = 0;
    bool ok = false;
    std::string error;
    graph::ShaderMeta meta;
    Pipeline pso;
    Pipeline compute_pso; // particles / compute2d simulation
};

// Background shader compilation and hot reload (VISUAL_GRAPH.md §5, REALTIME_ENGINE.md §5).
// The render thread asks for a file; a worker thread reads, parses, compiles (DXC) and creates the
// pipelines (shader_library_d3d12.cpp / shader_library_metal.mm), then keeps polling the file's modification time and rebuilds on change. The render thread
// only ever swaps in finished, successful builds; failures keep the previous version running.
class ShaderLibrary {
public:
    struct Entry {
        std::filesystem::path path;
        std::uint64_t generation = 0; // successful builds so far
        bool pending = true;          // first build not finished yet
        std::string error;            // last build error (empty if the last build succeeded)
        graph::ShaderMeta meta;       // from the last successful build
        Pipeline pso;
        Pipeline compute_pso;
    };

    ShaderLibrary(); // defined with the backend (Backend is incomplete here)
    ~ShaderLibrary();
    ShaderLibrary(const ShaderLibrary&) = delete;
    ShaderLibrary& operator=(const ShaderLibrary&) = delete;

    bool init(rhi::Device& device, GpuContext& gpu, std::string& error);
    void shutdown();

    // Render thread. Returns the entry for `path`, requesting a build on first use.
    const Entry& get(const std::filesystem::path& path);
    // Render thread, once per frame: adopt finished builds. Returns true if any entry changed.
    bool poll();
    [[nodiscard]] std::uint64_t change_counter() const { return changes_; }
    [[nodiscard]] const std::unordered_map<std::uint64_t, Entry>& entries() const { return entries_; }

    // Synchronous compile, for tests and tools. Returns the compiled object (DXIL on Windows,
    // SPIR-V on macOS) or an error. With a cache directory,
    // a successful result is stored there and found again on the next run (any thread).
    std::vector<std::uint8_t> compile_sync(const std::string& source, const wchar_t* target, std::string& error,
                                           const wchar_t* entry = L"main");

    // Disk cache of compiled objects (FX-1a). Set before init(); empty = no cache. The key covers the
    // full source after #include expansion, target, entry, compiler arguments and the
    // DXC build, so a stale entry is never used. Files: <dir>/<16 hex>.dxil (or .spv on macOS).
    void set_cache_dir(std::filesystem::path dir) { cache_dir_ = std::move(dir); }
    [[nodiscard]] std::uint64_t cache_hits() const { return cache_hits_.load(std::memory_order_relaxed); }
    [[nodiscard]] std::uint64_t cache_misses() const { return cache_misses_.load(std::memory_order_relaxed); }

private:
    struct Request {
        std::uint64_t key = 0;
        std::filesystem::path path;
    };
    void worker_main();
    std::unique_ptr<ShaderBuild> build(std::uint64_t key, const std::filesystem::path& path);

    // --- backend part (shader_library_d3d12.cpp / shader_library_metal.mm) ---
    struct Backend;
    bool init_backend(GpuContext& gpu, std::string& error);
    // DXC arguments after -E/-T (DXIL or SPIR-V), and how a cached object is recognised.
    [[nodiscard]] static std::vector<std::wstring> backend_args();
    [[nodiscard]] static bool object_valid(const std::vector<std::uint8_t>& object);
    [[nodiscard]] static const char* object_extension();
    // Compiles the entry points the pipeline kind needs and creates b.pso / b.compute_pso.
    bool build_pipelines(ShaderBuild& b, const graph::ShaderMeta& meta, const std::string& source, std::string& error);

    rhi::Device* device_ = nullptr;
    std::unique_ptr<Backend> backend_;
    std::filesystem::path cache_dir_;
    std::uint64_t compiler_id_ = 0; // DXC library size and time, part of every cache key
    std::atomic<std::uint64_t> cache_hits_{0}, cache_misses_{0};

    std::unordered_map<std::uint64_t, Entry> entries_; // render thread
    std::uint64_t changes_ = 0;

    core::MpmcQueue<Request*, 256> requests_;
    core::MpmcQueue<ShaderBuild*, 256> results_;
    std::atomic<bool> running_{false};
    std::mutex wake_mutex_; // worker-side sleep only; the render thread never waits on it
    std::condition_variable wake_;
    std::thread worker_;
};

[[nodiscard]] std::uint64_t path_key(const std::filesystem::path& p);

} // namespace vjjjj::engine
