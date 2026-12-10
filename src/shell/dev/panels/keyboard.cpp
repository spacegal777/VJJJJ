// Keyboard and Sections panels, perform mode and key learning (ADR-044). The computer keyboard is a
// controller: keys drive "key" modulators (mapped to parameters like any modulator), launch cues
// (momentary cues while held), load media bin slots, hit sequencer lanes, switch patterns and move
// through the sections of a show. The shell only reports which keys are down; the engine reacts.
#include "../gui_common.hpp"

#include "vjjjj/control/keys.hpp"
#include "vjjjj/control/sections.hpp"
#include "vjjjj/engine/graph_runtime.hpp"

#include <cmath>

namespace vjjjj::shell {

namespace {

using control::BindingKind;
using control::kKeyCount;

ImGuiKey imgui_key(int i) {
    static const ImGuiKey kTable[kKeyCount] = {
        ImGuiKey_A, ImGuiKey_B, ImGuiKey_C, ImGuiKey_D, ImGuiKey_E, ImGuiKey_F, ImGuiKey_G, ImGuiKey_H, ImGuiKey_I, ImGuiKey_J, ImGuiKey_K,
        ImGuiKey_L, ImGuiKey_M, ImGuiKey_N, ImGuiKey_O, ImGuiKey_P, ImGuiKey_Q, ImGuiKey_R, ImGuiKey_S, ImGuiKey_T, ImGuiKey_U, ImGuiKey_V,
        ImGuiKey_W, ImGuiKey_X, ImGuiKey_Y, ImGuiKey_Z,
        ImGuiKey_0, ImGuiKey_1, ImGuiKey_2, ImGuiKey_3, ImGuiKey_4, ImGuiKey_5, ImGuiKey_6, ImGuiKey_7, ImGuiKey_8, ImGuiKey_9,
        ImGuiKey_Space, ImGuiKey_Enter, ImGuiKey_Backspace, ImGuiKey_Delete, ImGuiKey_Insert, ImGuiKey_Home, ImGuiKey_End,
        ImGuiKey_PageUp, ImGuiKey_PageDown, ImGuiKey_LeftArrow, ImGuiKey_RightArrow, ImGuiKey_UpArrow, ImGuiKey_DownArrow,
        ImGuiKey_Minus, ImGuiKey_Equal, ImGuiKey_LeftBracket, ImGuiKey_RightBracket, ImGuiKey_Backslash, ImGuiKey_Semicolon,
        ImGuiKey_Apostrophe, ImGuiKey_Comma, ImGuiKey_Period, ImGuiKey_Slash, ImGuiKey_GraveAccent,
        ImGuiKey_Keypad0, ImGuiKey_Keypad1, ImGuiKey_Keypad2, ImGuiKey_Keypad3, ImGuiKey_Keypad4, ImGuiKey_Keypad5, ImGuiKey_Keypad6,
        ImGuiKey_Keypad7, ImGuiKey_Keypad8, ImGuiKey_Keypad9,
        ImGuiKey_KeypadDecimal, ImGuiKey_KeypadDivide, ImGuiKey_KeypadMultiply, ImGuiKey_KeypadSubtract, ImGuiKey_KeypadAdd,
        ImGuiKey_KeypadEnter,
    };
    return i >= 0 && i < kKeyCount ? kTable[i] : ImGuiKey_None;
}

// Keys the node editor uses while it has focus (outside perform mode they stay with the graph).
bool graph_key(int i) {
    const std::string_view n = control::key_name(i);
    return (n.size() == 1 && n[0] >= 'A' && n[0] <= 'Z') || n == "Delete" || n == "Backspace" || n == "Home" || n == "End";
}

// On-screen keyboard: a 15-unit main block, a navigation cluster and the number pad.
struct Cap {
    const char* name; // bindable key name, nullptr = a key the GUI keeps (drawn dimmed)
    const char* label;
    float x, y, w, h;
};
constexpr Cap kCaps[] = {
    {nullptr, "Esc", 0, 0, 1, 1}, {"`", "`", 1, 0, 1, 1}, {"1", "1", 2, 0, 1, 1}, {"2", "2", 3, 0, 1, 1}, {"3", "3", 4, 0, 1, 1},
    {"4", "4", 5, 0, 1, 1}, {"5", "5", 6, 0, 1, 1}, {"6", "6", 7, 0, 1, 1}, {"7", "7", 8, 0, 1, 1}, {"8", "8", 9, 0, 1, 1},
    {"9", "9", 10, 0, 1, 1}, {"0", "0", 11, 0, 1, 1}, {"-", "-", 12, 0, 1, 1}, {"=", "=", 13, 0, 1, 1}, {"Backspace", "BS", 14, 0, 1.5f, 1},
    {nullptr, "Tab", 0, 1, 1.5f, 1}, {"Q", "Q", 1.5f, 1, 1, 1}, {"W", "W", 2.5f, 1, 1, 1}, {"E", "E", 3.5f, 1, 1, 1}, {"R", "R", 4.5f, 1, 1, 1},
    {"T", "T", 5.5f, 1, 1, 1}, {"Y", "Y", 6.5f, 1, 1, 1}, {"U", "U", 7.5f, 1, 1, 1}, {"I", "I", 8.5f, 1, 1, 1}, {"O", "O", 9.5f, 1, 1, 1},
    {"P", "P", 10.5f, 1, 1, 1}, {"[", "[", 11.5f, 1, 1, 1}, {"]", "]", 12.5f, 1, 1, 1}, {"\\", "\\", 13.5f, 1, 1, 1}, {"Enter", "Enter", 14.5f, 1, 1, 2},
    {nullptr, "Caps", 0, 2, 1.75f, 1}, {"A", "A", 1.75f, 2, 1, 1}, {"S", "S", 2.75f, 2, 1, 1}, {"D", "D", 3.75f, 2, 1, 1}, {"F", "F", 4.75f, 2, 1, 1},
    {"G", "G", 5.75f, 2, 1, 1}, {"H", "H", 6.75f, 2, 1, 1}, {"J", "J", 7.75f, 2, 1, 1}, {"K", "K", 8.75f, 2, 1, 1}, {"L", "L", 9.75f, 2, 1, 1},
    {";", ";", 10.75f, 2, 1, 1}, {"'", "'", 11.75f, 2, 1, 1},
    {nullptr, "Shift", 0, 3, 2.25f, 1}, {"Z", "Z", 2.25f, 3, 1, 1}, {"X", "X", 3.25f, 3, 1, 1}, {"C", "C", 4.25f, 3, 1, 1}, {"V", "V", 5.25f, 3, 1, 1},
    {"B", "B", 6.25f, 3, 1, 1}, {"N", "N", 7.25f, 3, 1, 1}, {"M", "M", 8.25f, 3, 1, 1}, {",", ",", 9.25f, 3, 1, 1}, {".", ".", 10.25f, 3, 1, 1},
    {"/", "/", 11.25f, 3, 1, 1}, {nullptr, "Shift", 12.25f, 3, 2.25f, 1},
    {nullptr, "Ctrl", 0, 4, 1.5f, 1}, {nullptr, "Alt", 1.5f, 4, 1.5f, 1}, {"Space", "Space", 3, 4, 8, 1}, {nullptr, "Alt", 11, 4, 1.5f, 1},
    {nullptr, "Ctrl", 13, 4, 1.5f, 1},
    {"Insert", "Ins", 16, 0, 1, 1}, {"Home", "Home", 17, 0, 1, 1}, {"PageUp", "PgUp", 18, 0, 1, 1},
    {"Delete", "Del", 16, 1, 1, 1}, {"End", "End", 17, 1, 1, 1}, {"PageDown", "PgDn", 18, 1, 1, 1},
    {"Up", "Up", 17, 3, 1, 1}, {"Left", "Left", 16, 4, 1, 1}, {"Down", "Down", 17, 4, 1, 1}, {"Right", "Right", 18, 4, 1, 1},
    {"Num/", "/", 20.5f, 0, 1, 1}, {"Num*", "*", 21.5f, 0, 1, 1}, {"Num-", "-", 22.5f, 0, 1, 1},
    {"Num7", "7", 19.5f, 1, 1, 1}, {"Num8", "8", 20.5f, 1, 1, 1}, {"Num9", "9", 21.5f, 1, 1, 1}, {"Num+", "+", 22.5f, 1, 1, 2},
    {"Num4", "4", 19.5f, 2, 1, 1}, {"Num5", "5", 20.5f, 2, 1, 1}, {"Num6", "6", 21.5f, 2, 1, 1},
    {"Num1", "1", 19.5f, 3, 1, 1}, {"Num2", "2", 20.5f, 3, 1, 1}, {"Num3", "3", 21.5f, 3, 1, 1}, {"NumEnter", "Ent", 22.5f, 3, 1, 2},
    {"Num0", "0", 19.5f, 4, 2, 1}, {"Num.", ".", 21.5f, 4, 1, 1},
};
constexpr float kUnitsWide = 23.5f;

ImU32 kind_color(BindingKind k) {
    const theme::Palette& p = theme::c();
    switch (k) {
    case BindingKind::Param: return p.kb_param;
    case BindingKind::Cue: return p.kb_cue;
    case BindingKind::Slot: return p.kb_clip;
    case BindingKind::Lane:
    case BindingKind::Pattern: return p.kb_seq;
    default: return p.kb_section;
    }
}

const char* kind_name(BindingKind k) {
    switch (k) {
    case BindingKind::Param: return tr("Parameter");
    case BindingKind::Cue: return tr("Cue");
    case BindingKind::Slot: return tr("Clip");
    case BindingKind::Lane: return tr("Sequencer lane");
    case BindingKind::Pattern: return tr("Sequencer pattern");
    case BindingKind::Section: return tr("Section");
    case BindingKind::SectionNext: return tr("Next section");
    case BindingKind::SectionPrev: return tr("Previous section");
    }
    return "";
}

std::string key_label(const std::string& name) { return name.empty() ? std::string("-") : name; }

struct GridOption {
    const char* name;
    double beats;
};
const GridOption kLaunch[] = {{"Now", 0.0}, {"Next beat", 1.0}, {"Next bar", 4.0}, {"2 bars", 8.0}, {"4 bars", 16.0}, {"8 bars", 32.0}};
const GridOption kFade[] = {{"Cue's own", -1.0}, {"Cut", 0.0}, {"1 beat", 1.0}, {"1 bar", 4.0}, {"2 bars", 8.0},
                            {"4 bars", 16.0}, {"8 bars", 32.0}, {"16 bars", 64.0}};

template <std::size_t N>
const char* grid_name(const GridOption (&opts)[N], double beats) {
    for (const GridOption& o : opts)
        if (std::abs(o.beats - beats) < 1e-6) return tr(o.name);
    return beats < 0.0 ? tr("Cue's own") : "?";
}

template <std::size_t N>
bool grid_combo(const char* id, const GridOption (&opts)[N], double& beats) {
    bool changed = false;
    if (ImGui::BeginCombo(id, grid_name(opts, beats))) {
        for (const GridOption& o : opts) {
            if (ImGui::Selectable(tr(o.name), std::abs(o.beats - beats) < 1e-6)) {
                beats = o.beats;
                changed = true;
            }
        }
        ImGui::EndCombo();
    }
    return changed;
}

// What a binding does, for people: effects by their library name, parameters with their key.
std::string binding_text(app::App& app, const control::KeyBinding& kb) {
    if (kb.kind != BindingKind::Param) return kb.label;
    const doc::Document& d = app.doc();
    int count = 0;
    std::string text;
    for (const doc::Mapping& mp : d.mappings) {
        if (mp.source != kb.id || count++ > 0) continue;
        const doc::Node* n = d.find_node(mp.node);
        const graph::NodeTypeDesc* t = n ? app.registry().find(n->type) : nullptr;
        text = n && !n->label.empty() ? n->label : t ? t->name : kb.label;
        if (mp.param != engine::kEffectOnKey) text += " " + mp.param;
    }
    if (count == 0) return kb.label;
    if (count > 1) text += std::format(" +{}", count - 1);
    return text;
}

// Kind label: a key modulator that switches an effect on is shown as an effect.
const char* kind_text(app::App& app, const control::KeyBinding& kb) {
    if (kb.kind == BindingKind::Param)
        for (const doc::Mapping& mp : app.doc().mappings)
            if (mp.source == kb.id) return mp.param == engine::kEffectOnKey ? tr("Effect") : tr("Parameter");
    return kind_name(kb.kind);
}

} // namespace

// --- key learning -------------------------------------------------------------------------------

bool Gui::key_learn_item(const char* label, KeyLearn l) {
    const bool waiting = key_learn_.target == l.target && key_learn_.id == l.id && key_learn_.sub == l.sub && key_learn_.index == l.index &&
                         key_learn_.param == l.param && key_learn_.mode == l.mode && key_learn_.fx_type == l.fx_type;
    if (ImGui::MenuItem(waiting ? tr("Press a key... (Esc cancels)") : label)) {
        if (waiting) key_learn_ = {};
        else key_learn_ = std::move(l);
        return true;
    }
    return false;
}

void Gui::assign_key(app::App& app, int key) {
    const std::string name(control::key_name(key));
    const doc::Document& d = app.doc();
    const KeyLearn l = std::move(key_learn_);
    key_learn_ = {};
    kb_selected_ = key;
    switch (l.target) {
    case KeyLearn::Param:
    case KeyLearn::Effect: {
        const doc::ObjectId mod = doc::ObjectId::generate();
        app.session().submit(doc::add_modulator(mod, "key", {{"key", doc::Value::string(name)}, {"mode", doc::Value::number(static_cast<float>(l.mode))},
                                                              {"attack", doc::Value::number(0)}, {"release", doc::Value::number(0)}}));
        app.session().submit(doc::set_modulator_param(mod, "label", doc::Value::string("Key " + name)));
        const std::string param = l.target == KeyLearn::Effect ? std::string(engine::kEffectOnKey) : l.param;
        const float lo = l.target == KeyLearn::Effect ? 0.0f : l.min, hi = l.target == KeyLearn::Effect ? 1.0f : l.max;
        app.session().submit(doc::add_mapping({doc::ObjectId::generate(), mod, l.id, param, 0, lo, hi, doc::MapMode::Replace}));
        break;
    }
    case KeyLearn::NewEffect: {
        // The effect, its key modulator and the mapping arrive in one undo step.
        const graph::NodeTypeDesc* t = app.registry().find(l.fx_type);
        if (!t) break;
        doc::Fragment f;
        doc::Node n;
        n.id = doc::ObjectId::generate();
        n.type = l.fx_type;
        for (const graph::ParamDef& p : t->meta.params) n.params[p.key] = p.default_value();
        doc::Modulator m;
        m.id = doc::ObjectId::generate();
        m.type = "key";
        m.label = "Key " + name;
        m.params = {{"key", doc::Value::string(name)}, {"mode", doc::Value::number(static_cast<float>(l.mode))},
                    {"attack", doc::Value::number(0)}, {"release", doc::Value::number(0)}};
        f.mappings.push_back({doc::ObjectId::generate(), m.id, n.id, engine::kEffectOnKey, 0, 0.0f, 1.0f, doc::MapMode::Replace});
        f.modulators.push_back(std::move(m));
        f.nodes.push_back(std::move(n));
        (void)insert_into_chain(app, l.id, 1 << 20, std::move(f), std::format("Add {} on key {}", t->name, name));
        break;
    }
    case KeyLearn::Cue:
        if (const doc::Cue* c = d.find_cue(l.id)) {
            doc::Cue e = *c;
            e.key = name;
            app.session().submit(doc::update_cue(std::move(e)));
        }
        break;
    case KeyLearn::Slot:
        if (const doc::MediaBin* b = d.find_bin(l.id); b && l.index >= 0 && l.index < static_cast<int>(b->slots.size())) {
            doc::MediaBin e = *b;
            e.slots[static_cast<std::size_t>(l.index)].key = name;
            app.session().submit(doc::update_bin(std::move(e)));
        }
        break;
    case KeyLearn::Lane:
        if (const doc::Sequencer* s = d.find_sequencer(l.id)) {
            doc::Sequencer e = *s;
            for (doc::SeqLane& lane : e.lanes)
                if (lane.id == l.sub) {
                    lane.input = 3;
                    lane.key = name;
                }
            app.session().submit(doc::update_sequencer(std::move(e)));
        }
        break;
    case KeyLearn::Pattern:
        if (const doc::Sequencer* s = d.find_sequencer(l.id); s && l.index >= 0 && l.index < static_cast<int>(s->patterns.size())) {
            doc::Sequencer e = *s;
            e.patterns[static_cast<std::size_t>(l.index)].key = name;
            app.session().submit(doc::update_sequencer(std::move(e)));
        }
        break;
    case KeyLearn::Section:
    case KeyLearn::Next:
    case KeyLearn::Prev: {
        doc::Sections e = d.sections;
        if (l.target == KeyLearn::Next) e.next_key = name;
        else if (l.target == KeyLearn::Prev) e.prev_key = name;
        else
            for (doc::Section& x : e.list)
                if (x.id == l.id) x.key = name;
        app.session().submit(doc::set_sections(std::move(e)));
        break;
    }
    case KeyLearn::None: break;
    }
}

void Gui::unbind_key(app::App& app, const control::KeyBinding& b) {
    const doc::Document& d = app.doc();
    switch (b.kind) {
    case BindingKind::Param: app.session().submit(doc::remove_modulator(b.id)); break;
    case BindingKind::Cue:
        if (const doc::Cue* c = d.find_cue(b.id); c && !b.by_default) {
            doc::Cue e = *c;
            e.key.clear();
            app.session().submit(doc::update_cue(std::move(e)));
        }
        break;
    case BindingKind::Slot:
        if (const doc::MediaBin* bin = d.find_bin(b.id); bin && b.index >= 0 && b.index < static_cast<int>(bin->slots.size())) {
            doc::MediaBin e = *bin;
            e.slots[static_cast<std::size_t>(b.index)].key.clear();
            app.session().submit(doc::update_bin(std::move(e)));
        }
        break;
    case BindingKind::Lane:
    case BindingKind::Pattern:
        if (const doc::Sequencer* s = d.find_sequencer(b.id)) {
            doc::Sequencer e = *s;
            if (b.kind == BindingKind::Lane) {
                for (doc::SeqLane& l : e.lanes)
                    if (l.id == b.sub) {
                        l.input = 0;
                        l.key.clear();
                    }
            } else if (b.index >= 0 && b.index < static_cast<int>(e.patterns.size())) {
                e.patterns[static_cast<std::size_t>(b.index)].key.clear();
            }
            app.session().submit(doc::update_sequencer(std::move(e)));
        }
        break;
    case BindingKind::Section:
    case BindingKind::SectionNext:
    case BindingKind::SectionPrev: {
        doc::Sections e = d.sections;
        if (b.kind == BindingKind::SectionNext) e.next_key.clear();
        else if (b.kind == BindingKind::SectionPrev) e.prev_key.clear();
        else
            for (doc::Section& x : e.list)
                if (x.id == b.id) x.key.clear();
        app.session().submit(doc::set_sections(std::move(e)));
        break;
    }
    }
}

void Gui::effect_key_items(const doc::ObjectId& node, const std::string& name) {
    (void)key_learn_item(tr("Key: on while held"), KeyLearn{KeyLearn::Effect, node, {}, -1, {}, 0, 1, name, 0, {}});
    (void)key_learn_item(tr("Key: on / off (toggle)"), KeyLearn{KeyLearn::Effect, node, {}, -1, {}, 0, 1, name, 1, {}});
}

void Gui::new_effect_key_items(doc::ObjectId host, const std::string& type, const std::string& name) {
    (void)key_learn_item(tr("Add on a key: on while held"), KeyLearn{KeyLearn::NewEffect, host, {}, -1, {}, 0, 1, name, 0, type});
    (void)key_learn_item(tr("Add on a key: on / off (toggle)"), KeyLearn{KeyLearn::NewEffect, host, {}, -1, {}, 0, 1, name, 1, type});
}

// Every frame, after the panels: hands the held keys to the engine (read on the next frame) and
// finishes a key learn. Outside perform mode, panels with their own single-key shortcuts keep them.
void Gui::update_keys(app::App& app) {
    ImGuiIO& io = ImGui::GetIO();
    if (perform_) io.ConfigFlags &= ~ImGuiConfigFlags_NavEnableKeyboard; // Space / arrows must not press buttons
    else io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    control::collect_key_bindings(app.doc(), key_bindings_);

    control::KeyState keys{};
    if (key_learn_.target != KeyLearn::None) {
        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
            key_learn_ = {};
        } else if (!io.WantTextInput) {
            for (int k = 0; k < kKeyCount; ++k) {
                if (ImGui::IsKeyPressed(imgui_key(k), false)) {
                    assign_key(app, k);
                    break;
                }
            }
        }
        app.keys = keys; // nothing fires while learning
        return;
    }
    const bool panel_keys = gui_visible_ && !perform_ && (game_focused_ || bin_focused_);
    if (io.WantTextInput || io.KeyCtrl || io.KeyAlt || panel_keys) {
        app.keys = keys;
        return;
    }
    const bool graph = gui_visible_ && !perform_ && graph_focused_;
    for (int k = 0; k < kKeyCount; ++k) {
        if (graph && graph_key(k)) continue;
        keys.down[static_cast<std::size_t>(k)] = ImGui::IsKeyDown(imgui_key(k));
    }
    app.keys = keys;
}

