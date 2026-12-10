// Timeline and Cues panels.
#include "../gui_common.hpp"

namespace vjjjj::shell {

void Gui::timeline(app::App& app) {
    const doc::Document& d = app.doc();
    const ImVec2 ds = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowPos(ImVec2(0, ds.y * 0.70f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(ds.x * 0.62f, ds.y * 0.30f), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin(panel_title("Timeline"), &show_timeline_)) {
        ImGui::End();
        return;
    }
    app::App::Transport& transport = app.transport;
    if (ImGui::Button(transport.playing ? tr("Pause") : tr("Play"))) transport.playing = !transport.playing;
    ImGui::SameLine();
    if (ImGui::Button(tr("Stop"))) {
        transport.playing = false;
        transport.position = 0.0;
        app.set_recording(false);
    }
    ImGui::SameLine();
    bool rec = transport.recording;
    ImGui::PushStyleColor(ImGuiCol_CheckMark, theme::c().record_text);
    if (ImGui::Checkbox(tr("Rec automation"), &rec)) app.set_recording(rec);
    ImGui::PopStyleColor();
    ImGui::SameLine();
    const int bar = static_cast<int>(transport.position / 4.0) + 1;
    ImGui::Text(tr("  %d.%d  (%.2f beats)"), bar, static_cast<int>(std::fmod(transport.position, 4.0)) + 1, transport.position);
    ImGui::SameLine();
    double length = d.timeline.length;
    ImGui::SetNextItemWidth(80);
    ImGui::InputDouble("length", &length, 0, 0, "%.0f");
    if (ImGui::IsItemDeactivatedAfterEdit()) app.session().submit(doc::set_timeline(length, d.timeline.loop));
    ImGui::SameLine();
    bool loop = d.timeline.loop;
    if (ImGui::Checkbox(tr("loop"), &loop)) app.session().submit(doc::set_timeline(d.timeline.length, loop));
    if (transport.recording) {
        ImGui::SameLine();
        ImGui::TextColored(theme::c().error_text, tr("recording %zu parameter(s)"), app.recording_targets().size());
    }

    const float header_w = 230.0f;
    const float lane_h = 34.0f;
    const float lane_w = std::max(100.0f, ImGui::GetContentRegionAvail().x - header_w - 8.0f);
    const double len = std::max(0.25, d.timeline.length);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    auto x_of = [&](float x0, double t) { return x0 + static_cast<float>(t / len) * lane_w; };

    // Ruler: click or drag to move the playhead.
    ImGui::Dummy(ImVec2(header_w - 8.0f, 18));
    ImGui::SameLine(header_w);
    const ImVec2 r0 = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton("ruler", ImVec2(lane_w, 18));
    if (ImGui::IsItemActive()) transport.position = std::clamp((ImGui::GetIO().MousePos.x - r0.x) / lane_w * len, 0.0, len);
    dl->AddRectFilled(r0, ImVec2(r0.x + lane_w, r0.y + 18), theme::c().track_bg);
    for (int b = 0; b <= static_cast<int>(len); ++b) {
        const float x = x_of(r0.x, b);
        const bool bar_line = b % 4 == 0;
        dl->AddLine(ImVec2(x, r0.y + (bar_line ? 2.0f : 10.0f)), ImVec2(x, r0.y + 18), (bar_line ? theme::c().grid_major : theme::c().grid_minor));
        if (bar_line) dl->AddText(ImVec2(x + 3, r0.y + 1), theme::c().ruler_text, std::to_string(b / 4 + 1).c_str());
    }

    if (d.timeline.tracks.empty()) {
        ImGui::TextDisabled(tr("No tracks. Right-click a parameter in the Inspector -> Add to timeline, or enable Rec automation and play."));
    }
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    for (const doc::Track& t : d.timeline.tracks) {
        const doc::Node* n = d.find_node(t.node);
        if (!n) continue;
        ImGui::PushID(static_cast<int>(t.id.value & 0x7fffffff));
        const graph::NodeTypeDesc* desc = app.registry().find(n->type);
        bool enabled = t.enabled;
        if (ImGui::Checkbox("##en", &enabled)) app.session().submit(doc::set_track_enabled(t.id, enabled));
        ImGui::SameLine();
        const std::string name = std::format("{}.{}{}", n->label.empty() ? (desc ? desc->name : n->type) : n->label, t.param,
                                             t.component ? std::format("[{}]", t.component) : std::string());
        ImGui::TextUnformatted(name.c_str());
        ImGui::SameLine(header_w - 26);
        if (ImGui::SmallButton(tr("x"))) app.session().submit(doc::remove_track(t.id));
        ImGui::SameLine(header_w);

        const auto [vmin, vmax] = param_range(app, *n, t.param);
        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        ImGui::InvisibleButton("lane", ImVec2(lane_w, lane_h), ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
        const bool hovered = ImGui::IsItemHovered();
        auto y_of = [&](float v) { return p0.y + lane_h - 3.0f - (std::clamp(v, vmin, vmax) - vmin) / (vmax - vmin) * (lane_h - 6.0f); };
        auto t_at = [&](float x) { return std::clamp(static_cast<double>((x - p0.x) / lane_w) * len, 0.0, len); };
        auto v_at = [&](float y) { return vmin + std::clamp((p0.y + lane_h - 3.0f - y) / (lane_h - 6.0f), 0.0f, 1.0f) * (vmax - vmin); };
        auto snap = [&](double tt) { return ImGui::GetIO().KeyAlt ? tt : std::round(tt * 4.0) / 4.0; }; // 1/16 notes; Alt = free

        dl->AddRectFilled(p0, ImVec2(p0.x + lane_w, p0.y + lane_h), t.enabled ? theme::c().lane_active_bg : theme::c().lane_bg);
        ImVec2 prev;
        for (int i = 0; i <= 120; ++i) {
            const double tt = len * i / 120.0;
            const ImVec2 pt(x_of(p0.x, tt), y_of(control::evaluate_track(t, tt)));
            if (i) dl->AddLine(prev, pt, t.enabled ? theme::c().connect : theme::c().curve, 1.5f);
            prev = pt;
        }
        int hot = -1;
        for (std::size_t k = 0; k < t.keys.size(); ++k) {
            const ImVec2 c(x_of(p0.x, t.keys[k].t), y_of(t.keys[k].v));
            const bool close_by = std::abs(mouse.x - c.x) < 6 && std::abs(mouse.y - c.y) < 6;
            if (close_by && hovered) hot = static_cast<int>(k);
            dl->AddQuadFilled(ImVec2(c.x, c.y - 5), ImVec2(c.x + 5, c.y), ImVec2(c.x, c.y + 5), ImVec2(c.x - 5, c.y),
                              close_by ? theme::c().target : theme::c().key);
        }
        if (hot >= 0 && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
            key_drag_ = {true, t.id, t.keys[static_cast<std::size_t>(hot)].t, ++gesture_counter_};
        } else if (hot >= 0 && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
            app.session().submit(doc::remove_key(t.id, t.keys[static_cast<std::size_t>(hot)].t));
        } else if (hot < 0 && hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
            app.session().submit(doc::set_key(t.id, {snap(t_at(mouse.x)), v_at(mouse.y), doc::Interp::Smooth}));
        }
        if (key_drag_.active && key_drag_.track == t.id) {
            if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
                const doc::Key nk{snap(t_at(mouse.x)), v_at(mouse.y), doc::Interp::Smooth};
                app.session().submit(doc::move_key(t.id, key_drag_.from_t, nk, key_drag_.gesture));
                key_drag_.from_t = nk.t;
            } else {
                key_drag_.active = false;
            }
        }
        if (hovered && hot < 0) ImGui::SetTooltip(tr("double-click: add key   drag a key: move   right-click a key: delete   Alt: no snap"));
        ImGui::PopID();
    }
    const float px = x_of(r0.x, transport.position);
    dl->AddLine(ImVec2(px, r0.y), ImVec2(px, ImGui::GetCursorScreenPos().y), transport.recording ? theme::c().record_head : theme::c().playhead, 2.0f);
    ImGui::End();
}


namespace {
struct QuantizeOption {
    const char* name;
    double beats;
};
constexpr QuantizeOption kQuantize[] = {{"Now", 0.0}, {"Beat", 1.0}, {"Bar", 4.0}, {"2 bars", 8.0}, {"4 bars", 16.0}};
const char* quantize_name(double q) {
    for (const QuantizeOption& o : kQuantize)
        if (std::abs(o.beats - q) < 1e-6) return o.name;
    return "Custom";
}
} // namespace

void Gui::cues(app::App& app) {
    const doc::Document& d = app.doc();
    const ImVec2 ds = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowPos(ImVec2(ds.x * 0.62f, ds.y * 0.34f + 22), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(ds.x * 0.38f, ds.y * 0.21f), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin(panel_title("Cues"), &show_cues_)) {
        ImGui::End();
        return;
    }
    // MIDI learn for a cue trigger: the next note-on assigns it.
    if (cue_learn_.active && app.midi().event_count.load(std::memory_order_acquire) != cue_learn_.start_count) {
        const std::uint32_t ev = app.midi().last_event.load();
        if (static_cast<int>(ev >> 16) == control::kMidiKindNote) {
            if (const doc::Cue* c = d.find_cue(cue_learn_.cue)) {
                doc::Cue edit = *c;
                edit.midi_channel = static_cast<int>((ev >> 8) & 0xFF);
                edit.midi_note = static_cast<int>(ev & 0xFF);
                app.session().submit(doc::update_cue(std::move(edit)));
            }
            cue_learn_.active = false;
        } else {
            cue_learn_.start_count = app.midi().event_count.load();
        }
    }

    const control::CuePlayer& player = app.cue_player();
    if (ImGui::Button(tr("Store cue"))) {
        doc::Cue c = app.capture_cue(std::format("Cue {}", d.cues.size() + 1));
        selected_cue_ = c.id;
        app.session().submit(doc::add_cue(std::move(c)));
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip(tr("Store the current values of every node (file paths excluded)"));
    ImGui::SameLine();
    const doc::Node* sel_node = d.find_node(selected_);
    ImGui::BeginDisabled(!sel_node);
    if (ImGui::Button(tr("Store selected node"))) {
        const std::vector<doc::ObjectId> only{selected_};
        doc::Cue c = app.capture_cue(std::format("{} {}", sel_node->label.empty() ? std::string("Cue") : sel_node->label, d.cues.size() + 1), &only);
        selected_cue_ = c.id;
        app.session().submit(doc::add_cue(std::move(c)));
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(player.phase() == control::CuePlayer::Phase::Idle);
    if (ImGui::Button(tr("Stop"))) app.stop_cue();
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::TextDisabled(tr("keys 1-9 launch"));
    ImGui::SameLine();
    if (ImGui::SmallButton(tr("Sections..."))) show_sections_ = true;

    if (d.cues.empty()) {
        ImGui::TextDisabled(tr("No cues. A cue stores parameter values; launching it fades to them in time with the beat."));
        ImGui::End();
        return;
    }

    const float list_h = std::max(80.0f, ImGui::GetContentRegionAvail().y * (d.find_cue(selected_cue_) ? 0.45f : 1.0f));
    if (ImGui::BeginTable("cue_list", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingStretchProp, ImVec2(0, list_h))) {
        ImGui::TableSetupColumn("#", ImGuiTableColumnFlags_WidthFixed, 22);
        ImGui::TableSetupColumn("Cue", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("Timing", ImGuiTableColumnFlags_WidthFixed, 110);
        ImGui::TableSetupColumn("Trigger", ImGuiTableColumnFlags_WidthFixed, 90);
        for (std::size_t i = 0; i < d.cues.size(); ++i) {
            const doc::Cue& c = d.cues[i];
            ImGui::PushID(static_cast<int>(i));
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextDisabled(tr("%zu"), i + 1);
            ImGui::TableNextColumn();
            const bool active = player.cue() == c.id && player.phase() != control::CuePlayer::Phase::Idle;
            if (active) {
                const float prog = static_cast<float>(player.progress(app.beats()));
                const ImVec2 p0 = ImGui::GetCursorScreenPos();
                const float w = ImGui::GetContentRegionAvail().x;
                const ImU32 col = player.phase() == control::CuePlayer::Phase::Waiting ? theme::c().pending_badge : theme::c().playing_fill;
                const float fill = player.phase() == control::CuePlayer::Phase::Waiting ? w : w * prog;
                ImGui::GetWindowDrawList()->AddRectFilled(p0, ImVec2(p0.x + fill, p0.y + ImGui::GetFrameHeight()), col, 3.0f);
            }
            if (c.momentary) { // shows while the button is held
                const float lv = app.cue_flash().level(c.id);
                if (lv > 0.0f) {
                    const ImVec2 p0 = ImGui::GetCursorScreenPos();
                    ImGui::GetWindowDrawList()->AddRectFilled(p0, ImVec2(p0.x + ImGui::GetContentRegionAvail().x * lv, p0.y + ImGui::GetFrameHeight()),
                                                              theme::c().playing_fill, 3.0f);
                }
                ImGui::Button(c.name.empty() ? "(unnamed)" : c.name.c_str(), ImVec2(-1, 0));
                if (ImGui::IsItemActivated()) {
                    app.flash_cue(c.id, true);
                    selected_cue_ = c.id;
                }
                if (ImGui::IsItemDeactivated()) app.flash_cue(c.id, false);
            } else if (ImGui::Button(c.name.empty() ? "(unnamed)" : c.name.c_str(), ImVec2(-1, 0))) {
                app.launch_cue(c.id);
                selected_cue_ = c.id;
            }
            if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) selected_cue_ = c.id;
            if (ImGui::IsItemHovered()) ImGui::SetTooltip(tr("Click: launch. Right-click: edit. %zu values"), c.values.size());
            ImGui::TableNextColumn();
            if (c.fade > 0.0) ImGui::Text(tr("%s, %.4g beats"), quantize_name(c.quantize), c.fade);
            else ImGui::Text(tr("%s, cut"), quantize_name(c.quantize));
            ImGui::TableNextColumn();
            {
                const int k = control::cue_key(d, i, control::bound_keys(d));
                std::string trig = k >= 0 ? std::string(control::key_name(k)) : std::string();
                if (c.midi_note >= 0) trig += std::format("{}Note {}", trig.empty() ? "" : " ", c.midi_note);
                else if (!c.osc_address.empty()) trig += trig.empty() ? "OSC" : " OSC";
                if (c.momentary) trig += trig.empty() ? "hold" : " hold";
                if (trig.empty()) ImGui::TextDisabled("-");
                else ImGui::TextUnformatted(trig.c_str());
            }
            ImGui::PopID();
        }
        ImGui::EndTable();
    }

    const doc::Cue* sel = d.find_cue(selected_cue_);
    if (sel) {
        ImGui::SeparatorText(tr("Edit cue"));
        doc::Cue edit = *sel;
        bool changed = false;
        if (ImGui::InputText(tr("Name"), &edit.name, ImGuiInputTextFlags_EnterReturnsTrue)) changed = true;
        float fade = static_cast<float>(edit.fade);
        ImGui::SetNextItemWidth(120);
        if (ImGui::DragFloat(tr("Fade (beats)"), &fade, 0.05f, 0.0f, 64.0f, "%.2f")) {
            edit.fade = fade;
            changed = true;
        }
        if (ImGui::IsItemActivated()) gesture_ = ++gesture_counter_;
        const std::uint64_t gesture = ImGui::IsItemActive() ? gesture_ : 0;
        ImGui::SameLine();
        ImGui::SetNextItemWidth(100);
        if (ImGui::BeginCombo("Launch on", quantize_name(edit.quantize))) {
            for (const QuantizeOption& o : kQuantize) {
                if (ImGui::Selectable(o.name, std::abs(o.beats - edit.quantize) < 1e-6)) {
                    edit.quantize = o.beats;
                    changed = true;
                }
            }
            ImGui::EndCombo();
        }
        int note = edit.midi_note;
        ImGui::SetNextItemWidth(120);
        if (ImGui::InputInt(tr("MIDI note"), &note)) {
            edit.midi_note = std::clamp(note, -1, 127);
            changed = true;
        }
        ImGui::SameLine();
        if (cue_learn_.active && cue_learn_.cue == edit.id) {
            if (ImGui::Button(tr("Press a key..."))) cue_learn_.active = false;
        } else if (ImGui::Button(tr("Learn"))) {
            cue_learn_ = {true, edit.id, app.midi().event_count.load()};
        }
        ImGui::SameLine();
        ImGui::TextDisabled(edit.midi_note < 0 ? tr("(-1 = none)") : edit.midi_channel ? tr("ch %d") : tr("any channel"), edit.midi_channel);
        if (ImGui::InputText(tr("OSC address"), &edit.osc_address, ImGuiInputTextFlags_EnterReturnsTrue)) changed = true;
        if (ImGui::IsItemHovered()) ImGui::SetTooltip(tr("A value above 0.5 at this address launches the cue"));
        {
            const bool waiting = key_learn_.target == KeyLearn::Cue && key_learn_.id == edit.id;
            ImGui::TextUnformatted(tr("Key"));
            ImGui::SameLine();
            if (ImGui::Button(waiting ? tr("press a key...") : edit.key.empty() ? tr("(none)") : edit.key.c_str(), ImVec2(110, 0))) {
                if (waiting) key_learn_ = {};
                else key_learn_ = KeyLearn{KeyLearn::Cue, edit.id, {}, -1, {}, 0, 1, edit.name};
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip(tr("Click, then press a key. Right-click: clear (the first nine cues also answer to 1-9)"));
            if (ImGui::IsItemClicked(ImGuiMouseButton_Right) && !edit.key.empty()) {
                edit.key.clear();
                changed = true;
            }
            ImGui::SameLine();
            if (ImGui::Checkbox(tr("Only while held"), &edit.momentary)) changed = true;
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip(tr("Momentary: the look shows while the key, MIDI note or button is held and goes back on release.\n"
                                  "The fade is used both ways; nothing is written to the project."));
        }
        if (changed) app.session().submit(doc::update_cue(edit, gesture));

        if (ImGui::Button(tr("Update from current values"))) {
            std::vector<doc::ObjectId> nodes;
            for (const doc::CueValue& v : sel->values)
                if (std::find(nodes.begin(), nodes.end(), v.node) == nodes.end()) nodes.push_back(v.node);
            doc::Cue fresh = *sel;
            fresh.values = app.capture_cue(sel->name, &nodes).values;
            app.session().submit(doc::update_cue(std::move(fresh)));
        }
        ImGui::SameLine();
        const int index = static_cast<int>(sel - d.cues.data());
        if (ImGui::ArrowButton("up", ImGuiDir_Up)) app.session().submit(doc::move_cue(sel->id, index - 1));
        ImGui::SameLine();
        if (ImGui::ArrowButton("down", ImGuiDir_Down)) app.session().submit(doc::move_cue(sel->id, index + 1));
        ImGui::SameLine();
        if (ImGui::Button(tr("Delete"))) {
            app.session().submit(doc::remove_cue(sel->id));
            selected_cue_ = {};
        }
        // Stored values grouped by node; a node can be taken out of the cue.
        if (ImGui::TreeNode(tr("values"), "Stored values (%zu)", sel->values.size())) {
            doc::ObjectId last;
            for (const doc::CueValue& v : sel->values) {
                if (v.node == last) continue;
                last = v.node;
                const doc::Node* n = d.find_node(v.node);
                const graph::NodeTypeDesc* desc = n ? app.registry().find(n->type) : nullptr;
                const std::size_t count = static_cast<std::size_t>(std::count_if(sel->values.begin(), sel->values.end(), [&](const doc::CueValue& x) { return x.node == v.node; }));
                ImGui::PushID(static_cast<int>(v.node.value & 0x7fffffff));
                if (ImGui::SmallButton(tr("x"))) {
                    doc::Cue e2 = *sel;
                    std::erase_if(e2.values, [&](const doc::CueValue& x) { return x.node == v.node; });
                    app.session().submit(doc::update_cue(std::move(e2)));
                }
                ImGui::SameLine();
                ImGui::Text(tr("%s  (%zu)"), n ? (!n->label.empty() ? n->label.c_str() : desc ? desc->name.c_str() : n->type.c_str()) : "(deleted node)", count);
                ImGui::PopID();
            }
            ImGui::TreePop();
        }
    }
    ImGui::End();
}

} // namespace vjjjj::shell
