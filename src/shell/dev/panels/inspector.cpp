// Inspector and Modulators panels: parameter widgets, MIDI/OSC learn, mappings.
#include "../gui_common.hpp"

namespace vjjjj::shell {

bool Gui::param_widget(app::App& app, const doc::Node& n, const graph::ParamDef& p) {
    doc::Value v = p.default_value();
    if (auto it = n.params.find(p.key); it != n.params.end()) v = it->second;
    const doc::Value before = v;
    bool changed = false;
    const char* label = p.label.c_str();
    ImGui::PushID(p.key.c_str());
    switch (p.type) {
    case graph::ParamType::Float: changed = fine_drag(label, &v.v[0], 1, p.min, p.max); break;
    case graph::ParamType::Int: {
        int i = static_cast<int>(std::lround(v.v[0]));
        if ((changed = ImGui::SliderInt(label, &i, static_cast<int>(p.min), static_cast<int>(p.max)))) v.v[0] = static_cast<float>(i);
        break;
    }
    case graph::ParamType::Bool: {
        bool b = v.v[0] > 0.5f;
        if ((changed = ImGui::Checkbox(label, &b))) v.v[0] = b ? 1.0f : 0.0f;
        break;
    }
    case graph::ParamType::Enum: {
        int i = std::clamp(static_cast<int>(std::lround(v.v[0])), 0, static_cast<int>(p.options.size()) - 1);
        std::vector<const char*> items;
        for (const auto& o : p.options) items.push_back(o.c_str());
        if ((changed = ImGui::Combo(label, &i, items.data(), static_cast<int>(items.size())))) v.v[0] = static_cast<float>(i);
        break;
    }
    case graph::ParamType::Color: changed = ImGui::ColorEdit4(label, v.v.data(), ImGuiColorEditFlags_Float); break;
    case graph::ParamType::Vec2: changed = fine_drag(label, v.v.data(), 2, p.min, p.max); break;
    case graph::ParamType::String: {
        std::string s = v.s;
        if (p.file_filter == "multiline") {
            ImGui::InputTextMultiline(label, &s, ImVec2(ImGui::CalcItemWidth(), ImGui::GetTextLineHeight() * 4));
            if (ImGui::IsItemDeactivatedAfterEdit()) {
                v = doc::Value::string(s);
                changed = true;
            }
            break;
        }
        if (p.file_filter.empty()) {
            ImGui::InputText(label, &s);
            if (ImGui::IsItemDeactivatedAfterEdit()) {
                v = doc::Value::string(s);
                changed = true;
            }
            break;
        }
        ImGui::SetNextItemWidth(ImGui::CalcItemWidth() - 70);
        ImGui::InputText("##s", &s);
        if (ImGui::IsItemDeactivatedAfterEdit()) {
            v = doc::Value::string(s);
            changed = true;
        }
        ImGui::SameLine();
        if (ImGui::Button(tr("Browse"))) {
            dialog_node_ = n.id;
            const bool shader = p.file_filter == "hlsl";
            services_.post({ShellServices::Dialog::OpenFile, shader ? L"Choose shader" : L"Choose video or image",
                            shader ? L"HLSL shader" : L"Media", shader ? L"*.hlsl" : L"*.mp4;*.mov;*.mkv;*.avi;*.webm;*.png;*.jpg;*.jpeg;*.bmp;*.gif",
                            L"", L"", shader ? PickShader : PickMedia});
        }
        ImGui::SameLine();
        ImGui::TextUnformatted(label);
        break;
    }
    }
    if (ImGui::IsItemActivated()) gesture_ = ++gesture_counter_;
    param_context_menu(app, n, p);
    // Show the modulated value next to mapped parameters.
    const engine::NodeRuntime* rt = app.runtime().node(n.id);
    const bool mapped = std::any_of(app.doc().mappings.begin(), app.doc().mappings.end(),
                                    [&](const doc::Mapping& m) { return m.node == n.id && m.param == p.key; });
    if (mapped && rt) {
        auto it = rt->resolved.find(p.key);
        if (it != rt->resolved.end()) {
            ImGui::SameLine();
            ImGui::TextColored(theme::c().accent_text, tr("~ %.3f"), it->second.v[0]);
        }
    }
    ImGui::PopID();
    if (changed && !(v == before)) {
        app.session().submit(doc::set_param(n.id, p.key, v, p.type == graph::ParamType::String ? 0 : gesture_));
        const int comps = p.type == graph::ParamType::Color ? 4 : p.type == graph::ParamType::Vec2 ? 2 : 1;
        for (int c = 0; c < comps; ++c) app.touch({n.id, p.key, c}); // automation recording
    }
    return changed;
}

void Gui::param_context_menu(app::App& app, const doc::Node& n, const graph::ParamDef& p) {
    if (p.type == graph::ParamType::String) return;
    if (!ImGui::BeginPopupContextItem("param_ctx")) return;
    const float mn = p.type == graph::ParamType::Bool ? 0.0f : p.min;
    const float mx = p.type == graph::ParamType::Bool ? 1.0f : p.max;
    if (ImGui::MenuItem(tr("MIDI learn"))) {
        learn_ = {true, false, n.id, p.key, 0, mn, mx, app.midi().event_count.load()};
    }
    if (ImGui::MenuItem(tr("OSC learn"))) {
        learn_ = {true, true, n.id, p.key, 0, mn, mx, app.osc().message_count.load()};
    }
    if (p.type == graph::ParamType::Float || p.type == graph::ParamType::Int || p.type == graph::ParamType::Bool || p.type == graph::ParamType::Enum) {
        // Key held = the far end of the range (or the other value of a switch); released = as now.
        float cur = p.def[0];
        if (auto it = n.params.find(p.key); it != n.params.end()) cur = it->second.v[0];
        const float on = std::abs(cur - mx) > 1e-6f ? mx : mn;
        (void)key_learn_item(tr("Learn key (while held)"), KeyLearn{KeyLearn::Param, n.id, {}, -1, p.key, cur, on, p.label});
    }
    pointer_items(app, n, p);
    if (ImGui::BeginMenu(tr("Map to modulator"), !app.doc().modulators.empty())) {
        for (const doc::Modulator& m : app.doc().modulators) {
            if (ImGui::MenuItem(m.label.c_str())) {
                app.session().submit(doc::add_mapping({doc::ObjectId::generate(), m.id, n.id, p.key, 0, mn, mx, doc::MapMode::Replace}));
            }
        }
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu(tr("Drive from sequencer lane"), !app.doc().sequencers.empty() && (p.type == graph::ParamType::Float || p.type == graph::ParamType::Int ||
                                                                                       p.type == graph::ParamType::Bool || p.type == graph::ParamType::Enum))) {
        for (const doc::Sequencer& s : app.doc().sequencers)
            for (std::size_t i = 0; i < s.lanes.size(); ++i) {
                const std::string label = s.name + " / " + (s.lanes[i].name.empty() ? "Lane" : s.lanes[i].name);
                if (ImGui::MenuItem(label.c_str())) {
                    float cur = p.def[0];
                    if (auto it = n.params.find(p.key); it != n.params.end()) cur = it->second.v[0];
                    // off = the parameter's minimum, on = its current value (or the maximum)
                    seq_assign(app, s, i, n.id, p.key, mn, std::abs(cur - mn) > 1e-6f ? cur : mx);
                }
            }
        ImGui::EndMenu();
    }
    if (ImGui::MenuItem(tr("Add to timeline"))) {
        doc::Value cur = p.default_value();
        if (auto it = n.params.find(p.key); it != n.params.end()) cur = it->second;
        const int comps = p.type == graph::ParamType::Color ? 3 : p.type == graph::ParamType::Vec2 ? 2 : 1;
        for (int c = 0; c < comps; ++c) {
            doc::Track t;
            t.id = doc::ObjectId::generate();
            t.node = n.id;
            t.param = p.key;
            t.component = c;
            t.keys.push_back({app.transport.position, cur.v[static_cast<std::size_t>(c)], doc::Interp::Smooth});
            app.session().submit(doc::add_track(std::move(t)));
        }
        show_timeline_ = true;
    }
    if (ImGui::MenuItem(tr("Reset to default"))) app.session().submit(doc::set_param(n.id, p.key, p.default_value()));
    ImGui::EndPopup();
}

void Gui::check_learn(app::App& app) {
    if (!learn_.active) return;
    if (!learn_.osc) {
        if (app.midi().event_count.load(std::memory_order_acquire) == learn_.start_count) return;
        const std::uint32_t ev = app.midi().last_event.load();
        const int kind = static_cast<int>(ev >> 16);
        const int ch = static_cast<int>((ev >> 8) & 0xFF);
        const int num = static_cast<int>(ev & 0xFF);
        const doc::ObjectId mod = doc::ObjectId::generate();
        app.session().submit(doc::add_modulator(mod, "midi_cc",
                                                {{"channel", doc::Value::number(static_cast<float>(ch))},
                                                 {"number", doc::Value::number(static_cast<float>(num))},
                                                 {"kind", doc::Value::number(kind == control::kMidiKindNote ? 1.0f : 0.0f)}}));
        app.session().submit(doc::set_modulator_param(mod, "label", doc::Value::string(std::format("{} {}:{}", kind == control::kMidiKindNote ? "Note" : "CC", ch, num))));
        app.session().submit(doc::add_mapping({doc::ObjectId::generate(), mod, learn_.node, learn_.param, learn_.component, learn_.min, learn_.max, doc::MapMode::Replace}));
    } else {
        if (app.osc().message_count.load(std::memory_order_acquire) == learn_.start_count) return;
        const auto& e = app.osc().entries()[app.osc().last_slot.load()];
        const std::string address = e.address;
        const doc::ObjectId mod = doc::ObjectId::generate();
        app.session().submit(doc::add_modulator(mod, "osc", {{"address", doc::Value::string(address)}}));
        app.session().submit(doc::set_modulator_param(mod, "label", doc::Value::string("OSC " + address)));
        app.session().submit(doc::add_mapping({doc::ObjectId::generate(), mod, learn_.node, learn_.param, learn_.component, learn_.min, learn_.max, doc::MapMode::Replace}));
    }
    learn_.active = false;
}

void Gui::inspector(app::App& app) {
    const ImVec2 ds = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowPos(ImVec2(ds.x * 0.62f, 22), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(ds.x * 0.38f, ds.y * 0.34f), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin(panel_title("Inspector"), &show_inspector_)) {
        ImGui::End();
        return;
    }
    const doc::Node* n = app.doc().find_node(selected_);
    if (!n) {
        ImGui::TextDisabled(tr("Select a node. Right-click the graph background to add nodes."));
        ImGui::End();
        return;
    }
    const graph::NodeTypeDesc* desc = app.registry().find(n->type);
    ImGui::Text(tr("%s"), desc ? desc->name.c_str() : n->type.c_str());
    ImGui::SameLine();
    ImGui::TextDisabled(tr("%s  %s"), n->type.c_str(), n->id.to_hex().c_str());
    std::string label = n->label;
    if (ImGui::InputText(tr("Label"), &label, ImGuiInputTextFlags_EnterReturnsTrue)) app.session().submit(doc::set_label(n->id, label));
    bool bypass = n->bypass;
    if (ImGui::Checkbox(tr("Bypass"), &bypass)) app.session().submit(doc::set_bypass(n->id, bypass));
    ImGui::SameLine();
    if (ImGui::Button(tr("Delete node"))) {
        app.session().submit(doc::remove_node(n->id));
        selected_ = {};
        ImGui::End();
        return;
    }
    if (learn_.active && learn_.node == n->id) {
        ImGui::TextColored(theme::c().warning_text, tr("Waiting for %s input for '%s'..."), learn_.osc ? "OSC" : "MIDI", learn_.param.c_str());
        ImGui::SameLine();
        if (ImGui::SmallButton(tr("cancel"))) learn_.active = false;
    }
    if (const engine::NodeRuntime* rt = app.runtime().node(n->id); rt && !rt->error.empty()) {
        ImGui::PushStyleColor(ImGuiCol_Text, theme::c().error_text);
        ImGui::TextWrapped(tr("%s"), rt->error.c_str());
        ImGui::PopStyleColor();
    }
    if (desc && desc->kind == graph::NodeKind::Video) {
        const engine::VideoStatus vs = app.runtime().video_status(n->id);
        if (vs.active) {
            ImGui::TextDisabled(tr("%s  %dx%d %s %.2f fps  %.1f / %.1f s  decoded %llu skipped %llu"), vs.state.c_str(), vs.width, vs.height,
                                vs.codec.c_str(), vs.fps, vs.duration > 0 ? std::fmod(vs.position, vs.duration) : vs.position, vs.duration,
                                static_cast<unsigned long long>(vs.decoded), static_cast<unsigned long long>(vs.skipped));
        }
    }
    if (desc && desc->kind == graph::NodeKind::ShaderFile) {
        auto it = n->params.find("path");
        if (it != n->params.end() && !it->second.s.empty() && ImGui::SmallButton(tr("Open in editor"))) {
            services_.post({ShellServices::Dialog::OpenExternal, L"", L"", L"", L"",
                            widen(doc::resolve_media_path(app.doc(), it->second.s)), 0});
        }
        ImGui::TextDisabled(tr("Saving the file recompiles it in the background."));
    }
    ImGui::Separator();
    for (const graph::ParamDef& p : params_for(app, *n)) param_widget(app, *n, p);
    ImGui::TextDisabled(tr("Right-click a parameter: MIDI/OSC learn, map to modulator."));

    // Mappings into this node.
    bool header = false;
    for (const doc::Mapping& m : app.doc().mappings) {
        if (m.node != n->id) continue;
        if (!header) {
            ImGui::Separator();
            ImGui::TextUnformatted(tr("Modulation"));
            header = true;
        }
        const doc::Modulator* mod = app.doc().find_modulator(m.source);
        ImGui::PushID(static_cast<int>(m.id.value & 0x7fffffff));
        ImGui::Text(tr("%s -> %s"), mod ? mod->label.c_str() : "?", m.param.c_str());
        doc::Mapping edit = m;
        bool ch = false;
        ImGui::SetNextItemWidth(140);
        ch |= ImGui::DragFloatRange2("range", &edit.min, &edit.max, 0.01f);
        ImGui::SameLine();
        int mode = static_cast<int>(edit.mode);
        ImGui::SetNextItemWidth(90);
        const char* modes[] = {"replace", "add", "multiply"};
        if (ImGui::Combo("##mode", &mode, modes, 3)) {
            edit.mode = static_cast<doc::MapMode>(mode);
            ch = true;
        }
        ImGui::SameLine();
        ImGui::SetNextItemWidth(60);
        ch |= ImGui::SliderInt(tr("comp"), &edit.component, 0, 3);
        if (ImGui::IsItemActivated()) gesture_ = ++gesture_counter_;
        ImGui::SameLine();
        const bool remove = ImGui::SmallButton(tr("x"));
        // MOD-2 shaping: curve, smoothing, steps, with the shaped value as a bar.
        ImGui::ProgressBar(app.modulation().mapping_value(m.id), ImVec2(60, 0), "");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(100);
        if (ImGui::Combo(tr("curve"), &edit.curve, kCurveNames, 4)) ch = true;
        ImGui::SameLine();
        float ms = edit.smooth * 1000.0f;
        ImGui::SetNextItemWidth(80);
        if (ImGui::DragFloat(tr("smooth"), &ms, 2.0f, 0.0f, 5000.0f, ms > 0.0f ? "%.0f ms" : "off")) {
            edit.smooth = std::max(0.0f, ms) / 1000.0f;
            ch = true;
        }
        if (ImGui::IsItemActivated()) gesture_ = ++gesture_counter_;
        ImGui::SameLine();
        ImGui::SetNextItemWidth(60);
        if (ImGui::DragInt(tr("steps"), &edit.steps, 0.1f, 0, 64, edit.steps > 1 ? "%d" : "off")) ch = true;
        if (ImGui::IsItemActivated()) gesture_ = ++gesture_counter_;
        if (remove) app.session().submit(doc::remove_mapping(m.id));
        else if (ch) app.session().submit(doc::update_mapping(edit, gesture_));
        ImGui::PopID();
    }
    ImGui::End();
}

void Gui::modulators(app::App& app) {
    const ImVec2 ds = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowPos(ImVec2(ds.x * 0.62f, ds.y * 0.55f + 22), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(ds.x * 0.38f, ds.y * 0.45f - 22), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin(panel_title("Modulators"), &show_modulators_)) {
        ImGui::End();
        return;
    }
    if (ImGui::Button(tr("Add..."))) ImGui::OpenPopup(tr("add_mod"));
    if (ImGui::BeginPopup(tr("add_mod"))) {
        for (int i = 0; i < kModTypeCount; ++i) {
            if (ImGui::MenuItem(kModNames[i])) {
                const doc::ObjectId id = doc::ObjectId::generate();
                app.session().submit(doc::add_modulator(id, kModTypes[i]));
                app.session().submit(doc::set_modulator_param(id, "label", doc::Value::string(std::format("{} {}", kModNames[i], app.doc().modulators.size() + 1))));
            }
        }
        ImGui::EndPopup();
    }
    ImGui::SameLine();
    ImGui::TextDisabled(tr("Right-click a node parameter to map a modulator to it."));
    for (const doc::Modulator& m : app.doc().modulators) {
        ImGui::PushID(static_cast<int>(m.id.value & 0x7fffffff));
        ImGui::Separator();
        const float v = app.modulation().value(m.id);
        ImGui::ProgressBar(v, ImVec2(80, 0), "");
        ImGui::SameLine();
        ImGui::Text(tr("%s"), m.label.c_str());
        ImGui::SameLine();
        ImGui::TextDisabled(tr("(%s)"), m.type.c_str());
        ImGui::SameLine(ImGui::GetWindowWidth() - 30);
        if (ImGui::SmallButton(tr("x"))) app.session().submit(doc::remove_modulator(m.id));
        for (const graph::ParamDef& p : modulator_params(m.type)) {
            doc::Value val = p.default_value();
            if (auto it = m.params.find(p.key); it != m.params.end()) val = it->second;
            const doc::Value before = val;
            ImGui::PushID(p.key.c_str());
            ImGui::SetNextItemWidth(200);
            bool changed = false;
            switch (p.type) {
            case graph::ParamType::Float:
                changed = ImGui::SliderFloat(p.label.c_str(), &val.v[0], p.min, p.max, "%.3f", p.min > 0.0f ? ImGuiSliderFlags_Logarithmic : 0);
                break;
            case graph::ParamType::Int: {
                int i = static_cast<int>(val.v[0]);
                if ((changed = ImGui::SliderInt(p.label.c_str(), &i, static_cast<int>(p.min), static_cast<int>(p.max)))) val.v[0] = static_cast<float>(i);
                break;
            }
            case graph::ParamType::Bool: {
                bool b = val.v[0] > 0.5f;
                if ((changed = ImGui::Checkbox(p.label.c_str(), &b))) val.v[0] = b ? 1.0f : 0.0f;
                break;
            }
            case graph::ParamType::Enum: {
                int i = std::clamp(static_cast<int>(val.v[0]), 0, static_cast<int>(p.options.size()) - 1);
                std::vector<const char*> items;
                for (const auto& o : p.options) items.push_back(o.c_str());
                if ((changed = ImGui::Combo(p.label.c_str(), &i, items.data(), static_cast<int>(items.size())))) val.v[0] = static_cast<float>(i);
                break;
            }
            case graph::ParamType::String: {
                std::string s = val.s;
                ImGui::InputText(p.label.c_str(), &s);
                if (ImGui::IsItemDeactivatedAfterEdit()) {
                    val = doc::Value::string(s);
                    changed = true;
                }
                break;
            }
            default: break;
            }
            if (ImGui::IsItemActivated()) gesture_ = ++gesture_counter_;
            if (changed && !(val == before)) app.session().submit(doc::set_modulator_param(m.id, p.key, val, gesture_));
            ImGui::PopID();
        }
        ImGui::PopID();
    }
    ImGui::End();
}

} // namespace vjjjj::shell