// Perform mode switch for the menu bar: lit while on.
void Gui::perform_badge() {
    ImGui::PushStyleColor(ImGuiCol_Text, perform_ ? ImGui::ColorConvertU32ToFloat4(theme::c().kb_perform) : theme::c().muted_text);
    if (ImGui::MenuItem(perform_ ? tr("PERFORM") : tr("perform"))) perform_ = !perform_;
    ImGui::PopStyleColor();
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip(tr("Perform mode (Ctrl+P): every learned key plays the show, whichever panel has focus.\n"
                          "Tab, F1-F12, Esc and Ctrl / Alt shortcuts keep working."));
}

// --- Keyboard panel -----------------------------------------------------------------------------

void Gui::keyboard_panel(app::App& app) {
    if (!ImGui::Begin(panel_title("Keyboard"), &show_keyboard_)) {
        ImGui::End();
        return;
    }
    const theme::Palette& pal = theme::c();
    {
        const ImVec4 on = ImGui::ColorConvertU32ToFloat4(pal.kb_perform);
        const bool lit = perform_; // the click below may change perform_
        if (lit) {
            ImGui::PushStyleColor(ImGuiCol_Button, on);
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, on);
            ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(pal.badge_text));
        }
        if (ImGui::Button(perform_ ? tr("PERFORM ON") : tr("Perform mode"), ImVec2(150, 0))) perform_ = !perform_;
        if (lit) ImGui::PopStyleColor(3);
        ImGui::SameLine();
        ImGui::TextDisabled(perform_ ? tr("The keyboard plays the show. Ctrl+P to leave.")
                                     : tr("Ctrl+P: the keyboard plays the show whichever panel has focus."));
    }
    if (key_learn_.target != KeyLearn::None) {
        ImGui::TextColored(pal.warning_text, tr("Press a key for %s (or click one below). Esc cancels."), key_learn_.what.c_str());
    }

    // Legend
    const std::pair<ImU32, const char*> legend[] = {{pal.kb_param, tr("Effect / parameter")}, {pal.kb_cue, tr("Cue")}, {pal.kb_clip, tr("Clip")},
                                                    {pal.kb_seq, tr("Sequencer")}, {pal.kb_section, tr("Section")}};
    for (const auto& [col, name] : legend) {
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float s = ImGui::GetTextLineHeight();
        ImGui::GetWindowDrawList()->AddRectFilled(p, ImVec2(p.x + s, p.y + s), col, 3.0f);
        ImGui::Dummy(ImVec2(s, s));
        ImGui::SameLine();
        ImGui::TextUnformatted(name);
        ImGui::SameLine(0, 14);
    }
    ImGui::NewLine();

    // Keys
    const float avail = ImGui::GetContentRegionAvail().x;
    const float unit = std::clamp(avail / kUnitsWide, 10.0f, 64.0f);
    const float gap = std::max(2.0f, unit * 0.06f);
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImFont* font = ImGui::GetFont();
    const float big = ImGui::GetFontSize();
    const float small_px = std::max(9.0f, big * 0.72f);
    const float cap_px = std::min(big * 0.9f, unit * 0.55f);
    const bool roomy = unit >= 30.0f; // room for the binding name under the key name
    for (const Cap& cap : kCaps) {
        const ImVec2 a(origin.x + cap.x * unit + gap * 0.5f, origin.y + cap.y * unit + gap * 0.5f);
        const ImVec2 b(a.x + cap.w * unit - gap, a.y + cap.h * unit - gap);
        if (!cap.name) {
            dl->AddRect(a, b, pal.kb_key, 4.0f);
            dl->AddText(font, cap_px, ImVec2(a.x + 3, a.y + 2), pal.kb_text_dim, cap.label);
            continue;
        }
        const int k = control::key_index(cap.name);
        int count = 0;
        const control::KeyBinding* first = nullptr;
        for (const control::KeyBinding& kb : key_bindings_) {
            if (kb.key != k) continue;
            if (!first) first = &kb;
            ++count;
        }
        const bool down = app.keys.held(k) || (ImGui::IsKeyDown(imgui_key(k)) && key_learn_.target != KeyLearn::None);
        ImU32 fill = first ? kind_color(first->kind) : pal.kb_key;
        if (first && first->by_default) fill = (fill & 0x00FFFFFF) | (0x80u << 24);
        dl->AddRectFilled(a, b, fill, 4.0f);
        if (down) dl->AddRectFilled(a, b, pal.kb_key_down, 4.0f);
        if (kb_selected_ == k) dl->AddRect(a, b, pal.kb_text, 4.0f, 0, 2.0f);
        const ImVec4 cap_clip(a.x, a.y, b.x, b.y);
        dl->AddText(font, cap_px, ImVec2(a.x + 3, a.y + 2), first ? pal.kb_text : pal.kb_text_dim, cap.label, nullptr, 0.0f, &cap_clip);
        if (first && roomy) {
            const ImVec4 clip(a.x + 2, a.y, b.x - 2, b.y);
            std::string text = binding_text(app, *first);
            if (count > 1) text = std::format("{} +{}", text, count - 1);
            dl->AddText(font, small_px, ImVec2(a.x + 4, b.y - small_px - 3), pal.kb_text, text.c_str(), nullptr, 0.0f, &clip);
        }
        ImGui::SetCursorScreenPos(a);
        ImGui::PushID(k);
        if (ImGui::InvisibleButton("key", ImVec2(b.x - a.x, b.y - a.y))) {
            if (key_learn_.target != KeyLearn::None) assign_key(app, k);
            else kb_selected_ = k;
        }
        if (ImGui::IsItemHovered()) {
            ImGui::BeginTooltip();
            ImGui::TextUnformatted(cap.name);
            for (const control::KeyBinding& kb : key_bindings_)
                if (kb.key == k) ImGui::Text(tr("%s: %s"), kind_text(app, kb), binding_text(app, kb).c_str());
            if (!first) ImGui::TextDisabled(tr("Not assigned"));
            ImGui::EndTooltip();
        }
        ImGui::PopID();
    }
    ImGui::SetCursorScreenPos(ImVec2(origin.x, origin.y + unit * 5.0f + 6.0f));

    // Selected key
    if (kb_selected_ >= 0) {
        ImGui::SeparatorText(std::string(control::key_name(kb_selected_)).c_str());
        bool any = false;
        for (std::size_t i = 0; i < key_bindings_.size(); ++i) {
            const control::KeyBinding& kb = key_bindings_[i];
            if (kb.key != kb_selected_) continue;
            any = true;
            ImGui::PushID(static_cast<int>(i));
            const ImVec2 p = ImGui::GetCursorScreenPos();
            const float s = ImGui::GetTextLineHeight();
            dl->AddRectFilled(ImVec2(p.x, p.y + 2), ImVec2(p.x + s - 4, p.y + s - 2), kind_color(kb.kind), 2.0f);
            ImGui::Dummy(ImVec2(s, s));
            ImGui::SameLine();
            ImGui::Text(tr("%s: %s"), kind_text(app, kb), binding_text(app, kb).c_str());
            if (kb.kind == BindingKind::Param) {
                if (const doc::Modulator* m = app.doc().find_modulator(kb.id)) {
                    ImGui::SameLine();
                    int mode = 0;
                    if (auto it = m->params.find("mode"); it != m->params.end()) mode = static_cast<int>(it->second.v[0]);
                    const char* modes[] = {tr("Hold"), tr("Toggle"), tr("One-shot")};
                    ImGui::SetNextItemWidth(110);
                    if (ImGui::Combo("##mode", &mode, modes, 3)) app.session().submit(doc::set_modulator_param(kb.id, "mode", doc::Value::number(static_cast<float>(mode))));
                    for (const char* env : {"attack", "release"}) {
                        float v = 0.0f;
                        if (auto it = m->params.find(env); it != m->params.end()) v = it->second.v[0];
                        ImGui::SameLine();
                        ImGui::SetNextItemWidth(90);
                        ImGui::PushID(env);
                        if (ImGui::DragFloat(std::string(env) == "attack" ? tr("in (s)") : tr("out (s)"), &v, 0.01f, 0.0f, 8.0f, "%.2f")) {
                            app.session().submit(doc::set_modulator_param(kb.id, env, doc::Value::number(v), gesture_));
                        }
                        if (ImGui::IsItemActivated()) gesture_ = ++gesture_counter_;
                        ImGui::PopID();
                    }
                }
            }
            if (kb.kind == BindingKind::Cue) {
                if (const doc::Cue* c = app.doc().find_cue(kb.id)) {
                    ImGui::SameLine();
                    bool hold = c->momentary;
                    if (ImGui::Checkbox(tr("Only while held"), &hold)) {
                        doc::Cue e = *c;
                        e.momentary = hold;
                        app.session().submit(doc::update_cue(std::move(e)));
                    }
                }
            }
            ImGui::SameLine();
            if (kb.by_default) {
                ImGui::TextDisabled(tr("(default number key)"));
            } else if (ImGui::SmallButton(tr("Remove"))) {
                unbind_key(app, kb);
            }
            ImGui::PopID();
        }
        if (!any) ImGui::TextDisabled(tr("Not assigned"));
    }
    ImGui::Spacing();
    ImGui::TextWrapped(tr("To put an effect on a key: right-click it in the FX Browser (adds it, off until the key is pressed) or in the FX Chain. "
                          "Parameters, clip slots, sequencer lanes and patterns: right-click > Learn key. Cues and sections: their Key buttons. "
                          "One key may do several things."));
    ImGui::End();
}

