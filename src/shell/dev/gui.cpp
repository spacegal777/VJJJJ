// Dear ImGui front end: set-up, frame, global shortcuts, dialogs, menu bar and tempo bar.
#include "gui_common.hpp"

namespace vjjjj::shell {

Gui::Gui(InputQueue& input, ShellServices& services, bool vsync, bool gui_visible)
    : input_(input), services_(services), vsync_(vsync), gui_visible_(gui_visible) {
    load_embedded("LOGO", logo_); // main thread (COM is initialised there); uploaded on the first frame
    load_embedded("BOSS", boss_);
    cover_.w = cover_.h = 256; // AudioFile cover size; pixels arrive per track
}

bool Gui::on_start(app::App& app, const realtime::RendererInit& init) {
    device_ = init.device;

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.BackendPlatformName = "vjjjj_dev_input";
    io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange | ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_DockingEnable;
    io.ConfigDockingWithShift = false;
    register_workspace_handler();
    io.ConfigDragClickToInputText = true; // click a number field to type, drag to change (Blender)
    ImGui::StyleColorsDark();
    // IME: ImGui tells us where the text cursor is; the window thread moves the IME there.
    ImGui::GetPlatformIO().Platform_ImeUserData = &services_;
    ImGui::GetPlatformIO().Platform_SetImeDataFn = [](ImGuiContext*, ImGuiViewport*, ImGuiPlatformImeData* data) {
        auto* s = static_cast<ShellServices*>(ImGui::GetPlatformIO().Platform_ImeUserData);
        s->set_ime(data->WantVisible, static_cast<int>(data->InputPos.x), static_cast<int>(data->InputPos.y),
                   static_cast<int>(data->InputLineHeight));
    };
    // Clipboard through the window thread (it owns OpenClipboard; the render thread never blocks on
    // another program holding the clipboard). UTF-8 <-> UTF-16, so Japanese text copies correctly.
    ImGui::GetPlatformIO().Platform_ClipboardUserData = this;
    ImGui::GetPlatformIO().Platform_GetClipboardTextFn = [](ImGuiContext*) -> const char* {
        auto* self = static_cast<Gui*>(ImGui::GetPlatformIO().Platform_ClipboardUserData);
        self->services_.try_get_clipboard(self->clipboard_cache_);
        return self->clipboard_cache_.c_str();
    };
    ImGui::GetPlatformIO().Platform_SetClipboardTextFn = [](ImGuiContext*, const char* text) {
        auto* self = static_cast<Gui*>(ImGui::GetPlatformIO().Platform_ClipboardUserData);
        self->services_.set_clipboard(text ? text : "");
    };
    // Colours, sizes and fonts from the active theme pack (panels/theme.cpp).
    load_theme_state();
    build_fonts();
    font_request_ = false;
    theme::apply_style();

    if (!gfx_start(app, init)) {
        ImGui::DestroyContext();
        return false;
    }
    // Clip thumbnails share one atlas texture (one ImGui texture id for every thumbnail).
    thumb_atlas_ = app.gpu().create_sampled(kAtlasSize, kAtlasSize, engine::kRgba8Format, L"vjjjj.gui.thumbnails");
    if (thumb_atlas_.valid()) thumb_id_ = texture_id(app, thumb_atlas_);
    create_embedded(app, logo_, L"vjjjj.gui.logo");
    create_embedded(app, boss_, L"vjjjj.gui.boss");
    create_embedded(app, cover_, L"vjjjj.gui.cover");

    ed::Config cfg;
    cfg.SettingsFile = nullptr; // node layout lives in the project document
    cfg.NavigateButtonIndex = 2; // middle mouse pans (Blender); right button: menus and gestures
    editor_ = ed::CreateEditor(&cfg);
    load_language();
    load_workspaces();
    load_fx_prefs();
    imgui_ready_ = true;
    return true;
}

void Gui::on_stop() {
    if (!imgui_ready_) return;
    store_workspace(true);
    services_.flush_writes(); // the window thread may already be gone
    ed::DestroyEditor(editor_);
    thumb_atlas_ = engine::Texture(); // the render loop has drained the GPU before on_stop
    logo_.tex = engine::Texture();
    boss_.tex = engine::Texture();
    cover_.tex = engine::Texture();
    gfx_stop();
    ImGui::DestroyContext();
    imgui_ready_ = false;
}

void Gui::drain_input() {
    ImGuiIO& io = ImGui::GetIO();
    while (auto ev = input_.try_pop()) {
        switch (ev->type) {
        case InputEvent::Type::MousePos: io.AddMousePosEvent(static_cast<float>(ev->a), static_cast<float>(ev->b)); break;
        case InputEvent::Type::MouseButton: io.AddMouseButtonEvent(ev->a, ev->b != 0); break;
        case InputEvent::Type::MouseWheel: io.AddMouseWheelEvent(0.0f, ev->f); break;
        case InputEvent::Type::Key: io.AddKeyEvent(static_cast<ImGuiKey>(ev->a), ev->b != 0); break;
        case InputEvent::Type::Char: io.AddInputCharacterUTF16(static_cast<ImWchar16>(ev->a)); break;
        case InputEvent::Type::Focus: io.AddFocusEvent(ev->a != 0); break;
        }
    }
}

void Gui::draw(app::App& app, realtime::FrameContext& ctx) {
    if (!imgui_ready_) return;
    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize = ImVec2(static_cast<float>(ctx.width), static_cast<float>(ctx.height));
    io.DeltaTime = ctx.delta_time > 0.0 ? static_cast<float>(ctx.delta_time) : 1.0f / 60.0f;
    drain_input();
    apply_pending_workspace();
    apply_font_request();
    gfx_new_frame(ctx);
    ImGui::NewFrame();

    if (const std::uint64_t seq = core::log_sequence(); seq != log_seq_) {
        const std::uint64_t before = log_seq_;
        if (core::try_copy_log(log_lines_, log_seq_)) {
            const std::size_t fresh = static_cast<std::size_t>(std::min<std::uint64_t>(log_seq_ - before, log_lines_.size()));
            for (std::size_t i = log_lines_.size() - fresh; i < log_lines_.size(); ++i)
                if (log_lines_[i].level == core::LogLevel::Error) ++log_errors_;
        }
    }
    update_thumbnails(app, ctx);
    upload_embedded(app, ctx, logo_);
    upload_embedded(app, ctx, boss_);
    music_tick(app, ctx);
    handle_dialog_result(app);
    poll_collect(app);
    check_learn(app);
    shortcuts(app);
    program_hovered_ = false;
    if (gui_visible_) {
        menu_bar(app, ctx);
        dockspace();
        if (show_graph_) node_editor(app);
        if (show_program_) program(app, ctx);
        if (show_fx_browser_) fx_browser(app);
        if (show_fx_chain_) fx_chain(app);
        if (show_sequencer_) sequencer_panel(app);
        if (show_inspector_) inspector(app);
        if (show_modulators_) modulators(app);
        if (show_preview_) preview(app, ctx);
        if (show_monitor_) monitor(app, ctx);
        if (show_settings_) settings(app);
        if (show_timeline_) timeline(app);
        if (show_cues_) cues(app);
        if (show_layers_) layers(app, ctx);
        if (show_bin_) media_bin(app);
        if (show_log_) log_window();
        if (show_help_) help_window();
        if (show_theme_) theme_panel();
        if (show_music_) music_panel(app);
        if (show_keyboard_) keyboard_panel(app);
        if (show_sections_) sections_panel(app);
        if (show_game_) game_panel(app, ctx);
        else game_focused_ = false;
        if (show_maze_) maze_panel(app, ctx); // sets game_focused_ too while it has focus
        about_popup();
        collect_popup();
        splash(app); // loading screen on top of everything until the project's shaders are built
    }
    handle_file_drop(app);
    update_keys(app);
    update_pointer(app);
    app.preview_roots.clear();
    if (selected_.valid() && app.doc().find_node(selected_)) app.preview_roots.push_back(selected_);
    if (gui_visible_ && show_layers_) { // layer previews: evaluate decks even when they are not mixed in
        for (const doc::Node& n : app.doc().nodes)
            if (n.type == graph::kDeckType && n.id != selected_) app.preview_roots.push_back(n.id);
    }

    ImGui::Render();
    gfx_render(ctx);
}

void Gui::shortcuts(app::App& app) {
    ImGuiIO& io = ImGui::GetIO();
    if (io.WantTextInput || key_learn_.target != KeyLearn::None) return;
    if (ImGui::IsKeyPressed(ImGuiKey_Tab, false) && !io.KeyCtrl) gui_visible_ = !gui_visible_;
    if (io.KeyCtrl && !io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_P, false)) perform_ = !perform_;
    if (ImGui::IsKeyPressed(ImGuiKey_F11, false)) services_.toggle_fullscreen();
    for (const PresetInfo& p : presets())
        if (!io.KeyCtrl && !io.KeyAlt && ImGui::IsKeyPressed(p.key, false)) switch_workspace(p.name);
    if (game_focused_ && !perform_) return; // the game uses arrows, Z, X and Shift; Ctrl+Z still undoes via the menu
    if (bin_focused_ && !perform_) { // the media bin uses letter and number keys for its slots
        if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_Z, false)) app.session().submit(io.KeyShift ? doc::redo() : doc::undo());
        return;
    }
    // T taps the tempo unless T is learned for something else. Cue keys (1..9 by default) are
    // handled by the engine from app.keys (ADR-044).
    if (!io.KeyCtrl && !io.KeyAlt && ImGui::IsKeyPressed(ImGuiKey_T, false) && !control::bound_keys(app.doc())[static_cast<std::size_t>(control::key_index("T"))])
        tap(app);
    if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_Z, false)) app.session().submit(io.KeyShift ? doc::redo() : doc::undo());
    if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_Y, false)) app.session().submit(doc::redo());
    if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_S, false)) {
        if (app.doc().file_path.empty()) {
            services_.post({ShellServices::Dialog::SaveFile, L"Save project", L"VJJJJ project", L"*.vjjjj", L"vjjjj", L"set.vjjjj", SaveProject});
        } else {
            app.session().submit(doc::save());
        }
    }
}

