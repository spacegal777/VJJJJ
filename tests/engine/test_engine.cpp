// GPU integration tests for the engine: shader compilation and hot reload, and rendering a graph
// to an offscreen target with pixel read-back. Run with the D3D12 debug layer.
#include "vjjjj/control/modulation.hpp"
#include "vjjjj/doc/commands.hpp"
#include "vjjjj/engine/flash_guard.hpp"
#include "vjjjj/engine/gpu_context.hpp"
#include "vjjjj/engine/graph_runtime.hpp"
#include "vjjjj/engine/shader_library.hpp"
#include "vjjjj/rhi/barrier.hpp"

#include <functional>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <thread>

using namespace vjjjj;
using Catch::Approx;
namespace fs = std::filesystem;

namespace {

float half_to_float(std::uint16_t h) {
    const std::uint32_t sign = (h & 0x8000u) << 16;
    std::uint32_t exp = (h >> 10) & 0x1F;
    std::uint32_t man = h & 0x3FF;
    std::uint32_t bits;
    if (exp == 0) {
        bits = sign; // zero / denormal treated as zero (enough for tests)
    } else if (exp == 31) {
        bits = sign | 0x7F800000u | (man << 13);
    } else {
        bits = sign | ((exp + 112) << 23) | (man << 13);
    }
    float f;
    std::memcpy(&f, &bits, 4);
    return f;
}

struct Fixture {
    std::unique_ptr<rhi::Device> device;
    engine::GpuContext gpu;
    engine::ShaderLibrary shaders;
    graph::NodeRegistry registry;
    rhi::ComPtr<ID3D12CommandAllocator> alloc;
    rhi::ComPtr<ID3D12GraphicsCommandList> cmd;
    std::uint64_t frame = 0;
    std::array<float, 4> mean{}; // average colour of the last rendered output
    std::vector<std::array<float, 4>> image; // last rendered output (RGBA16F outputs only)
    std::uint32_t image_w = 0;
    std::array<float, 4> at(std::uint32_t x, std::uint32_t y) const { return image[static_cast<std::size_t>(y) * image_w + x]; }
    double beats = 0.0;          // musical time passed to the graph
    double time_step = 0.5;      // engine seconds per rendered frame
    double delta = 1.0 / 60.0;   // frame delta passed to the graph
    const control::Modulation* modulation = nullptr; // mappings applied while rendering
    // Optional output stage after the graph (e.g. the flash guard); returns the texture to read.
    std::function<engine::Texture&(ID3D12GraphicsCommandList*, engine::Texture&)> post;

    Fixture() {
        auto d = rhi::Device::create({.debug_layer = true});
        REQUIRE(d.has_value());
        device = std::move(*d);
        std::string err;
        REQUIRE(gpu.init(*device, 1, err));
        REQUIRE(shaders.init(*device, gpu.root_signature(), gpu.root_signature_ex(), err));
        REQUIRE(registry.load(VJJJJ_TEST_SHADER_DIR).empty());
        REQUIRE(SUCCEEDED(device->d3d()->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&alloc))));
        REQUIRE(SUCCEEDED(device->d3d()->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, alloc.Get(), nullptr, IID_PPV_ARGS(&cmd))));
        cmd->Close();
    }

    // Waits until every requested shader finished building (or the timeout passes).
    void wait_shaders(const std::vector<fs::path>& paths, double seconds = 20.0) {
        const auto end = std::chrono::steady_clock::now() + std::chrono::duration<double>(seconds);
        while (std::chrono::steady_clock::now() < end) {
            shaders.poll();
            bool all = true;
            for (const auto& p : paths) all &= !shaders.get(p).pending;
            if (all) return;
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        FAIL("shaders did not finish building in time");
    }

    // Records one frame of `rt` and returns the RGBA of the output's center pixel.
    std::array<float, 4> render(engine::GraphRuntime& rt, const doc::Document& d) {
        alloc->Reset();
        cmd->Reset(alloc.Get(), nullptr);
        gpu.begin_frame(cmd.Get(), 0);
        rt.update(d, {});
        engine::FrameInputs in;
        in.time = time_step * static_cast<double>(frame);
        in.delta = delta;
        in.beats = beats;
        in.bpm = 120.0f;
        in.frame = frame++;
        in.modulation = modulation;
        rt.execute(cmd.Get(), d, in);
        engine::Texture& out = post ? post(cmd.Get(), rt.output()) : rt.output();

        D3D12_PLACED_SUBRESOURCE_FOOTPRINT fp{};
        UINT64 total = 0;
        const D3D12_RESOURCE_DESC td = out.res->GetDesc();
        device->d3d()->GetCopyableFootprints(&td, 0, 1, 0, &fp, nullptr, nullptr, &total);
        D3D12_HEAP_PROPERTIES hp{.Type = D3D12_HEAP_TYPE_READBACK};
        D3D12_RESOURCE_DESC bd{};
        bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        bd.Width = total;
        bd.Height = bd.DepthOrArraySize = bd.MipLevels = 1;
        bd.SampleDesc.Count = 1;
        bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        rhi::ComPtr<ID3D12Resource> rb;
        REQUIRE(SUCCEEDED(device->d3d()->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&rb))));
        gpu.transition(cmd.Get(), out, D3D12_RESOURCE_STATE_COPY_SOURCE);
        D3D12_TEXTURE_COPY_LOCATION dst{.pResource = rb.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
        dst.PlacedFootprint = fp;
        D3D12_TEXTURE_COPY_LOCATION src{.pResource = out.res.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
        src.SubresourceIndex = 0;
        cmd->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
        REQUIRE(SUCCEEDED(cmd->Close()));
        ID3D12CommandList* lists[] = {cmd.Get()};
        device->direct_queue()->ExecuteCommandLists(1, lists);
        device->wait_idle();
        device->collect_garbage();

        void* p = nullptr;
        rb->Map(0, nullptr, &p);
        const auto* row = static_cast<const std::uint8_t*>(p) + fp.Offset + (td.Height / 2) * fp.Footprint.RowPitch;
        std::array<float, 4> px{};
        if (td.Format == DXGI_FORMAT_R16G16B16A16_FLOAT) {
            const auto* h = reinterpret_cast<const std::uint16_t*>(row) + (td.Width / 2) * 4;
            for (int i = 0; i < 4; ++i) px[static_cast<std::size_t>(i)] = half_to_float(h[i]);
            mean = {};
            image.assign(static_cast<std::size_t>(td.Width) * td.Height, {});
            image_w = static_cast<std::uint32_t>(td.Width);
            for (UINT y = 0; y < td.Height; ++y) {
                const auto* r = reinterpret_cast<const std::uint16_t*>(static_cast<const std::uint8_t*>(p) + fp.Offset + y * fp.Footprint.RowPitch);
                for (UINT64 x = 0; x < td.Width; ++x)
                    for (int c = 0; c < 4; ++c) {
                        const float v = half_to_float(r[x * 4 + c]);
                        mean[static_cast<std::size_t>(c)] += v;
                        image[y * td.Width + x][static_cast<std::size_t>(c)] = v;
                    }
            }
            for (float& m : mean) m /= static_cast<float>(td.Width * td.Height);
        }
        rb->Unmap(0, nullptr);
        return px;
    }
};

