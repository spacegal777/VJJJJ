#include "main_common.hpp"

#include "vjjjj/core/log.hpp"

#include <algorithm>
#include <charconv>
#include <format>
#include <string_view>

namespace vjjjj::shell {

bool parse_args(const std::vector<std::string>& args, Options& o) {
    const std::size_t argc = args.size();
    for (std::size_t i = 0; i < argc; ++i) {
        const std::string& arg = args[i];
        auto next = [&]() -> std::string { return i + 1 < argc ? args[++i] : std::string(); };
        if (arg == "--warp") o.warp = true;
        else if (arg == "--no-debug-layer") o.debug_layer = false;
        else if (arg == "--debug-layer") o.debug_layer = true;
        else if (arg == "--gpu-validation") o.gpu_validation = true;
        else if (arg == "--no-vsync") o.vsync = false;
        else if (arg == "--no-audio") o.audio = false;
        else if (arg == "--no-session") o.session = false;
        else if (arg == "--no-midi") o.midi = false;
        else if (arg == "--no-shader-cache") o.shader_cache = false;
        else if (arg == "--frames-in-flight") {
            const std::string v = next();
            std::from_chars(v.data(), v.data() + v.size(), o.frames_in_flight);
        } else if (arg == "--run-seconds") {
            const std::string v = next();
            std::from_chars(v.data(), v.data() + v.size(), o.run_seconds);
        } else if (arg == "--stats-out") o.stats_out = next();
        else if (arg == "--shaders") o.shaders = next();
        else if (arg == "--record") o.record = next();
        else if (arg == "--edit-storm") o.edit_storm = true;
        else if (arg == "--play") o.play = true;
        else if (arg == "--hide-gui") o.hide_gui = true;
        else if (arg == "--output") {
            const std::string v = next();
            std::from_chars(v.data(), v.data() + v.size(), o.output_monitor);
        }
        else if (!arg.starts_with("--") && o.project.empty()) o.project = arg;
        else {
            VJ_LOG_ERROR("unknown argument: {}", arg);
            return false;
        }
    }
    return true;
}

namespace {

const char* exit_name(realtime::LoopExit e) {
    switch (e) {
    case realtime::LoopExit::Running: return "running";
    case realtime::LoopExit::Requested: return "requested";
    case realtime::LoopExit::TimeElapsed: return "time_elapsed";
    case realtime::LoopExit::Error: return "error";
    }
    return "?";
}

std::string json_escape(std::string_view s) {
    std::string out;
    for (char c : s) {
        if (c == '"' || c == '\\') out.push_back('\\');
        if (static_cast<unsigned char>(c) >= 0x20) out.push_back(c);
    }
    return out;
}

} // namespace

std::string build_report(const Options& o, rhi::Device& dev, realtime::RenderLoop& loop, std::uint32_t w, std::uint32_t h) {
    realtime::FrameStats& st = loop.stats();
    const realtime::IntervalSummary s = st.run_summary();
    std::string slow = "[";
    const std::size_t logged = std::min<std::size_t>(st.slow_intervals(), realtime::FrameStats::kSlowLog);
    for (std::size_t i = 0; i < logged; ++i) {
        slow += std::format("{}{{\"frame\": {}, \"ms\": {:.3f}}}", i ? ", " : "", st.slow_log()[i].frame, st.slow_log()[i].interval_ms);
    }
    slow += "]";
    return std::format(
        "{{\n"
        "  \"adapter\": \"{}\",\n"
        "  \"output\": [{}, {}],\n"
        "  \"vsync\": {},\n"
        "  \"frames_in_flight\": {},\n"
        "  \"exit\": \"{}\",\n"
        "  \"frames\": {},\n"
        "  \"refresh_period_ms\": {:.4f},\n"
        "  \"interval_ms\": {{ \"p50\": {:.4f}, \"p95\": {:.4f}, \"p99\": {:.4f}, \"p999\": {:.4f}, \"max\": {:.4f} }},\n"
        "  \"interval_log_truncated\": {},\n"
        "  \"missed_refreshes_dxgi\": {},\n"
        "  \"slow_intervals\": {},\n"
        "  \"slow_interval_log\": {},\n"
        "  \"cpu_ms_max\": {:.4f},\n"
        "  \"gpu_ms_max\": {:.4f},\n"
        "  \"validation_active\": {},\n"
        "  \"validation_errors\": {},\n"
        "  \"validation_warnings\": {}\n"
        "}}\n",
        json_escape(dev.adapter_name()), w, h, o.vsync, o.frames_in_flight, exit_name(loop.exit_reason()), st.frames(),
        st.refresh_period_ms(), s.p50, s.p95, s.p99, s.p999, s.max, st.run_log_truncated(), st.missed_refreshes(),
        st.slow_intervals(), slow, st.cpu_ms_max(), st.gpu_ms_max(), dev.validation_active(), dev.validation_errors(),
        dev.validation_warnings());
}

} // namespace vjjjj::shell