void Gui::handle_dialog_result(app::App& app) {
    if (!services_.done.load(std::memory_order_acquire)) return;
    const std::string path = services_.result;
    const int purpose = services_.result_purpose;
    services_.done.store(false, std::memory_order_relaxed);
    services_.busy.store(false, std::memory_order_release);
    if (path.empty()) return;
    switch (purpose) {
    case OpenProject: app.session().submit(doc::load(path)); break;
    case SaveProject: app.session().submit(doc::save(path)); break;
    case PickMedia:
    case PickShader: app.session().submit(doc::set_param(dialog_node_, "path", doc::Value::string(path))); break;
    case SaveAndCollect:
        app.session().submit(doc::save(path));
        start_collect(app, path);
        break;
    case AddClips: add_to_bin(app, add_clips_bin_, add_clips_at_, split_lines(path)); break;
    case AddMusic: add_music(app, split_lines(path)); break;
    case RecordTo: {
        const doc::Settings& s = app.doc().settings;
        app.recorder().start(path, s.width, s.height, static_cast<int>(std::lround(s.fps)), app.engine_time());
        break;
    }
    default: break;
    }
}

void Gui::start_record_dialog(app::App&) {
    services_.post({ShellServices::Dialog::SaveFile, L"Record output to", L"Video", L"*.mp4;*.mkv;*.mov", L"mp4",
                    widen(timestamp_name()), RecordTo});
}

