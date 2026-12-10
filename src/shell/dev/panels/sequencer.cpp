// Glitch Sequencer panel (GLITCH_SEQUENCER.md §5). Lanes drive parameters through "seq"
// modulators and ordinary mappings; this panel only edits the document.
#include "../gui_common.hpp"

namespace vjjjj::shell {

namespace {
struct Division {
    const char* name;
    float steps_per_beat;
};
constexpr Division kDivisions[] = {{"1/4", 1.0f}, {"1/8", 2.0f}, {"1/8T", 3.0f}, {"1/16", 4.0f}, {"1/16T", 6.0f}, {"1/32", 8.0f}, {"1/64", 16.0f}};

doc::SeqCell& cell_at(doc::Sequencer& s, std::size_t lane, int step) {
    doc::SeqPattern& p = s.patterns[static_cast<std::size_t>(s.active)];
    if (p.cells.size() <= lane) p.cells.resize(lane + 1);
    auto& row = p.cells[lane];
    if (row.size() <= static_cast<std::size_t>(step)) row.resize(static_cast<std::size_t>(step) + 1);
    return row[static_cast<std::size_t>(step)];
}

const doc::SeqCell* cell_ptr(const doc::Sequencer& s, std::size_t lane, int step) {
    const doc::SeqPattern& p = s.patterns[static_cast<std::size_t>(std::clamp(s.active, 0, static_cast<int>(s.patterns.size()) - 1))];
    if (lane >= p.cells.size() || step >= static_cast<int>(p.cells[lane].size())) return nullptr;
    return &p.cells[lane][static_cast<std::size_t>(step)];
}
} // namespace

// Which parameter of an effect a lane should drive, and over which range (GLITCH_SEQUENCER.md §3).
bool Gui::seq_param_for(app::App& app, const doc::Node& n, std::string& key, float& lo, float& hi) {
    const graph::NodeTypeDesc* t = app.registry().find(n.type);
    if (!t) return false;
    auto find = [&](const char* k) -> const graph::ParamDef* {
        for (const graph::ParamDef& p : t->meta.params)
            if (p.key == k) return &p;
        return nullptr;
    };
    if (const graph::ParamDef* p = find("hit")) { // Flash: manual hits
        key = p->key;
        lo = 0.0f;
        hi = 1.0f;
        return true;
    }
    if (const graph::ParamDef* p = find("hold")) { // Stutter / Freeze
        key = p->key;
        lo = 0.0f;
        hi = 1.0f;
        return true;
    }
    for (const auto& [k, idv] : t->meta.identity) {
        if (const graph::ParamDef* p = find(k.c_str()); p && p->type == graph::ParamType::Float) {
            key = k;
            lo = idv;
            float cur = p->def[0];
            if (auto it = n.params.find(k); it != n.params.end()) cur = it->second.v[0];
            hi = std::abs(cur - idv) > 1e-6f ? cur : p->max;
            return true;
        }
    }
    for (const char* k : {"amount", "mix", "intensity"}) {
        if (const graph::ParamDef* p = find(k)) {
            key = k;
            lo = 0.0f;
            hi = p->def[0] > 0.0f ? p->def[0] : p->max;
            return true;
        }
    }
    return false;
}

void Gui::seq_assign(app::App& app, const doc::Sequencer& s, std::size_t lane, doc::ObjectId node, const std::string& key, float lo, float hi) {
    if (lane >= s.lanes.size()) return;
    const doc::SeqLane& l = s.lanes[lane];
    int slot = 0;
    for (const doc::Modulator& m : app.doc().modulators) {
        auto it = m.params.find("lane");
        if (m.type == "seq" && it != m.params.end() && it->second.s == l.id.to_hex()) ++slot;
    }
    const std::uint64_t group = doc::ObjectId::generate().value;
    std::vector<doc::CommandPtr> cmds;
    const doc::ObjectId mod = doc::ObjectId::generate();
    cmds.push_back(doc::add_modulator(mod, "seq", {{"sequencer", doc::Value::string(s.id.to_hex())}, {"lane", doc::Value::string(l.id.to_hex())},
                                                   {"slot", doc::Value::number(static_cast<float>(l.kind == 1 ? slot : 0))}}));
    cmds.push_back(doc::set_modulator_param(mod, "label", doc::Value::string((l.name.empty() ? "Lane" : l.name) + " (seq)")));
    cmds.push_back(doc::add_mapping({doc::ObjectId::generate(), mod, node, key, 0, lo, hi, doc::MapMode::Replace}));
    if (l.kind == 1 && slot + 1 > l.pool) {
        doc::Sequencer edit = s;
        edit.lanes[lane].pool = slot + 1;
        cmds.push_back(doc::update_sequencer(std::move(edit)));
    }
    for (auto& c : cmds) {
        c->merge_key = group;
        c->label = "Assign sequencer lane";
        app.session().submit(std::move(c));
    }
}

void Gui::sequencer_panel(app::App& app) {
    if (!ImGui::Begin(panel_title("Glitch Sequencer"), &show_sequencer_)) {
        ImGui::End();
        return;
    }
    const doc::Document& d = app.doc();
    // MIDI learn for a lane's live input: the next note-on assigns it.
    if (seq_learn_.active && app.midi().event_count.load(std::memory_order_acquire) != seq_learn_.start_count) {
        const std::uint32_t ev = app.midi().last_event.load();
        if (static_cast<int>(ev >> 16) == control::kMidiKindNote && seq_learn_.pattern >= 0) {
            if (const doc::Sequencer* s = d.find_sequencer(seq_learn_.sequencer); s && seq_learn_.pattern < static_cast<int>(s->patterns.size())) {
                doc::Sequencer edit = *s;
                doc::SeqPattern& p = edit.patterns[static_cast<std::size_t>(seq_learn_.pattern)];
                p.midi_channel = static_cast<int>((ev >> 8) & 0xFF);
                p.midi_note = static_cast<int>(ev & 0xFF);
                app.session().submit(doc::update_sequencer(std::move(edit)));
            }
            seq_learn_.active = false;
            seq_learn_.pattern = -1;
        } else if (static_cast<int>(ev >> 16) == control::kMidiKindNote) {
            for (const doc::Sequencer& s : d.sequencers)
                for (std::size_t i = 0; i < s.lanes.size(); ++i)
                    if (s.lanes[i].id == seq_learn_.lane) {
                        doc::Sequencer edit = s;
                        edit.lanes[i].input = 1;
                        edit.lanes[i].midi_channel = static_cast<int>((ev >> 8) & 0xFF);
                        edit.lanes[i].midi_note = static_cast<int>(ev & 0xFF);
                        app.session().submit(doc::update_sequencer(std::move(edit)));
                    }
            seq_learn_.active = false;
        } else {
            seq_learn_.start_count = app.midi().event_count.load();
        }
    }

    const doc::Sequencer* sp = d.find_sequencer(seq_selected_);
    if (!sp && !d.sequencers.empty()) sp = &d.sequencers.front();
    if (!sp) {
        if (ImGui::Button(tr("+ Sequencer"))) {
            doc::Sequencer s;
            s.id = doc::ObjectId::generate();
            s.name = "Glitch 1";
            s.patterns.push_back({"A", {}});
            for (int i = 0; i < 4; ++i) {
                doc::SeqLane l;
                l.id = doc::ObjectId::generate();
                l.name = "Lane " + std::to_string(i + 1);
                l.hold = 0.6f;
                l.release = 0.3f;
                s.lanes.push_back(l);
            }
            seq_selected_ = s.id;
            app.session().submit(doc::add_sequencer(std::move(s)));
        }
        ImGui::SameLine();
        ImGui::TextDisabled(tr("Step lanes that fire effects on the beat. Drop effects from the FX Browser onto a lane."));
        ImGui::End();
        return;
    }
    const doc::Sequencer& s = *sp;
    seq_selected_ = s.id;
    auto submit = [&](doc::Sequencer edit, bool drag = false) { app.session().submit(doc::update_sequencer(std::move(edit), drag ? gesture_ : 0)); };

    // --- header ---
    if (ImGui::Button(s.playing ? tr("Stop") : tr("Play"))) {
        doc::Sequencer e = s;
        e.playing = !e.playing;
        submit(std::move(e));
    }
    ImGui::SameLine();
    int steps = s.steps;
    ImGui::SetNextItemWidth(70);
    if (ImGui::DragInt("##steps", &steps, 0.2f, 1, 64, "%d steps")) {
        doc::Sequencer e = s;
        e.steps = steps;
        submit(std::move(e), true);
    }
    if (ImGui::IsItemActivated()) gesture_ = ++gesture_counter_;
    ImGui::SameLine();
    const char* div_name = "custom";
    for (const Division& dv : kDivisions)
        if (std::abs(dv.steps_per_beat - s.division) < 1e-4f) div_name = dv.name;
    ImGui::SetNextItemWidth(64);
    if (ImGui::BeginCombo("##div", div_name)) {
        for (const Division& dv : kDivisions)
            if (ImGui::Selectable(dv.name, std::abs(dv.steps_per_beat - s.division) < 1e-4f)) {
                doc::Sequencer e = s;
                e.division = dv.steps_per_beat;
                submit(std::move(e));
            }
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    float swing = s.swing;
    ImGui::SetNextItemWidth(60);
    if (fine_drag("##swing", &swing, 1, 0.0f, 0.75f)) {
        doc::Sequencer e = s;
        e.swing = swing;
        submit(std::move(e), true);
    }
    if (ImGui::IsItemActivated()) gesture_ = ++gesture_counter_;
    if (ImGui::IsItemHovered()) ImGui::SetTooltip(tr("swing"));
    ImGui::SameLine();
    if (ImGui::Button(tr("Reroll"))) {
        doc::Sequencer e = s;
        e.seed = static_cast<std::uint32_t>(doc::ObjectId::generate().value);
        submit(std::move(e));
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip(tr("New random seed (probability steps and pool choices; seed %u)"), s.seed);
    ImGui::SameLine();
    for (std::size_t pi = 0; pi < s.patterns.size(); ++pi) {
        ImGui::PushID(static_cast<int>(pi));
        const bool active = static_cast<int>(pi) == s.active;
        if (active) ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
        const std::string label = s.patterns[pi].name.empty() ? std::string(1, static_cast<char>('A' + pi)) : s.patterns[pi].name;
        if (ImGui::SmallButton(label.c_str())) {
            doc::Sequencer e = s;
            e.active = static_cast<int>(pi);
            submit(std::move(e));
        }
        if (active) ImGui::PopStyleColor();
        if (ImGui::IsItemHovered()) {
            if (s.patterns[pi].midi_note >= 0)
                ImGui::SetTooltip(tr("Pattern %s: MIDI note %d%s switches to it. Right-click: learn / clear"), label.c_str(), s.patterns[pi].midi_note,
                                  s.patterns[pi].midi_channel > 0 ? std::format(" (ch {})", s.patterns[pi].midi_channel).c_str() : "");
            else
                ImGui::SetTooltip(tr("Pattern %s. Right-click: learn a MIDI note that switches to it"), label.c_str());
        }
        if (ImGui::BeginPopupContextItem("pat_ctx")) {
            const bool learning = seq_learn_.active && seq_learn_.pattern == static_cast<int>(pi) && seq_learn_.sequencer == s.id;
            if (ImGui::MenuItem(learning ? tr("Waiting for a MIDI note...") : tr("Learn MIDI note (switch pattern)")))
                seq_learn_ = {true, {}, app.midi().event_count.load(), s.id, static_cast<int>(pi)};
            (void)key_learn_item(s.patterns[pi].key.empty() ? tr("Learn key (switch pattern)") : trf("Learn key (now {})", s.patterns[pi].key).c_str(),
                                 KeyLearn{KeyLearn::Pattern, s.id, {}, static_cast<int>(pi), {}, 0, 1, s.patterns[pi].name});
            if (ImGui::MenuItem(tr("Clear key"), nullptr, false, !s.patterns[pi].key.empty())) {
                doc::Sequencer e = s;
                e.patterns[pi].key.clear();
                submit(std::move(e));
            }
            if (ImGui::MenuItem(tr("Clear MIDI note"), nullptr, false, s.patterns[pi].midi_note >= 0)) {
                doc::Sequencer e = s;
                e.patterns[pi].midi_note = -1;
                e.patterns[pi].midi_channel = 0;
                submit(std::move(e));
            }
            ImGui::Separator();
            if (ImGui::MenuItem(tr("Clear pattern"))) {
                doc::Sequencer e = s;
                e.patterns[pi].cells.clear();
                submit(std::move(e));
            }
            if (ImGui::MenuItem(tr("Delete pattern"), nullptr, false, s.patterns.size() > 1)) {
                doc::Sequencer e = s;
                e.patterns.erase(e.patterns.begin() + static_cast<std::ptrdiff_t>(pi));
                e.active = std::min(e.active, static_cast<int>(e.patterns.size()) - 1);
                submit(std::move(e));
            }
            ImGui::EndPopup();
        }
        ImGui::SameLine();
        ImGui::PopID();
    }
    if (ImGui::SmallButton("+##pat") && s.patterns.size() < 16) {
        doc::Sequencer e = s;
        doc::SeqPattern copy = e.patterns[static_cast<std::size_t>(e.active)];
        copy.name = std::string(1, static_cast<char>('A' + e.patterns.size()));
        e.patterns.push_back(std::move(copy));
        e.active = static_cast<int>(e.patterns.size()) - 1;
        submit(std::move(e));
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip(tr("New pattern (copy of the current one)"));
    ImGui::SameLine();
    if (ImGui::SmallButton(tr("+ Lane")) && s.lanes.size() < 32) {
        doc::Sequencer e = s;
        doc::SeqLane l;
        l.id = doc::ObjectId::generate();
        l.name = "Lane " + std::to_string(e.lanes.size() + 1);
        l.hold = 0.6f;
        l.release = 0.3f;
        e.lanes.push_back(l);
        submit(std::move(e));
    }

    // --- grid ---
    const long long now_step = control::seq_step_at(s, app.beats());
    const int playing_step = static_cast<int>(((now_step % s.steps) + s.steps) % s.steps);
    const float cell = std::clamp((ImGui::GetContentRegionAvail().x - 200.0f) / static_cast<float>(s.steps) - 2.0f, 10.0f, 26.0f);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    for (std::size_t li = 0; li < s.lanes.size(); ++li) {
        const doc::SeqLane& l = s.lanes[li];
        ImGui::PushID(static_cast<int>(l.id.value & 0x7fffffff));
        // live meter + name (drop target for effects)
        const float v = app.modulation().lane_value(l.id);
        const ImVec2 m0 = ImGui::GetCursorScreenPos();
        dl->AddRectFilled(m0, ImVec2(m0.x + 4, m0.y + cell), theme::c().cell_empty);
        dl->AddRectFilled(ImVec2(m0.x, m0.y + cell * (1.0f - v)), ImVec2(m0.x + 4, m0.y + cell), theme::c().playing);
        ImGui::Dummy(ImVec2(6, cell));
        ImGui::SameLine();
        int targets = 0;
        std::string target_list;
        for (const doc::Modulator& m : d.modulators) {
            auto it = m.params.find("lane");
            if (m.type != "seq" || it == m.params.end() || it->second.s != l.id.to_hex()) continue;
            ++targets;
            for (const doc::Mapping& mp : d.mappings)
                if (mp.source == m.id)
                    if (const doc::Node* n = d.find_node(mp.node)) {
                        const graph::NodeTypeDesc* t = app.registry().find(n->type);
                        target_list += (n->label.empty() ? (t ? t->name : n->type) : n->label) + "." + mp.param + "\n";
                    }
        }
        const std::string name = (l.name.empty() ? "Lane" : l.name) + (targets ? " >" + std::to_string(targets) : "");
        ImGui::Button(name.c_str(), ImVec2(120, cell));
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip(tr("%s%s"), target_list.empty() ? "No targets. Drop an effect from the FX Browser here,\nor right-click a parameter in the Inspector -> Drive from sequencer lane.\n" : target_list.c_str(),
                              l.kind == 1 ? "Pool lane: each hit picks one target at random." : "");
        if (ImGui::BeginDragDropTarget()) {
            if (const ImGuiPayload* p = ImGui::AcceptDragDropPayload("VJ_FX_TYPE")) {
                const std::string type = static_cast<const char*>(p->Data);
                const doc::ObjectId node = add_effect(app, fx_target(app), 1 << 20, type);
                // the effect is not in the document yet: describe it from its defaults
                doc::Node tmp;
                tmp.id = node;
                tmp.type = type;
                std::string key;
                float lo = 0, hi = 1;
                if (node.valid() && seq_param_for(app, tmp, key, lo, hi)) {
                    if (key == "hit") app.session().submit(doc::set_param(node, "trigger", doc::Value::number(2.0f))); // Flash: manual hits
                    if (key == "hold") app.session().submit(doc::set_param(node, "mode", doc::Value::number(0.0f)));   // Stutter: freeze on hits
                    seq_assign(app, s, li, node, key, lo, hi);
                } else {
                    VJ_LOG_WARN("{} has no intensity parameter for the sequencer; map one from the Inspector", type);
                }
            }
            ImGui::EndDragDropTarget();
        }
        if (ImGui::BeginPopupContextItem("lane_ctx")) {
            doc::Sequencer e = s;
            doc::SeqLane& el = e.lanes[li];
            bool changed = false;
            ImGui::SetNextItemWidth(140);
            if (ImGui::InputText(tr("Name"), &el.name, ImGuiInputTextFlags_EnterReturnsTrue)) changed = true;
            const char* kinds[] = {"Gate", "Pool (random target)", "Trigger"};
            ImGui::SetNextItemWidth(140);
            if (ImGui::Combo(tr("Kind"), &el.kind, kinds, 3)) changed = true;
            ImGui::SetNextItemWidth(140);
            float env[3] = {el.attack, el.hold, el.release};
            if (ImGui::DragFloat3("A / H / R (steps)", env, 0.02f, 0.0f, 16.0f, "%.2f")) {
                el.attack = env[0];
                el.hold = env[1];
                el.release = env[2];
                changed = true;
            }
            const char* inputs[] = {tr("No live input"), tr("MIDI note"), tr("Audio onset"), tr("Computer key")};
            ImGui::SetNextItemWidth(140);
            if (ImGui::Combo(tr("Live hits"), &el.input, inputs, 4)) changed = true;
            (void)key_learn_item(l.input == 3 && !l.key.empty() ? trf("Learn key (now {})", l.key).c_str() : tr("Learn key"),
                                 KeyLearn{KeyLearn::Lane, s.id, l.id, -1, {}, 0, 1, l.name});
            if (ImGui::MenuItem(seq_learn_.active && seq_learn_.lane == l.id ? tr("Waiting for a MIDI note...") : tr("Learn MIDI note")))
                seq_learn_ = {true, l.id, app.midi().event_count.load(), {}, -1};
            ImGui::Separator();
            if (ImGui::MenuItem(tr("Every step"))) {
                for (int k = 0; k < e.steps; ++k) cell_at(e, li, k).on = true;
                changed = true;
            }
            if (ImGui::MenuItem(tr("Every 4th step"))) {
                for (int k = 0; k < e.steps; ++k) cell_at(e, li, k).on = k % 4 == 0;
                changed = true;
            }
            if (ImGui::MenuItem(tr("Random (50%)"))) {
                std::uint64_t r = doc::ObjectId::generate().value;
                for (int k = 0; k < e.steps; ++k) {
                    r ^= r << 13; r ^= r >> 7; r ^= r << 17;
                    cell_at(e, li, k).on = (r & 1) != 0;
                }
                changed = true;
            }
            if (ImGui::MenuItem(tr("Clear lane"))) {
                if (li < e.patterns[static_cast<std::size_t>(e.active)].cells.size()) e.patterns[static_cast<std::size_t>(e.active)].cells[li].clear();
                changed = true;
            }
            if (ImGui::MenuItem(tr("Remove targets"), nullptr, false, targets > 0)) {
                const std::uint64_t group = doc::ObjectId::generate().value;
                for (const doc::Modulator& m : d.modulators) {
                    auto it = m.params.find("lane");
                    if (m.type != "seq" || it == m.params.end() || it->second.s != l.id.to_hex()) continue;
                    auto c = doc::remove_modulator(m.id);
                    c->merge_key = group;
                    app.session().submit(std::move(c));
                }
            }
            if (ImGui::MenuItem(tr("Delete lane"))) {
                e.lanes.erase(e.lanes.begin() + static_cast<std::ptrdiff_t>(li));
                for (doc::SeqPattern& p : e.patterns)
                    if (li < p.cells.size()) p.cells.erase(p.cells.begin() + static_cast<std::ptrdiff_t>(li));
                changed = true;
            }
            if (changed) submit(std::move(e));
            ImGui::EndPopup();
        }
        // cells
        for (int k = 0; k < s.steps; ++k) {
            ImGui::SameLine(0, k % 4 == 0 ? 6.0f : 2.0f);
            ImGui::PushID(k);
            const doc::SeqCell* c = cell_ptr(s, li, k);
            const bool on = c && c->on;
            const ImVec2 p0 = ImGui::GetCursorScreenPos();
            ImGui::InvisibleButton("c", ImVec2(cell, cell));
            const ImVec2 p1(p0.x + cell, p0.y + cell);
            ImU32 bg = k % 4 == 0 ? theme::c().cell_border : theme::c().cell_empty;
            dl->AddRectFilled(p0, p1, bg, 2.0f);
            if (on) {
                const float a = 0.35f + 0.65f * c->probability;
                dl->AddRectFilled(p0, ImVec2(p1.x, p0.y + cell * (1.0f - 0.7f * (1.0f - c->velocity))), theme::with_alpha(theme::c().accent_text, a), 2.0f);
                for (int r = 1; r < c->ratchet; ++r) {
                    const float x = p0.x + cell * static_cast<float>(r) / static_cast<float>(c->ratchet);
                    dl->AddLine(ImVec2(x, p0.y + 2), ImVec2(x, p1.y - 2), theme::c().shade, 1.5f);
                }
            }
            if (k == playing_step && s.playing) dl->AddRect(p0, p1, theme::c().playhead, 2.0f, 0, 2.0f);
            if (ImGui::IsItemClicked(ImGuiMouseButton_Left)) {
                doc::Sequencer e = s;
                doc::SeqCell& ec = cell_at(e, li, k);
                if (ImGui::GetIO().KeyAlt && ec.on) ec.ratchet = ec.ratchet % 4 + 1;
                else ec.on = !ec.on;
                submit(std::move(e));
            }
            if (ImGui::BeginPopupContextItem("cell_ctx")) {
                doc::Sequencer e = s;
                doc::SeqCell& ec = cell_at(e, li, k);
                bool changed = false;
                ImGui::SetNextItemWidth(140);
                changed |= ImGui::Checkbox(tr("On"), &ec.on);
                ImGui::SetNextItemWidth(140);
                changed |= ImGui::SliderFloat(tr("Probability"), &ec.probability, 0.0f, 1.0f, "%.2f");
                ImGui::SetNextItemWidth(140);
                changed |= ImGui::SliderFloat(tr("Velocity"), &ec.velocity, 0.0f, 1.0f, "%.2f");
                ImGui::SetNextItemWidth(140);
                changed |= ImGui::SliderInt(tr("Ratchet"), &ec.ratchet, 1, 4);
                if (changed) submit(std::move(e));
                ImGui::EndPopup();
            }
            ImGui::PopID();
        }
        ImGui::PopID();
    }
    ImGui::TextDisabled(tr("click: step on/off   alt+click: ratchet   right-click a step: probability / velocity   right-click a lane: kind, envelope, live input"));
    ImGui::End();
}

} // namespace vjjjj::shell
