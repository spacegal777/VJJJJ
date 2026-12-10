// Preview, Monitor, Project settings, Log and Shortcuts panels.
#include "../gui_common.hpp"

namespace vjjjj::shell {

void Gui::preview(app::App& app, realtime::FrameContext& ctx) {
    const ImVec2 ds = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowPos(ImVec2(0, ds.y * 0.55f + 22), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(ds.x * 0.31f, ds.y * 0.45f - 22), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin(panel_title("Preview"), &show_preview_)) {
        ImGui::End();
        return;
    }
    const doc::Node* n = app.doc().find_node(selected_);
    const engine::Texture* t = n ? app.runtime().node_result(n->id) : &app.runtime().output();
    ImGui::TextDisabled(tr("%s"), n ? (n->label.empty() ? n->type.c_str() : n->label.c_str()) : tr("program output"));
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float aspect = static_cast<float>(app.doc().settings.width) / static_cast<float>(app.doc().settings.height);
    ImVec2 size(avail.x, avail.x / aspect);
    if (size.y > avail.y) size = ImVec2(avail.y * aspect, avail.y);
    const D3D12_GPU_DESCRIPTOR_HANDLE h = image_for(app, ctx, t, 0);
    ImGui::Image(static_cast<ImTextureID>(h.ptr), size);
    ImGui::End();
}

// The program output, always live (WORKSPACE_SYSTEM.md §2: persistent output preview).
void Gui::program(app::App& app, realtime::FrameContext& ctx) {
    if (!ImGui::Begin(panel_title("Program"), &show_program_)) {
        ImGui::End();
        return;
    }
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float aspect = static_cast<float>(app.doc().settings.width) / static_cast<float>(app.doc().settings.height);
    ImVec2 size(avail.x, avail.x / aspect);
    if (size.y > avail.y) size = ImVec2(avail.y * aspect, avail.y);
    ImGui::SetCursorPos(ImVec2(ImGui::GetCursorPosX() + (avail.x - size.x) * 0.5f, ImGui::GetCursorPosY() + (avail.y - size.y) * 0.5f));
    const D3D12_GPU_DESCRIPTOR_HANDLE h = image_for(app, ctx, &app.runtime().output(), 1);
    ImGui::Image(static_cast<ImTextureID>(h.ptr), size);
    // pointer modulators read the mouse over this picture (ADR-046)
    program_hovered_ = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
    program_min_ = ImGui::GetItemRectMin();
    program_max_ = ImGui::GetItemRectMax();
    // drop an effect on the program: it goes at the end of the chain before the Output
    for (const doc::Node& n : app.doc().nodes)
        if (n.type == graph::kOutputType) {
            accept_fx_drop(app, n.id, 1 << 20);
            break;
        }
    ImGui::End();
}

void Gui::monitor(app::App& app, realtime::FrameContext& ctx) {
    const ImVec2 ds = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowPos(ImVec2(ds.x * 0.31f, ds.y * 0.55f + 22), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(ds.x * 0.31f, ds.y * 0.45f - 22), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin(panel_title("Monitor"), &show_monitor_)) {
        ImGui::End();
        return;
    }
    realtime::FrameStats& st = *ctx.stats;
    if (ctx.frame_number - summary_frame_ >= 30 || summary_frame_ == 0) {
        recent_ = st.recent_summary();
        summary_frame_ = ctx.frame_number;
    }
    if (ImGui::CollapsingHeader(tr("Frame"), ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::Text(tr("%s  %ux%u  vsync %s"), device_->adapter_name().c_str(), ctx.width, ctx.height, vsync_ ? "on" : "off");
        ImGui::Text(tr("interval p50 %.2f p99 %.2f max %.2f ms  (refresh %.2f)"), recent_.p50, recent_.p99, recent_.max, st.refresh_period_ms());
        ImGui::Text(tr("render CPU %.2f ms  GPU %.2f ms  passes %u"), st.last().cpu_ms, st.last().gpu_ms, app.gpu().passes_this_frame());
        ImGui::Text(tr("missed refreshes %llu  slow frames %llu  D3D12 errors %u"), static_cast<unsigned long long>(st.missed_refreshes()),
                    static_cast<unsigned long long>(st.slow_intervals()), device_->validation_errors());
        const auto& hist = st.interval_history();
        ImGui::PlotLines("##iv", hist.data(), static_cast<int>(hist.size()), static_cast<int>(st.history_offset()), nullptr, 0.0f,
                         static_cast<float>(std::max(8.0, st.refresh_period_ms() * 2.5)), ImVec2(-1, 50));
    }
    if (ImGui::CollapsingHeader(tr("Tempo / Audio"), ImGuiTreeNodeFlags_DefaultOpen)) {
        const control::AudioFeatures& a = app.audio();
        ImGui::Text(tr("BPM %.1f  beat %.2f"), app.doc().settings.bpm, std::fmod(app.beats(), 4.0) + 1.0);
        ImGui::SameLine();
        if (ImGui::Button(tr("Tap"))) tap(app);
        ImGui::TextDisabled(tr("%s"), app.audio_input().status().c_str());
        float gain = app.audio_input().gain.load();
        ImGui::SetNextItemWidth(150);
        if (ImGui::SliderFloat(tr("gain"), &gain, 0.5f, 32.0f, "%.1f", ImGuiSliderFlags_Logarithmic)) app.audio_input().gain.store(gain);
        ImGui::ProgressBar(std::min(a.low, 1.0f), ImVec2(-1, 0), "low");
        ImGui::ProgressBar(std::min(a.mid, 1.0f), ImVec2(-1, 0), "mid");
        ImGui::ProgressBar(std::min(a.high, 1.0f), ImVec2(-1, 0), "high");
        ImGui::ProgressBar(a.beat, ImVec2(-1, 0), "beat");
        ImGui::PlotHistogram("##spec", a.spectrum.data(), static_cast<int>(a.spectrum.size()), 0, nullptr, 0.0f, 1.0f, ImVec2(-1, 40));
    }
    if (ImGui::CollapsingHeader(tr("MIDI / OSC"), ImGuiTreeNodeFlags_DefaultOpen)) {
        if (ctx.frame_number - midi_names_frame_ > 120 || midi_names_frame_ == 0) {
            midi_names_ = app.midi_devices();
            midi_names_frame_ = ctx.frame_number;
        }
        ImGui::Text(tr("MIDI devices: %zu"), midi_names_.size());
        ImGui::SameLine();
        if (ImGui::SmallButton(tr("Rescan"))) app.request_midi_rescan();
        for (const auto& nm : midi_names_) ImGui::BulletText(tr("%s"), nm.c_str());
        const std::uint32_t ev = app.midi().last_event.load();
        if (ev) ImGui::Text(tr("last: %s ch %u #%u"), (ev >> 16) == control::kMidiKindNote ? "note" : "CC", (ev >> 8) & 0xFF, ev & 0xFF);
        ImGui::Text(tr("OSC UDP %u %s  messages %u"), app.osc_receiver().port(), app.osc_receiver().running() ? "listening" : "(not bound)",
                    app.osc().message_count.load());
        int shown = 0;
        for (const auto& e : app.osc().entries()) {
            if (e.hash.load(std::memory_order_acquire) == 0) continue;
            ImGui::BulletText(tr("%s = %.3f"), e.address, e.value.load());
            if (++shown >= 8) break;
        }
    }
    if (ImGui::CollapsingHeader(tr("Recording"))) {
        const engine::RecorderStatus r = app.recorder().status();
        if (r.recording) {
            ImGui::Text(tr("recording %.1f s  %s"), r.seconds, r.codec.c_str());
            ImGui::Text(tr("written %llu  dropped %llu"), static_cast<unsigned long long>(r.written), static_cast<unsigned long long>(r.dropped));
            if (ImGui::Button(tr("Stop"))) app.recorder().stop();
        } else {
            if (!r.codec.empty()) ImGui::TextDisabled(tr("%s"), r.codec.c_str());
            if (!r.path.empty()) ImGui::TextDisabled(tr("last: %s"), r.path.c_str());
            if (!r.error.empty()) ImGui::TextColored(theme::c().error_text, tr("%s"), r.error.c_str());
            if (ImGui::Button(tr("Record..."))) start_record_dialog(app);
        }
    }
    ImGui::End();
}

void Gui::settings(app::App& app) {
    if (!ImGui::Begin(panel_title("Project settings"), &show_settings_)) {
        ImGui::End();
        return;
    }
    doc::Settings s = app.doc().settings;
    int size[2] = {static_cast<int>(s.width), static_cast<int>(s.height)};
    bool changed = false;
    ImGui::InputInt2("Canvas", size);
    if (ImGui::IsItemDeactivatedAfterEdit()) changed = true;
    ImGui::SameLine();
    if (ImGui::SmallButton(tr("1080p"))) { size[0] = 1920; size[1] = 1080; changed = true; }
    ImGui::SameLine();
    if (ImGui::SmallButton(tr("4K"))) { size[0] = 3840; size[1] = 2160; changed = true; }
    ImGui::SameLine();
    if (ImGui::SmallButton(tr("720p"))) { size[0] = 1280; size[1] = 720; changed = true; }
    float fps = static_cast<float>(s.fps);
    if (ImGui::InputFloat(tr("Record fps"), &fps, 0, 0, "%.0f", ImGuiInputTextFlags_EnterReturnsTrue)) { s.fps = std::clamp(fps, 1.0f, 240.0f); changed = true; }
    float bpm = s.bpm;
    if (ImGui::InputFloat(tr("BPM"), &bpm, 0, 0, "%.1f", ImGuiInputTextFlags_EnterReturnsTrue)) { s.bpm = bpm; changed = true; }
    int port = s.osc_port;
    if (ImGui::InputInt(tr("OSC port"), &port, 0, 0, ImGuiInputTextFlags_EnterReturnsTrue)) { s.osc_port = static_cast<std::uint16_t>(std::clamp(port, 1024, 65535)); changed = true; }
    ImGui::SeparatorText(tr("Flash guard (program output)"));
    int guard = std::clamp(s.flash_guard, 0, 2);
    const char* guard_modes[] = {"Off", "Warn (indicator only)", "Limit (fade fast flashes)"};
    if (ImGui::Combo(tr("Mode"), &guard, guard_modes, 3)) { s.flash_guard = guard; changed = true; }
    float limit = s.flash_limit;
    if (ImGui::SliderFloat(tr("Limit (flashes / s)"), &limit, 0.5f, 30.0f, "%.1f")) {}
    if (ImGui::IsItemDeactivatedAfterEdit()) { s.flash_limit = limit; changed = true; }
    ImGui::PushTextWrapPos(ImGui::GetContentRegionAvail().x);
    ImGui::TextDisabled(tr("Rapid flashing (more than about 3 per second) can trigger seizures in people with photosensitive "
                        "epilepsy. Warn only shows the rate in the menu bar. Limit slows brightness changes on the program "
                        "output, projector and recording while the rate is over the limit; previews stay unlimited. "
                        "Nothing in the project is changed."));
    ImGui::PopTextWrapPos();
    if (changed) {
        s.width = static_cast<std::uint32_t>(std::clamp(size[0], 16, 8192));
        s.height = static_cast<std::uint32_t>(std::clamp(size[1], 16, 8192));
        app.session().submit(doc::set_settings(s));
    }
    ImGui::End();
}

std::pair<float, float> Gui::param_range(app::App& app, const doc::Node& n, const std::string& key) {
    for (const graph::ParamDef& p : params_for(app, n)) {
        if (p.key != key) continue;
        if (p.type == graph::ParamType::Color || p.type == graph::ParamType::Bool) return {0.0f, 1.0f};
        return {p.min, p.max > p.min ? p.max : p.min + 1.0f};
    }
    return {0.0f, 1.0f};
}

void Gui::log_window() {
    const ImVec2 ds = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowPos(ImVec2(ds.x * 0.2f, ds.y * 0.2f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(ds.x * 0.5f, ds.y * 0.4f), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin(panel_title("Log"), &show_log_)) {
        ImGui::End();
        return;
    }
    log_seen_errors_ = log_errors_;
    const std::filesystem::path file = core::log_file_path();
    if (!file.empty()) {
        if (ImGui::SmallButton(tr("Open log file"))) {
            services_.post({ShellServices::Dialog::OpenExternal, L"", L"", L"", L"", file.wstring(), 0});
        }
        ImGui::SameLine();
        ImGui::TextDisabled(tr("%s"), file.string().c_str());
    }
    ImGui::Separator();
    ImGui::BeginChild("lines", ImVec2(0, 0), ImGuiChildFlags_None, ImGuiWindowFlags_HorizontalScrollbar);
    const bool at_bottom = ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 4.0f;
    for (const core::LogLine& l : log_lines_) {
        ImVec4 col(0.85f, 0.85f, 0.85f, 1.0f);
        if (l.level == core::LogLevel::Error) col = theme::c().error_text;
        else if (l.level == core::LogLevel::Warning) col = theme::c().warning_text;
        else if (l.level == core::LogLevel::Debug) col = theme::c().muted_text;
        ImGui::PushStyleColor(ImGuiCol_Text, col);
        ImGui::TextUnformatted(l.text.c_str());
        ImGui::PopStyleColor();
    }
    if (at_bottom) ImGui::SetScrollHereY(1.0f);
    ImGui::EndChild();
    ImGui::End();
}

void Gui::help_window() {
    ImGui::SetNextWindowSize(ImVec2(520, 0), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin(panel_title("Shortcuts"), &show_help_)) {
        ImGui::End();
        return;
    }
    static const char* rows[][2] = {
        {"Shift+A", "Add node (search)"},
        {"Right-click background", "Add node menu"},
        {"Drag a node onto a link", "Insert it into the link (node must be unconnected)"},
        {"Alt + right-drag A to B", "Connect A to B's first free input"},
        {"Ctrl + right-drag", "Cut the links you draw across"},
        {"F", "Connect the selected nodes left to right"},
        {"Ctrl+C / Ctrl+V", "Copy / paste nodes (paste at the mouse)"},
        {"Shift+D / Ctrl+D", "Duplicate the selection at the mouse"},
        {"X / Delete", "Delete selected nodes"},
        {"Ctrl+X", "Delete and reconnect around (dissolve)"},
        {"M", "Bypass (mute) the selection"},
        {"Middle-drag / wheel", "Pan / zoom the graph"},
        {"Ctrl+Z / Ctrl+Y", "Undo / redo"},
        {"1 - 9", "Launch cue 1 - 9"},
        {"T", "Tap tempo"},
        {"Ctrl+P", "Perform mode: every learned key plays the show, whichever panel has focus"},
        {"Space / Backspace", "Next / previous section (View > Sections)"},
        {"Learned keys", "Right-click a parameter, clip slot, lane or pattern > Learn key; View > Keyboard shows every key"},
        {"Workspaces", "F1 LIVE, F2 CREATION, F4 NODE; Workspace menu: save as, reset, delete; drag a panel's tab to re-dock it"},
        {"Media Bin", "Click a clip to play it on the target layer; keys 1-0 / Q-P / A-; / Z-/ trigger the grid while the bin has focus"},
        {"Media Bin drag", "Drag a clip onto another cell to move it, or onto a layer in Layers to play it there; drop files from Explorer"},
        {"Beat Barrage", "View > Beat Barrage. Arrows move, Z shoots / starts, X Bass Drop, Shift focus (other single-key shortcuts pause while it has focus)"},
        {"Layers", "Click a layer to make it the Media Bin target; live previews, opacity, blend, A/B, transition"},
        {"Tab / F11", "Hide GUI / fullscreen"},
    };
    if (ImGui::BeginTable("keys", 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
        for (const auto& r : rows) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(r[0]);
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(r[1]);
        }
        ImGui::EndTable();
    }
    ImGui::TextDisabled(tr("Text fields: Ctrl+C / Ctrl+V / Ctrl+X copy and paste text (Japanese included)."));
    ImGui::End();
}

} // namespace vjjjj::shell
