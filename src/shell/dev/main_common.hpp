#pragma once
// Parts of the dev shell's entry point shared by main_win.cpp and main_mac.mm: options, the
// command line, the timed-run report, and the verification overlays (--record, --edit-storm).

#include "vjjjj/app/app.hpp"
#include "vjjjj/doc/commands.hpp"
#include "vjjjj/realtime/render_loop.hpp"
#include "vjjjj/rhi/device.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace vjjjj::shell {

struct Options {
    bool warp = false;
    bool shader_cache = true;
#ifdef NDEBUG
    bool debug_layer = false; // release builds (and the distributed app): opt in with --debug-layer
#else
    bool debug_layer = true;
#endif
    bool gpu_validation = false;
    bool vsync = true;
    bool audio = true;
    bool session = true; // --no-session: neither restore nor autosave the last session
    bool midi = true;
    std::uint32_t frames_in_flight = 2;
    double run_seconds = 0.0;
    std::string stats_out;
    std::string project;
    std::string shaders;
    std::string record;
    bool edit_storm = false;
    int output_monitor = -1;
    bool play = false;
    bool hide_gui = false;
};

// Arguments after the program name, UTF-8. False (and logged) on an unknown argument.
bool parse_args(const std::vector<std::string>& args, Options& o);

// JSON report of a run (--stats-out), also printed to stdout.
std::string build_report(const Options& o, rhi::Device& dev, realtime::RenderLoop& loop, std::uint32_t w, std::uint32_t h);

// Starts recording a few frames after start-up (verification runs: --record).
class AutoRecord final : public app::Overlay {
public:
    AutoRecord(app::Overlay& inner, std::string path) : inner_(inner), path_(std::move(path)) {}
    bool on_start(app::App& a, const realtime::RendererInit& init) override { return inner_.on_start(a, init); }
    void draw(app::App& a, realtime::FrameContext& ctx) override {
        if (!started_ && ctx.engine_time > 1.0) {
            const doc::Settings& s = a.doc().settings;
            a.recorder().start(path_, s.width, s.height, static_cast<int>(s.fps), a.engine_time());
            started_ = true;
        }
        inner_.draw(a, ctx);
    }
    void on_stop() override { inner_.on_stop(); }

private:
    app::Overlay& inner_;
    std::string path_;
    bool started_ = false;
};

// --edit-storm: performs a structural or parameter edit every 100 ms while the output runs
// (ROADMAP.md M1 acceptance: live edits must not drop frames). Uses only public commands.
class EditStorm final : public app::Overlay {
public:
    explicit EditStorm(app::Overlay& inner) : inner_(inner) {}
    bool on_start(app::App& a, const realtime::RendererInit& init) override { return inner_.on_start(a, init); }
    void on_stop() override { inner_.on_stop(); }
    void draw(app::App& a, realtime::FrameContext& ctx) override {
        if (ctx.engine_time - last_ >= 0.1 && ctx.engine_time > 1.0) {
            last_ = ctx.engine_time;
            step(a);
        }
        inner_.draw(a, ctx);
    }
    int edits = 0;

private:
    void step(app::App& a) {
        const doc::Document& d = a.doc();
        const doc::Node* blend = nullptr;
        for (const doc::Node& n : d.nodes)
            if (n.type == "vjjjj.mix.blend") blend = &n;
        if (!blend) return;
        auto& s = a.session();
        switch (edits % 5) {
        case 0: // add a generator and wire it into the blend's second input
            extra_ = doc::ObjectId::generate();
            s.submit(doc::add_node(extra_, (edits / 5) % 2 ? "vjjjj.gen.plasma" : "vjjjj.gen.shape", 0, 400));
            s.submit(doc::connect(extra_, blend->id, "b"));
            break;
        case 1: s.submit(doc::set_param(blend->id, "mode", doc::Value::number(static_cast<float>((edits / 5) % 8)))); break;
        case 2: s.submit(doc::set_bypass(blend->id, true)); break;
        case 3: s.submit(doc::set_bypass(blend->id, false)); break;
        case 4: // remove it again (the blend input falls back to unconnected)
            if (extra_.valid()) s.submit(doc::remove_node(extra_));
            break;
        }
        ++edits;
    }
    app::Overlay& inner_;
    double last_ = 0.0;
    doc::ObjectId extra_;
};

} // namespace vjjjj::shell
