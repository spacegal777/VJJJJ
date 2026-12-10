// The mouse over the program output as a controller (ADR-046): pointer modulators read where the
// mouse is over the Program picture (or over the whole window while the GUI is hidden), whether
// the left button is held, and how fast it moves.
#include "../gui_common.hpp"

namespace vjjjj::shell {

void Gui::update_pointer(app::App& app) {
    const ImGuiIO& io = ImGui::GetIO();
    control::PointerState& ps = app.pointer;
    ImVec2 mn{}, mx{};
    bool over = false;
    if (gui_visible_) {
        if (program_hovered_) {
            mn = program_min_;
            mx = program_max_;
            over = true;
        }
    } else {
        // GUI hidden: the program fills the window, letterboxed like present.hlsl
        const float cw = static_cast<float>(app.doc().settings.width), ch = static_cast<float>(app.doc().settings.height);
        const float scale = std::min(io.DisplaySize.x / std::max(cw, 1.0f), io.DisplaySize.y / std::max(ch, 1.0f));
        const ImVec2 size(cw * scale, ch * scale);
        mn = ImVec2((io.DisplaySize.x - size.x) * 0.5f, (io.DisplaySize.y - size.y) * 0.5f);
        mx = ImVec2(mn.x + size.x, mn.y + size.y);
        over = true;
    }
    const ImVec2 m = io.MousePos;
    over = over && ImGui::IsMousePosValid(&m) && m.x >= mn.x && m.y >= mn.y && m.x < mx.x && m.y < mx.y && mx.x > mn.x && mx.y > mn.y;
    ps.inside = over;
    if (over) {
        ps.x = std::clamp((m.x - mn.x) / (mx.x - mn.x), 0.0f, 1.0f);
        ps.y = std::clamp((m.y - mn.y) / (mx.y - mn.y), 0.0f, 1.0f);
    }
    ps.down = over && ImGui::IsMouseDown(ImGuiMouseButton_Left);
}

namespace {
// An existing pointer modulator with this output, or a new one.
doc::ObjectId pointer_modulator(app::App& app, int output) {
    static const char* names[] = {"Pointer X", "Pointer Y", "Pointer pressed", "Pointer speed"};
    for (const doc::Modulator& m : app.doc().modulators) {
        if (m.type != "pointer") continue;
        auto it = m.params.find("output");
        const int o = it == m.params.end() || it->second.is_string ? 0 : static_cast<int>(it->second.v[0]);
        if (o == output) return m.id;
    }
    const doc::ObjectId id = doc::ObjectId::generate();
    app.session().submit(doc::add_modulator(id, "pointer", {{"output", doc::Value::number(static_cast<float>(output))}}));
    app.session().submit(doc::set_modulator_param(id, "label", doc::Value::string(names[std::clamp(output, 0, 3)])));
    return id;
}
} // namespace

void Gui::pointer_items(app::App& app, const doc::Node& n, const graph::ParamDef& p) {
    using T = graph::ParamType;
    if (p.type == T::Vec2) {
        if (ImGui::MenuItem(tr("Follow the pointer"))) {
            // x and y of the mouse over the program, mapped onto the parameter's range
            const doc::ObjectId mx = pointer_modulator(app, 0), my = pointer_modulator(app, 1);
            app.session().submit(doc::add_mapping({doc::ObjectId::generate(), mx, n.id, p.key, 0, p.min, p.max, doc::MapMode::Replace}));
            app.session().submit(doc::add_mapping({doc::ObjectId::generate(), my, n.id, p.key, 1, p.min, p.max, doc::MapMode::Replace}));
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip(tr("The mouse over the Program picture (or the whole window with the GUI hidden) moves this point"));
        return;
    }
    if (p.type != T::Float && p.type != T::Int && p.type != T::Bool && p.type != T::Enum) return;
    if (!ImGui::BeginMenu(tr("Drive from the pointer"))) return;
    const float mn = p.type == T::Bool ? 0.0f : p.min;
    const float mx = p.type == T::Bool ? 1.0f : p.max;
    float cur = p.def[0];
    if (auto it = n.params.find(p.key); it != n.params.end() && !it->second.is_string) cur = it->second.v[0];
    const char* items[] = {"Pointer X", "Pointer Y", "Pointer pressed", "Pointer speed"};
    for (int o = 0; o < 4; ++o) {
        if (!ImGui::MenuItem(tr(items[o]))) continue;
        const doc::ObjectId mod = pointer_modulator(app, o);
        // pressed: as now while up, the far end of the range while held (like a learned key)
        const float lo = o == 2 ? cur : mn;
        const float hi = o == 2 ? (std::abs(cur - mx) > 1e-6f ? mx : mn) : mx;
        app.session().submit(doc::add_mapping({doc::ObjectId::generate(), mod, n.id, p.key, 0, lo, hi, doc::MapMode::Replace}));
    }
    ImGui::EndMenu();
}

} // namespace vjjjj::shell