void Gui::menu_bar(app::App& app, realtime::FrameContext& ctx) {
    auto status = app.session().status();
    if (!ImGui::BeginMainMenuBar()) return;
    if (logo_button(ImGui::GetFrameHeight() - 2.0f)) open_about_ = true;
    if (ImGui::BeginMenu(tr("File"))) {
        if (ImGui::MenuItem(tr("New"))) {
            app.session().submit(doc::replace_document(std::make_shared<doc::Document>(doc::make_default_document()), "New project"));
        }
        if (ImGui::MenuItem(tr("Open..."))) {
            services_.post({ShellServices::Dialog::OpenFile, L"Open project", L"VJJJJ project", L"*.vjjjj;*.json", L"vjjjj", L"", OpenProject});
        }
        if (ImGui::MenuItem(tr("Save"), "Ctrl+S")) {
            if (app.doc().file_path.empty()) {
                services_.post({ShellServices::Dialog::SaveFile, L"Save project", L"VJJJJ project", L"*.vjjjj", L"vjjjj", L"set.vjjjj", SaveProject});
            } else {
                app.session().submit(doc::save());
            }
        }
        if (ImGui::MenuItem(tr("Save As..."))) {
            services_.post({ShellServices::Dialog::SaveFile, L"Save project as", L"VJJJJ project", L"*.vjjjj", L"vjjjj", L"set.vjjjj", SaveProject});
        }
        ImGui::Separator();
        collect_menu_item(app);
        ImGui::Separator();
        if (ImGui::MenuItem(tr("Quit"), kQuitShortcut)) services_.request_close();
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu(tr("Edit"))) {
        if (ImGui::MenuItem(status && !status->undo_label.empty() ? (std::string(tr("Undo")) + " " + status->undo_label).c_str() : tr("Undo"), "Ctrl+Z", false,
                            status && status->can_undo)) {
            app.session().submit(doc::undo());
        }
        if (ImGui::MenuItem(status && !status->redo_label.empty() ? (std::string(tr("Redo")) + " " + status->redo_label).c_str() : tr("Redo"), "Ctrl+Y", false,
                            status && status->can_redo)) {
            app.session().submit(doc::redo());
        }
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu(tr("View"))) {
        for (const PanelEntry& p : panels()) ImGui::MenuItem(tr(p.name), nullptr, &(this->*(p.flag)));
        ImGui::Separator();
        ImGui::MenuItem(tr("Output behind GUI"), nullptr, &app.show_output);
        ImGui::Separator();
        if (ImGui::MenuItem(tr("Hide GUI"), "Tab")) gui_visible_ = false;
        if (ImGui::MenuItem(tr("Fullscreen"), "F11")) services_.toggle_fullscreen();
        ImGui::Separator();
        if (ImGui::BeginMenu(tr("Language"))) {
            // each language is named in itself, so it can be found whatever is active
            if (ImGui::MenuItem("English", nullptr, i18n::language() == i18n::Language::English)) set_language(i18n::Language::English);
            if (ImGui::MenuItem("日本語", nullptr, i18n::language() == i18n::Language::Japanese)) set_language(i18n::Language::Japanese);
            ImGui::EndMenu();
        }
        ImGui::EndMenu();
    }
    workspace_menu();
    if (ImGui::BeginMenu(tr("Output"))) {
        const bool open = services_.output_open.load();
        if (open) {
            if (ImGui::MenuItem(tr("Close output window"))) services_.close_output();
        } else {
            ImGui::TextDisabled(tr("Open the program output full screen on:"));
            for (const MonitorInfo& m : list_monitors()) {
                const std::string label = std::format("{} {}x{} {} Hz{}", m.name, m.rect.right - m.rect.left, m.rect.bottom - m.rect.top,
                                                      m.refresh_hz, m.primary ? " (primary)" : "");
                if (ImGui::MenuItem(label.c_str())) services_.open_output(m.rect);
            }
        }
        ImGui::EndMenu();
    }
    const engine::RecorderStatus rec = app.recorder().status();
    if (rec.recording) {
        ImGui::PushStyleColor(ImGuiCol_Text, theme::c().error_text);
        if (ImGui::MenuItem(std::format("REC {:.1f}s  (stop)", rec.seconds).c_str())) app.recorder().stop();
        ImGui::PopStyleColor();
    } else if (ImGui::MenuItem(tr("Record"))) {
        start_record_dialog(app);
    }
    collect_status();
    ImGui::Separator();
    perform_badge();
    ImGui::Separator();
    workspace_switcher();
    ImGui::Separator();
    tempo_bar(app);
    ImGui::Separator();
    flash_indicator(app);
    const std::string& path = app.doc().file_path;
    ImGui::TextDisabled(tr("%s%s"), path.empty() ? "untitled" : file_label(path).c_str(), status && status->dirty ? " *" : "");
    if (!path.empty() && ImGui::IsItemHovered()) ImGui::SetTooltip(tr("%s"), path.c_str());
    if (status && !status->message.empty()) {
        ImGui::Separator();
        ImGui::TextDisabled(tr("%s"), status->message.c_str());
    }
    if (log_errors_ > log_seen_errors_) {
        ImGui::PushStyleColor(ImGuiCol_Text, theme::c().error_text);
        if (ImGui::MenuItem(std::format("{} error(s) - show log", log_errors_ - log_seen_errors_).c_str())) show_log_ = true;
        ImGui::PopStyleColor();
    }
    ImGui::SameLine(ImGui::GetWindowWidth() - 190);
    ImGui::TextDisabled(tr("%.0f fps  %.2f ms"), 1000.0 / std::max(0.001, ctx.stats->last().interval_ms), ctx.stats->last().gpu_ms);
    ImGui::EndMainMenuBar();
}