doc::Node node(const char* type, doc::ParamMap p = {}) {
    doc::Node n;
    n.id = doc::ObjectId::generate();
    n.type = type;
    n.params = std::move(p);
    return n;
}

} // namespace

TEST_CASE("Every built-in shader compiles and builds a pipeline", "[engine][gpu]") {
    Fixture f;
    std::vector<fs::path> paths;
    for (const auto& e : fs::directory_iterator(fs::path(VJJJJ_TEST_SHADER_DIR) / "builtin")) paths.push_back(e.path());
    for (const auto& e : fs::directory_iterator(fs::path(VJJJJ_TEST_SHADER_DIR) / "examples")) paths.push_back(e.path());
    for (const auto& p : paths) (void)f.shaders.get(p);
    f.wait_shaders(paths);
    for (const auto& p : paths) {
        const auto& e = f.shaders.get(p);
        INFO(p.filename().string() << ": " << e.error);
        REQUIRE(e.pso != nullptr);
    }
    REQUIRE(f.device->validation_errors() == 0);
}

TEST_CASE("A graph renders: solid colour through colour correction to the output", "[engine][gpu]") {
    Fixture f;
    engine::GraphRuntime rt(f.gpu, f.shaders, f.registry);
    doc::Document d;
    d.settings.width = 64;
    d.settings.height = 36;
    doc::Node solid = node("vjjjj.gen.solid", {{"color", doc::Value::number(0.25f, 0.5f, 0.75f, 1.0f)}});
    doc::Node color = node("vjjjj.fx.color", {{"invert", doc::Value::number(1)}});
    doc::Node out = node("vjjjj.output");
    d.nodes = {solid, color, out};
    d.links = {{doc::ObjectId::generate(), solid.id, color.id, "src"}, {doc::ObjectId::generate(), color.id, out.id, "src"}};
    d.structure_version = 1;

    // While shaders compile, nodes pass input through; the frame must still render.
    (void)f.render(rt, d);
    f.wait_shaders({f.registry.find("vjjjj.gen.solid")->shader_path, f.registry.find("vjjjj.fx.color")->shader_path});
    const auto px = f.render(rt, d);
    REQUIRE(px[0] == Approx(0.75f).margin(0.01f));
    REQUIRE(px[1] == Approx(0.5f).margin(0.01f));
    REQUIRE(px[2] == Approx(0.25f).margin(0.01f));

    // Bypass the colour node: the solid colour passes through unchanged.
    d.nodes[1].bypass = true;
    ++d.structure_version;
    const auto bypassed = f.render(rt, d);
    REQUIRE(bypassed[0] == Approx(0.25f).margin(0.01f));
    REQUIRE(f.device->validation_errors() == 0);
}

TEST_CASE("Feedback state survives unrelated graph edits", "[engine][gpu]") {
    Fixture f;
    engine::GraphRuntime rt(f.gpu, f.shaders, f.registry);
    doc::Document d;
    d.settings.width = 32;
    d.settings.height = 32;
    // Solid 0.1 white into an additive feedback with no decay: brightness accumulates per frame.
    doc::Node solid = node("vjjjj.gen.solid", {{"color", doc::Value::number(0.1f, 0.1f, 0.1f, 1.0f)}});
    doc::Node fb = node("vjjjj.fx.feedback", {{"amount", doc::Value::number(1)}, {"zoom", doc::Value::number(1)},
                                              {"rotate", doc::Value::number(0)}, {"mode", doc::Value::number(1)}});
    doc::Node out = node("vjjjj.output");
    d.nodes = {solid, fb, out};
    d.links = {{doc::ObjectId::generate(), solid.id, fb.id, "src"}, {doc::ObjectId::generate(), fb.id, out.id, "src"}};
    d.structure_version = 1;
    f.wait_shaders({f.registry.find("vjjjj.gen.solid")->shader_path, f.registry.find("vjjjj.fx.feedback")->shader_path});
    float v = 0;
    for (int i = 0; i < 3; ++i) v = f.render(rt, d)[0];
    REQUIRE(v == Approx(0.3f).margin(0.02f));

    // Add an unconnected node: structure changes, the feedback buffer must not reset.
    d.nodes.push_back(node("vjjjj.gen.noise"));
    ++d.structure_version;
    v = f.render(rt, d)[0];
    REQUIRE(v == Approx(0.4f).margin(0.02f));
}

TEST_CASE("Posterize Time holds each picture until the next step", "[engine][gpu][fx]") {
    Fixture f;
    engine::GraphRuntime rt(f.gpu, f.shaders, f.registry);
    doc::Document d;
    d.settings.width = 32;
    d.settings.height = 32;
    doc::Node solid = node("vjjjj.gen.solid", {{"color", doc::Value::number(0.1f, 0.1f, 0.1f, 1.0f)}});
    doc::Node pt = node("vjjjj.fx.posterize_time", {{"rate", doc::Value::number(0)}, {"fps", doc::Value::number(1)},
                                                    {"amount", doc::Value::number(1)}});
    doc::Node out = node("vjjjj.output");
    d.nodes = {solid, pt, out};
    d.links = {{doc::ObjectId::generate(), solid.id, pt.id, "src"}, {doc::ObjectId::generate(), pt.id, out.id, "src"}};
    d.structure_version = 1;
    f.wait_shaders({f.registry.find("vjjjj.gen.solid")->shader_path, f.registry.find("vjjjj.fx.posterize_time")->shader_path});
    auto frame_with = [&](float v) {
        d.nodes[0].params["color"] = doc::Value::number(v, v, v, 1.0f);
        return f.render(rt, d)[0];
    };
    // The fixture advances engine time by 0.5 s per frame (delta 1/60 s): at 1 fps, even frames
    // cross a whole second (new picture) and odd frames hold the previous one.
    CHECK(frame_with(0.1f) == Approx(0.1f).margin(0.01f)); // t = 0: first picture
    CHECK(frame_with(0.2f) == Approx(0.1f).margin(0.01f)); // t = 0.5: held
    CHECK(frame_with(0.3f) == Approx(0.3f).margin(0.01f)); // t = 1.0: new picture
    CHECK(frame_with(0.4f) == Approx(0.3f).margin(0.01f)); // t = 1.5: held

    // Beat division: one picture per beat (120 bpm, 1/60 s per frame = 1/30 beat).
    d.nodes[1].params["rate"] = doc::Value::number(1);
    d.nodes[1].params["division"] = doc::Value::number(1);
    f.beats = 0.5;
    CHECK(frame_with(0.5f) == Approx(0.3f).margin(0.01f)); // inside a beat: held
    f.beats = 1.01;
    CHECK(frame_with(0.6f) == Approx(0.6f).margin(0.01f)); // crossed beat 1: new picture
    f.beats = 1.5;
    CHECK(frame_with(0.7f) == Approx(0.6f).margin(0.01f));
    REQUIRE(f.device->validation_errors() == 0);
}