// --- Sections panel -----------------------------------------------------------------------------

void Gui::add_section(app::App& app, const char* name, double launch, double fade, int bars) {
    const doc::Document& d = app.doc();
    doc::Cue cue = app.capture_cue(std::format("{} {}", name, d.sections.list.size() + 1));
    cue.quantize = launch;
    doc::Section s;
    s.id = doc::ObjectId::generate();
    s.name = std::format("{} {}", name, d.sections.list.size() + 1);
    s.cue = cue.id;
    s.launch = launch;
    s.fade = fade;
    s.bars = bars;
    doc::Sections e = d.sections;
    e.list.push_back(std::move(s));
    app.session().submit(doc::set_sections(std::move(e), {std::move(cue)}));
}

void Gui::sections_panel(app::App& app) {
    if (!ImGui::Begin(panel_title("Sections"), &show_sections_)) {
        ImGui::End();
        return;
    }
    const doc::Document& d = app.doc();
    const theme::Palette& pal = theme::c();
    const control::SectionPlayer& player = app.sections();
    const int cur = player.current(d);
    const int pend = player.pending(d);
    const double beats = app.beats();

    // Transport
    ImGui::BeginDisabled(d.sections.list.empty());
    if (ImGui::Button(tr("< Prev"))) app.section_prev();
    ImGui::SameLine();
    if (ImGui::Button(tr("Next >"))) app.section_next();
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (cur >= 0) {
        const doc::Section& s = d.sections.list[static_cast<std::size_t>(cur)];
        const double bars_in = std::max(0.0, (beats - player.started()) / control::SectionPlayer::kBeatsPerBar);
        ImGui::TextColored(pal.playing_text, tr("%s"), s.name.c_str());
        ImGui::SameLine();
        if (s.bars > 0 && d.sections.auto_advance) {
            ImGui::TextDisabled(tr("bar %d / %d"), static_cast<int>(bars_in) + 1, s.bars);
            ImGui::SameLine();
            ImGui::ProgressBar(static_cast<float>(std::clamp(bars_in / s.bars, 0.0, 1.0)), ImVec2(120, 0), "");
        } else {
            ImGui::TextDisabled(tr("bar %d"), static_cast<int>(bars_in) + 1);
        }
    } else {
        ImGui::TextDisabled(tr("not started"));
    }
    if (pend >= 0) {
        ImGui::SameLine();
        ImGui::TextColored(pal.warning_text, tr("-> %s"), d.sections.list[static_cast<std::size_t>(pend)].name.c_str());
    }

    // Settings
    doc::Sections edit = d.sections;
    bool changed = false;
    changed |= ImGui::Checkbox(tr("Move on by itself"), &edit.auto_advance);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip(tr("A section with a bar count moves on to the next one after that many bars"));
    ImGui::SameLine();
    changed |= ImGui::Checkbox(tr("Loop"), &edit.loop);
    ImGui::SameLine();
    const auto key_button = [&](const char* label, const std::string& key, KeyLearn::Target target, const char* what) {
        ImGui::PushID(label);
        const bool waiting = key_learn_.target == target;
        ImGui::TextUnformatted(label);
        ImGui::SameLine();
        if (ImGui::Button(waiting ? tr("press a key...") : key_label(key).c_str(), ImVec2(80, 0))) {
            if (waiting) key_learn_ = {};
            else key_learn_ = KeyLearn{target, {}, {}, -1, {}, 0, 1, what};
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip(tr("Click, then press a key"));
        ImGui::PopID();
    };
    key_button(tr("Next key"), edit.next_key, KeyLearn::Next, tr("Next section"));
    ImGui::SameLine();
    key_button(tr("Prev key"), edit.prev_key, KeyLearn::Prev, tr("Previous section"));
    if (changed) app.session().submit(doc::set_sections(edit));

    // Add (each captures the current look into a new cue)
    if (ImGui::Button(tr("+ Section"))) add_section(app, tr("Section"), 4.0, -1.0, 0);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip(tr("Store what is showing now as a new section (starts on the next bar)"));
    ImGui::SameLine();
    if (ImGui::Button(tr("+ Build-up"))) add_section(app, tr("Build-up"), 4.0, 32.0, 8);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip(tr("Set up the peak of the build first (blur, zoom, strobe ...), then click.\n"
                          "The section ramps from whatever is showing to this look over 8 bars, then moves on."));
    ImGui::SameLine();
    if (ImGui::Button(tr("+ Drop"))) add_section(app, tr("Drop"), 4.0, 0.0, 0);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip(tr("Store what is showing now as a drop: a hard cut on the next bar"));

    if (d.sections.list.empty()) {
        ImGui::TextWrapped(tr("No sections. Sections are the parts of a show (intro, build-up, drop, breakdown). Make a look, then press "
                              "+ Section, + Build-up or + Drop. Space moves to the next section, Backspace back."));
        ImGui::End();
        return;
    }

    if (ImGui::BeginTable("sections", 8, ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollX | ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_BordersInnerV)) {
        ImGui::TableSetupScrollFreeze(2, 1);
        ImGui::TableSetupColumn("#", ImGuiTableColumnFlags_WidthFixed, 22);
        ImGui::TableSetupColumn(tr("Section"), ImGuiTableColumnFlags_WidthFixed, 110);
        ImGui::TableSetupColumn(tr("Look (cue)"), ImGuiTableColumnFlags_WidthFixed, 120);
        ImGui::TableSetupColumn(tr("Starts"), ImGuiTableColumnFlags_WidthFixed, 96);
        ImGui::TableSetupColumn(tr("Fade"), ImGuiTableColumnFlags_WidthFixed, 96);
        ImGui::TableSetupColumn(tr("Bars"), ImGuiTableColumnFlags_WidthFixed, 70);
        ImGui::TableSetupColumn(tr("Key"), ImGuiTableColumnFlags_WidthFixed, 70);
        ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, 140);
        ImGui::TableHeadersRow();
        for (std::size_t i = 0; i < d.sections.list.size(); ++i) {
            const doc::Section& s = d.sections.list[i];
            doc::Section e = s;
            bool row_changed = false;
            ImGui::PushID(static_cast<int>(s.id.value & 0x7fffffff));
            ImGui::TableNextRow();
            if (static_cast<int>(i) == cur) ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg1, pal.playing_fill);
            else if (static_cast<int>(i) == pend) ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg1, pal.pending_badge);
            ImGui::TableNextColumn();
            if (ImGui::Button(std::format("{}", i + 1).c_str(), ImVec2(-1, 0))) app.section_go(static_cast<int>(i));
            if (ImGui::IsItemHovered()) ImGui::SetTooltip(tr("Go to this section"));
            ImGui::TableNextColumn();
            ImGui::SetNextItemWidth(-1);
            if (ImGui::InputText("##name", &e.name, ImGuiInputTextFlags_EnterReturnsTrue)) row_changed = true;
            ImGui::TableNextColumn();
            const doc::Cue* cue = d.find_cue(s.cue);
            ImGui::SetNextItemWidth(-1);
            if (ImGui::BeginCombo("##cue", cue ? cue->name.c_str() : tr("(missing cue)"))) {
                for (const doc::Cue& c : d.cues) {
                    ImGui::PushID(static_cast<int>(c.id.value & 0x7fffffff));
                    if (ImGui::Selectable(c.name.c_str(), c.id == s.cue)) {
                        e.cue = c.id;
                        row_changed = true;
                    }
                    ImGui::PopID();
                }
                ImGui::EndCombo();
            }
            ImGui::TableNextColumn();
            ImGui::SetNextItemWidth(-1);
            row_changed |= grid_combo("##launch", kLaunch, e.launch);
            ImGui::TableNextColumn();
            ImGui::SetNextItemWidth(-1);
            row_changed |= grid_combo("##fade", kFade, e.fade);
            ImGui::TableNextColumn();
            ImGui::SetNextItemWidth(-1);
            if (ImGui::InputInt("##bars", &e.bars, 0, 0)) {
                e.bars = std::clamp(e.bars, 0, 1024);
                row_changed = true;
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip(tr("Move on after this many bars (0 = stay until Next)"));
            ImGui::TableNextColumn();
            const bool waiting = key_learn_.target == KeyLearn::Section && key_learn_.id == s.id;
            if (ImGui::Button(waiting ? tr("press...") : key_label(s.key).c_str(), ImVec2(-1, 0))) {
                if (waiting) key_learn_ = {};
                else key_learn_ = KeyLearn{KeyLearn::Section, s.id, {}, -1, {}, 0, 1, s.name};
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip(tr("Click, then press the key that jumps to this section. Right-click: clear"));
            if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) {
                e.key.clear();
                row_changed = true;
            }
            ImGui::TableNextColumn();
            if (ImGui::SmallButton(tr("Update look"))) {
                if (cue) {
                    doc::Cue fresh = *cue;
                    fresh.values = app.capture_cue(cue->name).values;
                    app.session().submit(doc::update_cue(std::move(fresh)));
                }
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip(tr("Store what is showing now into this section's cue"));
            ImGui::SameLine();
            doc::Sections moved = d.sections;
            bool structure = false;
            if (ImGui::ArrowButton("up", ImGuiDir_Up) && i > 0) {
                std::swap(moved.list[i], moved.list[i - 1]);
                structure = true;
            }
            ImGui::SameLine();
            if (ImGui::ArrowButton("down", ImGuiDir_Down) && i + 1 < moved.list.size()) {
                std::swap(moved.list[i], moved.list[i + 1]);
                structure = true;
            }
            ImGui::SameLine();
            if (ImGui::SmallButton(tr("x"))) {
                moved.list.erase(moved.list.begin() + static_cast<std::ptrdiff_t>(i));
                structure = true;
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip(tr("Remove the section (its cue stays in the Cues panel)"));
            if (structure) {
                app.session().submit(doc::set_sections(std::move(moved)));
            } else if (row_changed) {
                doc::Sections all = d.sections;
                all.list[i] = std::move(e);
                app.session().submit(doc::set_sections(std::move(all)));
            }
            ImGui::PopID();
            if (structure) break; // the list changed under us
        }
        ImGui::EndTable();
    }
    ImGui::End();
}

} // namespace vjjjj::shell