// Flash guard state in the global bar (ADR-033): grey = fine, amber > 3 / s, red > the limit.
void Gui::flash_indicator(app::App& app) {
    const doc::Settings& s = app.doc().settings;
    if (s.flash_guard == 0) return;
    const engine::FlashGuard::State& st = app.flash_state();
    const float rate = st.flashes_per_second;
    ImVec4 col = theme::c().muted_text;
    if (rate > s.flash_limit) col = theme::c().error_text;
    else if (rate > 3.0f) col = theme::c().warning_text;
    if (st.limiting) ImGui::TextColored(theme::c().error_text, tr("FLASH %.1f/s LIMITING"), rate);
    else ImGui::TextColored(col, tr("flash %.1f/s"), rate);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip(tr("Flash guard: %.1f flashes per second on the program output (limit %.1f, mode %s).\n"
                          "More than about 3 per second can trigger photosensitive seizures. Project settings -> Flash guard."),
                          rate, s.flash_limit, s.flash_guard == 2 ? "Limit" : "Warn");
    if (ImGui::IsItemClicked()) show_settings_ = true;
    ImGui::Separator();
}

void Gui::tap(app::App& app) {
    const double now = app.engine_time();
    if (!tap_times_.empty() && now - tap_times_.back() > 2.0) tap_times_.clear();
    tap_times_.push_back(now);
    if (tap_times_.size() > 8) tap_times_.erase(tap_times_.begin());
    if (tap_times_.size() >= 3) {
        const double avg = (tap_times_.back() - tap_times_.front()) / static_cast<double>(tap_times_.size() - 1);
        app.session().submit(doc::set_bpm(static_cast<float>(60.0 / avg)));
    }
}