TEST_CASE("Shader hot reload keeps the last good version on errors", "[engine][gpu]") {
    Fixture f;
    const fs::path dir = fs::temp_directory_path() / ("vjjjj_test_" + std::to_string(GetCurrentProcessId()));
    fs::create_directories(dir);
    const fs::path file = dir / "live.hlsl";
    auto write = [&](const char* body) {
        std::ofstream(file, std::ios::binary | std::ios::trunc)
            << "/*@vjjjj { \"params\": [ { \"key\": \"k\" } ] } */\nfloat4 main(VJ_PSIn i) : SV_Target { " << body << " }\n";
        // Make sure the modification time changes even on coarse file systems.
        fs::last_write_time(file, fs::last_write_time(file) + std::chrono::seconds(2));
    };
    auto wait_for = [&](auto pred) {
        const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        while (std::chrono::steady_clock::now() < end) {
            f.shaders.poll();
            if (pred(f.shaders.get(file))) return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
        return false;
    };

    write("return float4(k, 0, 0, 1);");
    (void)f.shaders.get(file);
    REQUIRE(wait_for([](const auto& e) { return e.generation == 1; }));

    write("return float4(k, 0, 0, 1) syntax error here");
    REQUIRE(wait_for([](const auto& e) { return !e.error.empty(); }));
    REQUIRE(f.shaders.get(file).pso != nullptr); // previous build still in use
    REQUIRE(f.shaders.get(file).generation == 1);

    write("return float4(0, k, 0, 1);");
    REQUIRE(wait_for([](const auto& e) { return e.generation == 2 && e.error.empty(); }));
    f.shaders.shutdown();
    std::error_code ec;
    fs::remove_all(dir, ec);
}

TEST_CASE("GPU particles simulate and draw; 3D primitives render with depth; text renders", "[engine][gpu]") {
    Fixture f;
    engine::GraphRuntime rt(f.gpu, f.shaders, f.registry);
    doc::Document d;
    d.settings.width = 160;
    d.settings.height = 90;
    doc::Node parts = node("vjjjj.gen.particles", {{"count", doc::Value::number(4096)}, {"emitter", doc::Value::number(3)},
                                                   {"size", doc::Value::number(6)}});
    doc::Node out = node("vjjjj.output");
    d.nodes = {parts, out};
    d.links = {{doc::ObjectId::generate(), parts.id, out.id, "src"}};
    d.structure_version = 1;
    f.wait_shaders({f.registry.find("vjjjj.gen.particles")->shader_path});
    REQUIRE(f.shaders.get(f.registry.find("vjjjj.gen.particles")->shader_path).compute_pso != nullptr);
    for (int i = 0; i < 4; ++i) (void)f.render(rt, d);
    REQUIRE(f.mean[0] > 0.01f); // particles were drawn

    // 3D primitive with a solid-colour texture input.
    doc::Node solid = node("vjjjj.gen.solid", {{"color", doc::Value::number(1, 0, 0, 1)}});
    doc::Node mesh = node("vjjjj.3d.primitive", {{"shape", doc::Value::number(0)}, {"ambient", doc::Value::number(1)},
                                                  {"background", doc::Value::number(0, 0, 1, 1)}});
    d.nodes = {solid, mesh, out};
    d.links = {{doc::ObjectId::generate(), solid.id, mesh.id, "tex"}, {doc::ObjectId::generate(), mesh.id, out.id, "src"}};
    ++d.structure_version;
    f.wait_shaders({f.registry.find("vjjjj.3d.primitive")->shader_path, f.registry.find("vjjjj.gen.solid")->shader_path});
    const auto center = f.render(rt, d);
    REQUIRE(center[0] > 0.5f);  // sphere in the middle, red from the texture
    REQUIRE(center[2] < 0.1f);
    REQUIRE(f.mean[2] > 0.2f);  // blue background around it

    // Text: rasterised on a worker thread, appears after a few frames.
    doc::Node text = node("vjjjj.gen.text", {{"text", doc::Value::string("TEST")}, {"size", doc::Value::number(400)}});
    d.nodes = {text, out};
    d.links = {{doc::ObjectId::generate(), text.id, out.id, "src"}};
    ++d.structure_version;
    f.wait_shaders({fs::path(VJJJJ_TEST_SHADER_DIR) / "builtin" / "text_compose.hlsl"});
    float coverage = 0;
    for (int i = 0; i < 200 && coverage <= 0.01f; ++i) {
        (void)f.render(rt, d);
        coverage = f.mean[3];
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    REQUIRE(coverage > 0.01f);
    REQUIRE(f.device->validation_errors() == 0);
}

TEST_CASE("Integrated speed parameters accumulate without jumps when the speed changes", "[engine]") {
    auto meta = graph::parse_shader_meta(R"(/*@vjjjj { "params": [ { "key": "spin", "default": 0, "integrate": true } ] } */)");
    REQUIRE(meta.has_value());
    std::vector<engine::NodeRuntime::Phase> phases;
    doc::ParamMap resolved;
    engine::FrameInputs in;
    in.delta = 0.5;
    in.bpm = 120.0f; // 1 beat per 0.5 s
    resolved["spin"] = doc::Value::number(1.0f);
    engine::GraphRuntime::integrate_phases(phases, resolved, *meta, in);
    engine::GraphRuntime::integrate_phases(phases, resolved, *meta, in);
    REQUIRE(resolved["spin"].v[1] == Catch::Approx(1.0f)); // 1 turn/s for 1 s
    REQUIRE(resolved["spin"].v[2] == Catch::Approx(2.0f)); // 2 beats
    resolved["spin"] = doc::Value::number(4.0f);           // speed changes: phase continues from 1
    engine::GraphRuntime::integrate_phases(phases, resolved, *meta, in);
    REQUIRE(resolved["spin"].v[1] == Catch::Approx(3.0f));
    REQUIRE(resolved["spin"].v[0] == 4.0f);                // the raw value is untouched
}

namespace {
// 24-bit uncompressed BMP filled with one colour (FFmpeg decodes it like any other image clip).
fs::path write_bmp(const char* name, std::uint8_t r, std::uint8_t g, std::uint8_t b) {
    const fs::path path = fs::temp_directory_path() / name;
    const int w = 32, h = 32, row = w * 3;
    const std::uint32_t size = 54 + static_cast<std::uint32_t>(row * h);
    std::vector<std::uint8_t> f(size, 0);
    auto put32 = [&](std::size_t at, std::uint32_t v) { std::memcpy(&f[at], &v, 4); };
    f[0] = 'B';
    f[1] = 'M';
    put32(2, size);
    put32(10, 54);
    put32(14, 40);
    put32(18, static_cast<std::uint32_t>(w));
    put32(22, static_cast<std::uint32_t>(h));
    f[26] = 1;
    f[28] = 24;
    for (std::size_t i = 54; i + 2 < f.size(); i += 3) {
        f[i] = b;
        f[i + 1] = g;
        f[i + 2] = r;
    }
    std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(f.data()), static_cast<std::streamsize>(f.size()));
    return path;
}

std::string utf8(const fs::path& p) {
    const std::u8string s = p.u8string();
    return std::string(s.begin(), s.end());
}

// Renders until the centre pixel is close to `want` (clips open asynchronously).
bool render_until(Fixture& f, engine::GraphRuntime& rt, const doc::Document& d, std::array<float, 3> want, int frames = 400) {
    for (int i = 0; i < frames; ++i) {
        const auto px = f.render(rt, d);
        if (std::abs(px[0] - want[0]) < 0.03f && std::abs(px[1] - want[1]) < 0.03f && std::abs(px[2] - want[2]) < 0.03f) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return false;
}
} // namespace

TEST_CASE("Clip deck switches clips with cut and crossfade transitions", "[engine][gpu][deck]") {
    Fixture f;
    engine::GraphRuntime rt(f.gpu, f.shaders, f.registry);
    const fs::path red = write_bmp("vjjjj_test_red.bmp", 255, 0, 0);
    const fs::path blue = write_bmp("vjjjj_test_blue.bmp", 0, 0, 255);
    doc::Document d;
    d.settings.width = 64;
    d.settings.height = 64;
    doc::Node deck = node(graph::kDeckType, {{"clip.0", doc::Value::string(utf8(red))},
                                            {"clip.1", doc::Value::string(utf8(blue))},
                                            {"transition", doc::Value::number(0)}});
    doc::Node out = node("vjjjj.output");
    d.nodes = {deck, out};
    d.links = {{doc::ObjectId::generate(), deck.id, out.id, "src"}};
    d.structure_version = 1;
    f.wait_shaders({f.registry.shader_dir() / "builtin" / "deck_mix.hlsl"});
    REQUIRE(render_until(f, rt, d, {1, 0, 0}));      // clip 1 plays

    d.nodes[0].params["active"] = doc::Value::number(1); // cut to clip 2
    ++d.value_version;
    REQUIRE(render_until(f, rt, d, {0, 0, 1}));

    // Crossfade over 4 beats back to clip 1: halfway shows both clips mixed.
    d.nodes[0].params["transition"] = doc::Value::number(1);
    d.nodes[0].params["duration"] = doc::Value::number(4);
    d.nodes[0].params["active"] = doc::Value::number(0);
    ++d.value_version;
    f.beats = 10.0;
    for (int i = 0; i < 200; ++i) { // wait until the incoming clip has its first frame (fade starts at beat 10)
        (void)f.render(rt, d);
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    f.beats = 12.0;
    const auto mid = f.render(rt, d);
    REQUIRE(mid[0] == Approx(0.5f).margin(0.03f));
    REQUIRE(mid[2] == Approx(0.5f).margin(0.03f));
    f.beats = 14.5;
    REQUIRE(render_until(f, rt, d, {1, 0, 0}, 5));
    REQUIRE(f.device->validation_errors() == 0);
}

TEST_CASE("Layer Mix composites layers with opacity and the A/B crossfader", "[engine][gpu]") {
    Fixture f;
    engine::GraphRuntime rt(f.gpu, f.shaders, f.registry);
    doc::Document d;
    d.settings.width = 32;
    d.settings.height = 32;
    doc::Node red = node("vjjjj.gen.solid", {{"color", doc::Value::number(1, 0, 0, 1)}});
    doc::Node blue = node("vjjjj.gen.solid", {{"color", doc::Value::number(0, 0, 1, 1)}});
    doc::Node mix = node("vjjjj.mix.layers", {{"opacity2", doc::Value::number(0.5f)}, {"side2", doc::Value::number(1)}});
    doc::Node out = node("vjjjj.output");
    d.nodes = {red, blue, mix, out};
    d.links = {{doc::ObjectId::generate(), red.id, mix.id, "layer1"},
               {doc::ObjectId::generate(), blue.id, mix.id, "layer2"},
               {doc::ObjectId::generate(), mix.id, out.id, "src"}};
    d.structure_version = 1;
    f.wait_shaders({f.registry.find("vjjjj.gen.solid")->shader_path, f.registry.find("vjjjj.mix.layers")->shader_path});
    const auto half = f.render(rt, d);
    REQUIRE(half[0] == Approx(0.5f).margin(0.02f));
    REQUIRE(half[2] == Approx(0.5f).margin(0.02f));
    d.nodes[2].params["crossfader"] = doc::Value::number(1); // full B: the A-side layer 2 disappears
    ++d.value_version;
    const auto b_only = f.render(rt, d);
    REQUIRE(b_only[0] == Approx(1.0f).margin(0.02f));
    REQUIRE(b_only[2] == Approx(0.0f).margin(0.02f));
    REQUIRE(f.device->validation_errors() == 0);
}

TEST_CASE("Idle effects at their identity values pass the input through without rendering", "[engine][gpu][fx]") {
    Fixture f;
    engine::GraphRuntime rt(f.gpu, f.shaders, f.registry);
    doc::Document d;
    d.settings.width = 32;
    d.settings.height = 32;
    doc::Node red = node("vjjjj.gen.solid", {{"color", doc::Value::number(1, 0, 0, 1)}});
    doc::Node flash = node("vjjjj.fx.flash", {{"intensity", doc::Value::number(0)}, {"trigger", doc::Value::number(2)}, {"hit", doc::Value::number(1)}});
    doc::Node out = node("vjjjj.output");
    d.nodes = {red, flash, out};
    d.links = {{doc::ObjectId::generate(), red.id, flash.id, "src"}, {doc::ObjectId::generate(), flash.id, out.id, "src"}};
    d.structure_version = 1;
    f.wait_shaders({f.registry.find("vjjjj.gen.solid")->shader_path, f.registry.find("vjjjj.fx.flash")->shader_path});
    const auto idle = f.render(rt, d);
    REQUIRE(rt.node(flash.id)->skipped);
    REQUIRE(idle[0] == Approx(1.0f).margin(0.01f));
    REQUIRE(idle[1] == Approx(0.0f).margin(0.01f));
    d.nodes[1].params["intensity"] = doc::Value::number(1); // a manual white hit
    ++d.value_version;
    const auto hit = f.render(rt, d);
    REQUIRE_FALSE(rt.node(flash.id)->skipped);
    REQUIRE(hit[1] == Approx(1.0f).margin(0.01f));
    REQUIRE(f.device->validation_errors() == 0);
}

TEST_CASE("An effect's on/off amount skips it at 0 and crossfades it with its input in between", "[engine][gpu][fx]") {
    Fixture f;
    engine::GraphRuntime rt(f.gpu, f.shaders, f.registry);
    doc::Document d;
    d.settings.width = 32;
    d.settings.height = 32;
    doc::Node red = node("vjjjj.gen.solid", {{"color", doc::Value::number(1, 0, 0, 1)}});
    doc::Node flash = node("vjjjj.fx.flash", {{"intensity", doc::Value::number(1)}, {"trigger", doc::Value::number(2)}, {"hit", doc::Value::number(1)}});
    doc::Node out = node("vjjjj.output");
    d.nodes = {red, flash, out};
    d.links = {{doc::ObjectId::generate(), red.id, flash.id, "src"}, {doc::ObjectId::generate(), flash.id, out.id, "src"}};
    doc::Modulator knob;
    knob.id = doc::ObjectId::generate();
    knob.type = "macro";
    knob.params["value"] = doc::Value::number(0);
    d.modulators = {knob};
    d.mappings = {{doc::ObjectId::generate(), knob.id, flash.id, engine::kEffectOnKey, 0, 0.0f, 1.0f, doc::MapMode::Replace}};
    d.structure_version = 1;
    f.wait_shaders({f.registry.find("vjjjj.gen.solid")->shader_path, f.registry.find("vjjjj.fx.flash")->shader_path,
                    f.registry.shader_dir() / "builtin" / "wet_mix.hlsl"});
    control::Modulation mod;
    f.modulation = &mod;
    const auto at = [&](float v) {
        d.modulators[0].params["value"] = doc::Value::number(v);
        ++d.value_version;
        mod.evaluate(d, {0.0, 0.0}, {});
        return f.render(rt, d);
    };
    const auto off = at(0.0f);
    REQUIRE(rt.node(flash.id)->skipped);
    REQUIRE(off[0] == Approx(1.0f).margin(0.01f));
    REQUIRE(off[1] == Approx(0.0f).margin(0.01f));
    const auto half = at(0.5f);
    REQUIRE_FALSE(rt.node(flash.id)->skipped);
    REQUIRE(half[0] == Approx(1.0f).margin(0.02f));
    REQUIRE(half[1] == Approx(0.5f).margin(0.02f));
    const auto on = at(1.0f);
    REQUIRE(on[1] == Approx(1.0f).margin(0.01f));
    // Without a mapping the effect is simply on.
    d.mappings.clear();
    ++d.value_version;
    mod.evaluate(d, {0.0, 0.0}, {});
    REQUIRE(f.render(rt, d)[1] == Approx(1.0f).margin(0.01f));
    REQUIRE(f.device->validation_errors() == 0);
}

TEST_CASE("Every FX library effect renders a few frames without errors or NaNs", "[engine][gpu][fx]") {
    Fixture f;
    std::vector<fs::path> paths;
    std::vector<std::string> types;
    for (const graph::NodeTypeDesc& t : f.registry.types()) {
        if (t.type.rfind("vjjjj.fx.", 0) != 0 || t.kind != graph::NodeKind::Shader) continue;
        types.push_back(t.type);
        paths.push_back(t.shader_path);
    }
    REQUIRE(types.size() >= 30);
    paths.push_back(f.registry.find("vjjjj.gen.gradient")->shader_path);
    f.wait_shaders(paths, 60.0);
    for (const std::string& type : types) {
        INFO(type);
        engine::GraphRuntime rt(f.gpu, f.shaders, f.registry);
        doc::Document d;
        d.settings.width = 64;
        d.settings.height = 36;
        doc::Node gen = node("vjjjj.gen.gradient");
        doc::Node fx = node(type.c_str());
        doc::Node out = node("vjjjj.output");
        d.nodes = {gen, fx, out};
        const graph::NodeTypeDesc* desc = f.registry.find(type);
        d.links = {{doc::ObjectId::generate(), gen.id, fx.id, desc->meta.inputs.empty() ? "src" : desc->meta.inputs[0]},
                   {doc::ObjectId::generate(), fx.id, out.id, "src"}};
        d.structure_version = 1;
        for (int k = 0; k < 4; ++k) {
            f.beats += 0.37;
            (void)f.render(rt, d);
            REQUIRE(rt.node(fx.id)->error.empty());
            for (float m : f.mean) REQUIRE(std::isfinite(m));
        }
    }
    REQUIRE(f.device->validation_errors() == 0);
}

TEST_CASE("Flash counter counts opposing luminance swings per second", "[engine][flash]") {
    engine::FlashCounter c(0.1f);
    // 10 Hz black/white toggling for 2 s at 60 fps: 20 transitions per second = 10 flashes per second
    double t = 0.0;
    for (int k = 0; k < 120; ++k, t += 1.0 / 60.0) c.add(t, (static_cast<int>(t * 20.0) % 2) ? 1.0f : 0.0f);
    REQUIRE(c.flashes_per_second(t) >= 9.0f);
    REQUIRE(c.flashes_per_second(t) <= 11.0f);
    // small changes below the threshold are not flashes
    engine::FlashCounter calm(0.1f);
    t = 0.0;
    for (int k = 0; k < 120; ++k, t += 1.0 / 60.0) calm.add(t, 0.5f + 0.04f * static_cast<float>(k % 2));
    REQUIRE(calm.flashes_per_second(t) == 0.0f);
    // a slow fade (one swing per second) is under 1 flash per second
    engine::FlashCounter slow(0.1f);
    t = 0.0;
    for (int k = 0; k < 240; ++k, t += 1.0 / 60.0) slow.add(t, 0.5f + 0.5f * static_cast<float>(std::sin(t * 3.14159)));
    REQUIRE(slow.flashes_per_second(t) <= 1.0f);
}

TEST_CASE("Flash guard: Warn leaves a strobe alone, Limit smooths it below the flash threshold", "[engine][gpu][flash]") {
    Fixture f;
    const fs::path dir = fs::path(VJJJJ_TEST_SHADER_DIR) / "builtin";
    engine::FlashGuard guard(f.gpu, f.shaders, dir / "flash_probe.hlsl", dir / "flash_limit.hlsl");
    engine::GraphRuntime rt(f.gpu, f.shaders, f.registry);
    doc::Document d;
    d.settings.width = 32;
    d.settings.height = 32;
    doc::Node solid = node("vjjjj.gen.solid", {{"color", doc::Value::number(0, 0, 0, 1)}});
    doc::Node out = node("vjjjj.output");
    d.nodes = {solid, out};
    d.links = {{doc::ObjectId::generate(), solid.id, out.id, "src"}};
    d.structure_version = 1;
    f.wait_shaders({f.registry.find("vjjjj.gen.solid")->shader_path, dir / "flash_probe.hlsl", dir / "flash_limit.hlsl"});
    double t = 0.0;
    std::uint64_t frame = 0;
    auto mode = engine::FlashGuard::Mode::Warn;
    f.post = [&](ID3D12GraphicsCommandList* cmd, engine::Texture& o) -> engine::Texture& {
        guard.measure(cmd, o, mode, t, frame);
        return guard.limit(cmd, o, mode, 3.0f, 1.0 / 60.0);
    };
    auto run = [&](int frames, std::vector<float>& reds) {
        for (int k = 0; k < frames; ++k, ++frame, t += 1.0 / 60.0) {
            const float v = (frame / 3) % 2 ? 1.0f : 0.0f; // 10 Hz square wave
            d.nodes[0].params["color"] = doc::Value::number(v, v, v, 1);
            ++d.value_version;
            reds.push_back(f.render(rt, d)[0]);
        }
    };
    std::vector<float> warn;
    run(120, warn);
    REQUIRE(guard.state().flashes_per_second > 8.0f);
    REQUIRE_FALSE(guard.state().limiting);
    float warn_swing = 0.0f;
    for (std::size_t k = 1; k < warn.size(); ++k) warn_swing = std::max(warn_swing, std::abs(warn[k] - warn[k - 1]));
    REQUIRE(warn_swing > 0.9f); // untouched

    mode = engine::FlashGuard::Mode::Limit;
    std::vector<float> lim;
    run(240, lim);
    REQUIRE(guard.state().limiting);
    float lo = 1.0f, hi = 0.0f;
    for (std::size_t k = lim.size() - 60; k < lim.size(); ++k) {
        lo = std::min(lo, lim[k]);
        hi = std::max(hi, lim[k]);
    }
    REQUIRE(hi - lo < 0.1f); // the last second stays under the flash threshold
    REQUIRE(f.device->validation_errors() == 0);
}

TEST_CASE("History effects read their input from earlier frames", "[engine][gpu][fx]") {
    Fixture f;
    engine::GraphRuntime rt(f.gpu, f.shaders, f.registry);
    doc::Document d;
    d.settings.width = 32;
    d.settings.height = 32;
    doc::Node solid = node("vjjjj.gen.solid", {{"color", doc::Value::number(0, 0, 0, 1)}});
    doc::Node echo = node("vjjjj.fx.echo", {{"mode", doc::Value::number(1)}, {"delay", doc::Value::number(2)}});
    doc::Node out = node("vjjjj.output");
    d.nodes = {solid, echo, out};
    d.links = {{doc::ObjectId::generate(), solid.id, echo.id, "src"}, {doc::ObjectId::generate(), echo.id, out.id, "src"}};
    d.structure_version = 1;
    f.wait_shaders({f.registry.find("vjjjj.gen.solid")->shader_path, f.registry.find("vjjjj.fx.echo")->shader_path,
                    f.registry.shader_dir() / "builtin" / "history_write.hlsl"});
    // Frame k shows grey 0.05 k; RGB delay takes green from 2 frames ago and blue from 4.
    std::array<float, 4> px{};
    for (int k = 0; k < 8; ++k) {
        const float v = 0.05f * static_cast<float>(k);
        d.nodes[0].params["color"] = doc::Value::number(v, v, v, 1);
        ++d.value_version;
        px = f.render(rt, d);
    }
    REQUIRE(px[0] == Approx(0.35f).margin(0.01f));
    REQUIRE(px[1] == Approx(0.25f).margin(0.01f));
    REQUIRE(px[2] == Approx(0.15f).margin(0.01f));
    REQUIRE(f.device->validation_errors() == 0);
}

TEST_CASE("Pixel sort orders each run of a line by brightness", "[engine][gpu][fx]") {
    Fixture f;
    engine::GraphRuntime rt(f.gpu, f.shaders, f.registry);
    doc::Document d;
    d.settings.width = 64;
    d.settings.height = 64;
    // Horizontal ping-pong gradient: bright at both edges, dark in the middle.
    doc::Node grad = node("vjjjj.gen.gradient", {{"color_a", doc::Value::number(0, 0, 0, 1)}, {"color_b", doc::Value::number(1, 1, 1, 1)},
                                                 {"angle", doc::Value::number(0)}, {"speed", doc::Value::number(0)}});
    doc::Node sort = node("vjjjj.fx.pixel_sort", {{"direction", doc::Value::number(0)}, {"low", doc::Value::number(0)}, {"high", doc::Value::number(1)}});
    doc::Node out = node("vjjjj.output");
    d.nodes = {grad, sort, out};
    d.links = {{doc::ObjectId::generate(), grad.id, sort.id, "src"}, {doc::ObjectId::generate(), sort.id, out.id, "src"}};
    d.structure_version = 1;
    f.wait_shaders({f.registry.find("vjjjj.gen.gradient")->shader_path, f.registry.find("vjjjj.fx.pixel_sort")->shader_path});
    (void)f.render(rt, d);
    // Before: the left edge is bright. After sorting ascending: dark on the left, bright on the right,
    // and every row is non-decreasing.
    for (std::uint32_t y : {0u, 31u, 63u}) {
        float prev = -1.0f;
        for (std::uint32_t x = 0; x < 64; ++x) {
            const float v = f.at(x, y)[0];
            REQUIRE(v >= prev - 1e-3f);
            prev = v;
        }
    }
    REQUIRE(f.at(2, 10)[0] < 0.1f);
    REQUIRE(f.at(61, 10)[0] > 0.9f);
    const float mean_sorted = f.mean[0];
    // Reverse sorts the other way; amount 0 is the identity (and skipped).
    d.nodes[1].params["reverse"] = doc::Value::number(1);
    ++d.value_version;
    (void)f.render(rt, d);
    REQUIRE(f.at(2, 10)[0] > 0.9f);
    REQUIRE(f.mean[0] == Approx(mean_sorted).margin(1e-3));
    d.nodes[1].params["amount"] = doc::Value::number(0);
    ++d.value_version;
    (void)f.render(rt, d);
    REQUIRE(rt.node(sort.id)->skipped);
    REQUIRE(f.at(2, 10)[0] > 0.9f);
    REQUIRE(f.device->validation_errors() == 0);
}

TEST_CASE("Compiled shaders are cached on disk and found again", "[engine][gpu][cache]") {
    auto d = rhi::Device::create({.debug_layer = true});
    REQUIRE(d.has_value());
    engine::GpuContext gpu;
    std::string err;
    REQUIRE(gpu.init(**d, 1, err));
    const std::filesystem::path dir = std::filesystem::temp_directory_path() / std::format("vjjjj_cache_test_{}", GetCurrentProcessId());
    std::filesystem::remove_all(dir);
    const std::string src = "float4 main(float4 p : SV_Position) : SV_Target { return float4(0.25, 0.5, 0.75, 1); }";
    std::vector<std::uint8_t> first;
    {
        engine::ShaderLibrary a;
        a.set_cache_dir(dir);
        REQUIRE(a.init(**d, gpu.root_signature(), gpu.root_signature_ex(), err));
        const auto misses = a.cache_misses();
        first = a.compile_sync(src, L"ps_6_0", err);
        REQUIRE_FALSE(first.empty());
        CHECK(a.cache_misses() == misses + 1);
        // a different entry point / target is a different key
        std::string e2;
        CHECK(a.compile_sync("float4 other() : SV_Target { return 1; }", L"ps_6_0", e2, L"other").size() > 0);
        CHECK(a.cache_misses() == misses + 2);
    }
    {
        engine::ShaderLibrary b;
        b.set_cache_dir(dir);
        REQUIRE(b.init(**d, gpu.root_signature(), gpu.root_signature_ex(), err));
        CHECK(b.cache_hits() >= 1); // the built-in vertex shader came from the cache
        const auto hits = b.cache_hits();
        const auto again = b.compile_sync(src, L"ps_6_0", err);
        CHECK(again == first);
        CHECK(b.cache_hits() == hits + 1);
        // a source change misses
        const auto misses = b.cache_misses();
        CHECK_FALSE(b.compile_sync(src + "\n// edit", L"ps_6_0", err).empty());
        CHECK(b.cache_misses() == misses + 1);
        // a broken cache file is ignored and rewritten
        for (const auto& e : std::filesystem::directory_iterator(dir)) {
            std::ofstream f(e.path(), std::ios::binary | std::ios::trunc);
            f << "garbage";
        }
        CHECK(b.compile_sync(src, L"ps_6_0", err) == first);
    }
    // failures are not cached
    {
        engine::ShaderLibrary c;
        c.set_cache_dir(dir);
        REQUIRE(c.init(**d, gpu.root_signature(), gpu.root_signature_ex(), err));
        std::string e3;
        CHECK(c.compile_sync("float4 main() : SV_Target { return nope; }", L"ps_6_0", e3).empty());
        CHECK_FALSE(e3.empty());
        CHECK(c.compile_sync("float4 main() : SV_Target { return nope; }", L"ps_6_0", e3).empty());
    }
    std::filesystem::remove_all(dir);
}

TEST_CASE("Simulation effects step at a fixed rate of engine time and grow from the pointer origin", "[engine][gpu][fx]") {
    Fixture f;
    const graph::NodeTypeDesc* rd = f.registry.find("vjjjj.fx.reaction_diffusion");
    REQUIRE(rd);
    REQUIRE(rd->meta.state);
    f.wait_shaders({f.registry.find("vjjjj.gen.solid")->shader_path, rd->shader_path});
    const auto run = [&](double delta, int frames, float steps) {
        engine::GraphRuntime rt(f.gpu, f.shaders, f.registry);
        doc::Document d;
        d.settings.width = 64;
        d.settings.height = 36;
        doc::Node black = node("vjjjj.gen.solid", {{"color", doc::Value::number(0, 0, 0, 1)}});
        doc::Node fx = node("vjjjj.fx.reaction_diffusion",
                            {{"steps", doc::Value::number(steps)}, {"spawn", doc::Value::number(0)}, {"input_seed", doc::Value::number(0)},
                             {"image_map", doc::Value::number(0)}, {"inject", doc::Value::number(1)}, {"origin", doc::Value::number(0.5f, 0.5f)},
                             {"brush", doc::Value::number(0.08f)}, {"look", doc::Value::number(0)}});
        doc::Node out = node("vjjjj.output");
        d.nodes = {black, fx, out};
        d.links = {{doc::ObjectId::generate(), black.id, fx.id, "src"}, {doc::ObjectId::generate(), fx.id, out.id, "src"}};
        d.structure_version = 1;
        f.delta = delta;
        f.time_step = delta;
        for (int k = 0; k < frames; ++k) (void)f.render(rt, d);
        REQUIRE(rt.node(fx.id)->error.empty());
        return f.image;
    };
    // 60 fps for 1/3 s and 120 fps for the same time run the same number of steps: same picture.
    const auto a = run(1.0 / 60.0, 20, 2.0f);
    const auto b = run(1.0 / 120.0, 40, 2.0f);
    REQUIRE(a.size() == b.size());
    float diff = 0.0f;
    for (std::size_t k = 0; k < a.size(); ++k) diff = std::max(diff, std::abs(a[k][1] - b[k][1]));
    REQUIRE(diff < 1e-3f);
    // the pattern grew around the origin (the middle) and has not reached the edge yet
    const auto lum = [&](const std::vector<std::array<float, 4>>& img, std::uint32_t x, std::uint32_t y) {
        const auto& c = img[static_cast<std::size_t>(y) * 64 + x];
        return c[0] + c[1] + c[2];
    };
    REQUIRE(lum(a, 32, 18) > 0.1f);
    REQUIRE(lum(a, 2, 18) < 0.01f);
    // no steps: the state never changes, so nothing grows
    const auto none = run(1.0 / 60.0, 10, 0.0f);
    REQUIRE(lum(none, 32, 18) < 0.01f);
    REQUIRE(f.device->validation_errors() == 0);
}

TEST_CASE("Reaction Diffusion grows larger patterns with a larger size, in the chosen colours", "[engine][gpu][fx]") {
    Fixture f;
    const graph::NodeTypeDesc* rd = f.registry.find("vjjjj.fx.reaction_diffusion");
    REQUIRE(rd);
    f.wait_shaders({f.registry.find("vjjjj.gen.solid")->shader_path, rd->shader_path});
    constexpr std::uint32_t kW = 128, kH = 72;
    const auto run = [&](float size, float colors) {
        engine::GraphRuntime rt(f.gpu, f.shaders, f.registry);
        doc::Document d;
        d.settings.width = kW;
        d.settings.height = kH;
        doc::Node black = node("vjjjj.gen.solid", {{"color", doc::Value::number(0, 0, 0, 1)}});
        doc::Node fx = node("vjjjj.fx.reaction_diffusion",
                            {{"steps", doc::Value::number(8)}, {"spawn", doc::Value::number(0)}, {"input_seed", doc::Value::number(0)},
                             {"image_map", doc::Value::number(0)}, {"inject", doc::Value::number(1)}, {"origin", doc::Value::number(0.5f, 0.5f)},
                             {"brush", doc::Value::number(0.06f)}, {"look", doc::Value::number(0)}, {"size", doc::Value::number(size)},
                             {"colors", doc::Value::number(colors)}});
        doc::Node out = node("vjjjj.output");
        d.nodes = {black, fx, out};
        d.links = {{doc::ObjectId::generate(), black.id, fx.id, "src"}, {doc::ObjectId::generate(), fx.id, out.id, "src"}};
        d.structure_version = 1;
        f.delta = 1.0 / 60.0;
        f.time_step = 1.0 / 60.0;
        for (int k = 0; k < 30; ++k) (void)f.render(rt, d);
        REQUIRE(rt.node(fx.id)->error.empty());
        return f.image;
    };
    const auto lit = [&](const std::vector<std::array<float, 4>>& img) {
        int n = 0;
        for (const auto& c : img) n += c[0] + c[1] + c[2] > 0.15f ? 1 : 0;
        return n;
    };
    const auto mean = [&](const std::vector<std::array<float, 4>>& img, int ch) {
        double s = 0;
        for (const auto& c : img) s += c[static_cast<std::size_t>(ch)];
        return s / static_cast<double>(img.size());
    };
    // the same number of steps on a 3x coarser grid: the pattern covers a much larger area
    const auto fine = run(1.0f, 1.0f);
    const auto coarse = run(3.0f, 1.0f);
    const int lit_small = lit(fine), lit_large = lit(coarse);
    INFO("lit pixels: size 1 " << lit_small << ", size 3 " << lit_large);
    REQUIRE(lit_small > 20);
    REQUIRE(lit_large > 3 * lit_small);
    // Fire is red-heavy, Ice blue-heavy
    const auto ice = run(1.0f, 2.0f);
    const double fire_r = mean(fine, 0), fire_b = mean(fine, 2), ice_r = mean(ice, 0), ice_b = mean(ice, 2);
    REQUIRE(fire_r > fire_b * 1.5);
    REQUIRE(ice_b > ice_r * 1.5);
    REQUIRE(f.device->validation_errors() == 0);
}

TEST_CASE("The Wipe node goes from A to B in every pattern", "[engine][gpu][fx]") {
    Fixture f;
    const graph::NodeTypeDesc* wd = f.registry.find("vjjjj.mix.wipe");
    REQUIRE(wd);
    f.wait_shaders({f.registry.find("vjjjj.gen.solid")->shader_path, wd->shader_path});
    engine::GraphRuntime rt(f.gpu, f.shaders, f.registry);
    doc::Document d;
    d.settings.width = 64;
    d.settings.height = 36;
    doc::Node a = node("vjjjj.gen.solid", {{"color", doc::Value::number(0, 0, 0, 1)}});
    doc::Node b = node("vjjjj.gen.solid", {{"color", doc::Value::number(1, 1, 1, 1)}});
    doc::Node w = node("vjjjj.mix.wipe");
    doc::Node out = node("vjjjj.output");
    d.nodes = {a, b, w, out};
    d.links = {{doc::ObjectId::generate(), a.id, w.id, "a"}, {doc::ObjectId::generate(), b.id, w.id, "b"},
               {doc::ObjectId::generate(), w.id, out.id, "src"}};
    d.structure_version = 1;
    int patterns = 0;
    for (const graph::ParamDef& p : wd->meta.params)
        if (p.key == "pattern") patterns = static_cast<int>(p.options.size());
    REQUIRE(patterns == 30);
    for (int pat = 0; pat < patterns; ++pat) {
        INFO("pattern " << pat);
        const auto mean_at = [&](float progress) {
            d.nodes[2].params["pattern"] = doc::Value::number(static_cast<float>(pat));
            d.nodes[2].params["progress"] = doc::Value::number(progress);
            ++d.value_version;
            (void)f.render(rt, d);
            return f.mean[1];
        };
        REQUIRE(mean_at(0.0f) == Approx(0.0f).margin(0.01f));
        REQUIRE(mean_at(1.0f) == Approx(1.0f).margin(0.01f));
        const float mid = mean_at(0.5f);
        REQUIRE(mid > 0.05f);
        REQUIRE(mid < 0.95f);
    }
    REQUIRE(f.device->validation_errors() == 0);
}