// Tempo controls in the menu bar: BPM field (drag, Shift = fine, click to type), tap, half/double,
// nudge (hold to slow down / speed up the beat clock), resync (the next bar starts now), beat lights.
void Gui::tempo_bar(app::App& app) {
    ImGuiIO& io = ImGui::GetIO();
    ImGui::Separator();
    float bpm = app.doc().settings.bpm;
    ImGui::SetNextItemWidth(78);
    if (ImGui::DragFloat("##bpm", &bpm, io.KeyShift ? 0.005f : 0.05f, 20.0f, 400.0f, "%.2f BPM", ImGuiSliderFlags_NoSpeedTweaks))
        app.session().submit(doc::set_bpm(bpm));
    if (ImGui::IsItemHovered()) ImGui::SetTooltip(tr("Drag to change (Shift: fine), click to type. T = tap"));
    if (ImGui::SmallButton(tr("Tap"))) tap(app);
    if (ImGui::SmallButton("/2")) app.session().submit(doc::set_bpm(bpm * 0.5f));
    if (ImGui::SmallButton(tr("x2"))) app.session().submit(doc::set_bpm(bpm * 2.0f));
    ImGui::SmallButton("<");
    const bool slow = ImGui::IsItemActive();
    if (ImGui::IsItemHovered()) ImGui::SetTooltip(tr("Hold: nudge the beat later"));
    ImGui::SmallButton(">");
    const bool fast = ImGui::IsItemActive();
    if (ImGui::IsItemHovered()) ImGui::SetTooltip(tr("Hold: nudge the beat earlier"));
    app.tempo_nudge = slow ? -0.08f : fast ? 0.08f : 0.0f;
    if (ImGui::SmallButton(tr("Sync"))) app.resync_bar();
    if (ImGui::IsItemHovered()) ImGui::SetTooltip(tr("Resync: the next bar starts now"));
    // beat lights: 4 per bar, the current one bright
    const double beat = app.beats();
    const int current = static_cast<int>(std::floor(std::fmod(beat, 4.0)));
    const float frac = static_cast<float>(beat - std::floor(beat));
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float h = ImGui::GetFrameHeight();
    for (int i = 0; i < 4; ++i) {
        const ImVec2 c(p.x + 8.0f + static_cast<float>(i) * 13.0f, p.y + h * 0.5f);
        const float glow = i == current ? 1.0f - frac * 0.6f : 0.18f;
        const ImU32 col = i == 0 ? theme::with_alpha(theme::c().beat_downbeat, glow) : theme::with_alpha(theme::c().beat, glow);
        dl->AddCircleFilled(c, 4.5f, col);
    }
    ImGui::Dummy(ImVec2(56, h));
}

} // namespace vjjjj::shell
