// Graph panel: node editor with Blender / Node Wrangler style editing.
#include "../gui_common.hpp"

#include <imgui_internal.h> // canvas rect for the effect drop target

namespace vjjjj::shell {

const std::vector<std::string>& Gui::inputs_for(app::App& app, const doc::Node& n) {
    const graph::NodeTypeDesc* desc = app.registry().find(n.type);
    if (!desc) return no_inputs_;
    switch (desc->kind) {
    case graph::NodeKind::Output: return output_inputs_;
    case graph::NodeKind::Video: return no_inputs_;
    case graph::NodeKind::Text: return no_inputs_;
    case graph::NodeKind::Deck: return no_inputs_;
    case graph::NodeKind::Shader: return desc->meta.inputs;
    case graph::NodeKind::ShaderFile: {
        const engine::ShaderLibrary::Entry* e = app.runtime().shader_entry(app.doc(), n);
        return e && e->generation > 0 ? e->meta.inputs : no_inputs_;
    }
    }
    return no_inputs_;
}

std::vector<graph::ParamDef> Gui::params_for(app::App& app, const doc::Node& n) { return app.params_for(n); }

namespace {
// Link geometry as imgui-node-editor draws it: a cubic Bezier leaving the output pin to the right
// and entering the input pin from the left.
void link_points(ImVec2 a, ImVec2 b, ImVec2* out, int n) {
    const float dx = std::abs(b.x - a.x);
    const float strength = std::min(100.0f, std::max(20.0f, dx * 0.5f + 20.0f));
    const ImVec2 c1(a.x + strength, a.y), c2(b.x - strength, b.y);
    for (int i = 0; i < n; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(n - 1), u = 1.0f - t;
        out[i] = ImVec2(u * u * u * a.x + 3 * u * u * t * c1.x + 3 * u * t * t * c2.x + t * t * t * b.x,
                        u * u * u * a.y + 3 * u * u * t * c1.y + 3 * u * t * t * c2.y + t * t * t * b.y);
    }
}

bool segments_cross(ImVec2 p1, ImVec2 p2, ImVec2 q1, ImVec2 q2) {
    auto cross = [](ImVec2 o, ImVec2 a, ImVec2 b) { return (a.x - o.x) * (b.y - o.y) - (a.y - o.y) * (b.x - o.x); };
    const float d1 = cross(q1, q2, p1), d2 = cross(q1, q2, p2), d3 = cross(p1, p2, q1), d4 = cross(p1, p2, q2);
    return ((d1 > 0) != (d2 > 0)) && ((d3 > 0) != (d4 > 0));
}

bool contains_ci(const std::string& hay, const std::string& needle) {
    if (needle.empty()) return true;
    auto lower = [](std::string s) {
        for (char& c : s)
            if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
        return s;
    };
    return lower(hay).find(lower(needle)) != std::string::npos;
}
} // namespace

std::string Gui::first_free_input(app::App& app, const doc::Node& n) {
    const auto& inputs = inputs_for(app, n);
    for (const std::string& in : inputs)
        if (!app.doc().find_input_link(n.id, in)) return in;
    return inputs.empty() ? std::string() : inputs.front();
}

std::vector<doc::ObjectId> Gui::selected_nodes() const {
    std::vector<doc::ObjectId> out;
    const int count = ed::GetSelectedObjectCount();
    if (count <= 0) return out;
    std::vector<ed::NodeId> ids(static_cast<std::size_t>(count));
    const int n = ed::GetSelectedNodes(ids.data(), count);
    for (int i = 0; i < n; ++i) out.push_back(doc::ObjectId{ids[static_cast<std::size_t>(i)].Get()});
    return out;
}

void Gui::paste_nodes(app::App& app, ImVec2 at) {
    const char* text = ImGui::GetClipboardText();
    if (!text || !*text) return;
    auto f = doc::fragment_from_json(text);
    if (!f) return; // ordinary text: nothing to paste into the graph
    doc::Fragment fresh = doc::with_new_ids(std::move(*f), at.x, at.y);
    std::vector<doc::ObjectId> ids;
    for (const doc::Node& n : fresh.nodes) ids.push_back(n.id);
    app.session().submit(doc::insert_fragment(std::move(fresh)));
    pending_select_ = std::move(ids);
}

// Clean up graph (DaVinci Resolve style): data flows left to right, chains straight, one undo step.
// Uses the node sizes the editor measured; call between ed::Begin and ed::End. With 2+ nodes
// selected only those move.
void Gui::clean_up_graph(app::App& app, bool selection_only) {
    const doc::Document& d = app.doc();
    std::vector<doc::ObjectId> sel = selection_only ? selected_nodes() : std::vector<doc::ObjectId>{};
    if (sel.size() < 2) sel.clear();
    auto chosen = [&](doc::ObjectId id) { return sel.empty() || std::find(sel.begin(), sel.end(), id) != sel.end(); };
    std::vector<graph::LayoutNode> nodes;
    for (const doc::Node& n : d.nodes) {
        if (!chosen(n.id)) continue;
        const ImVec2 size = ed::GetNodeSize(ed::NodeId(static_cast<std::uintptr_t>(n.id.value)));
        nodes.push_back({n.id.value, n.x, n.y, size.x > 0 ? size.x : 140.0f, size.y > 0 ? size.y : 60.0f});
    }
    std::vector<graph::LayoutLink> links;
    for (const doc::Link& l : d.links) {
        if (!chosen(l.from) || !chosen(l.to)) continue;
        const doc::Node* to = d.find_node(l.to);
        const auto& inputs = inputs_for(app, *to);
        const auto it = std::find(inputs.begin(), inputs.end(), l.to_input);
        links.push_back({l.from.value, l.to.value, it == inputs.end() ? 0 : static_cast<int>(it - inputs.begin())});
    }
    graph::LayoutOptions opt;
    opt.pin_pitch = ImGui::GetTextLineHeight() + ImGui::GetStyle().ItemSpacing.y;
    std::vector<doc::NodePos> moves;
    for (const graph::LayoutPos& p : graph::auto_layout(nodes, links, opt)) moves.push_back({doc::ObjectId{p.id}, p.x, p.y});
    app.session().submit(doc::set_node_positions(std::move(moves), sel.empty() ? "Clean up graph" : "Clean up selection"));
}

// An effect (or chain preset) dropped from the FX Browser into the graph: spliced into the link
// under the mouse, or added unconnected where it was dropped. One undo step either way.
void Gui::drop_fx_in_graph(app::App& app, doc::Fragment f, doc::ObjectId link, ImVec2 at, const std::string& label) {
    if (f.nodes.empty()) return;
    const std::string head_type = f.nodes.front().type;
    f = doc::with_new_modulator_ids(doc::with_new_ids(std::move(f), at.x, at.y)); // a preset brings its own macros
    std::string head_input = "src";
    std::vector<doc::ObjectId> ids;
    for (const doc::Node& n : f.nodes) ids.push_back(n.id);
    for (const doc::Node& n : f.nodes) {
        const bool has_in = std::any_of(f.links.begin(), f.links.end(), [&](const doc::Link& l) { return l.to == n.id; });
        if (!has_in) {
            head_input = chain_input(app, n);
            break;
        }
    }
    if (link.valid()) app.session().submit(doc::insert_chain(std::move(f), head_input, link, {}, label));
    else app.session().submit(doc::insert_fragment(std::move(f), label));
    pending_select_ = std::move(ids);
    note_recent(head_type);
}

void Gui::node_editor(app::App& app) {
    const doc::Document& d = app.doc();
    ImGui::SetNextWindowPos(ImVec2(0, 22), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(ImGui::GetIO().DisplaySize.x * 0.62f, ImGui::GetIO().DisplaySize.y * 0.55f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowBgAlpha(0.85f);
    if (!ImGui::Begin(panel_title("Graph"), &show_graph_)) {
        ImGui::End();
        return;
    }
    // Toolbar (Resolve's node editor has the same two actions in its context menu).
    if (ImGui::SmallButton(tr("Clean up"))) cleanup_request_ = true; // runs inside the editor (needs node sizes)
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip(tr("Arrange the nodes left to right with straight chains (Shift+C).\nWith 2+ nodes selected, only those. Ctrl+Z undoes it."));
    ImGui::SameLine();
    if (ImGui::SmallButton(tr("Frame all"))) frame_graph_ = 1;
    if (ImGui::IsItemHovered()) ImGui::SetTooltip(tr("Fit every node into view (Home)"));
    ImGui::SameLine();
    ImGui::TextDisabled(tr("Shift+A add   F connect   X delete   M bypass   Ctrl+drag (right) cut"));
    const bool graph_hovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows | ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
    const bool graph_focused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
    graph_focused_ = graph_focused;
    ImGuiIO& io = ImGui::GetIO();
    ed::SetCurrentEditor(editor_);
    ed::Begin("graph");

    // Pasted/duplicated nodes become the selection once they exist in the snapshot.
    if (!pending_select_.empty() && d.find_node(pending_select_.front())) {
        ed::ClearSelection();
        for (doc::ObjectId id : pending_select_) ed::SelectNode(ed::NodeId(static_cast<std::uintptr_t>(id.value)), true);
        selected_ = pending_select_.front();
        pending_select_.clear();
    }

    struct Pin {
        std::uint64_t id;
        doc::ObjectId node;
        int index;
        bool output;
    };
    std::vector<Pin> pins;
    pin_pos_.clear();
    for (const doc::Node& n : d.nodes) {
        const graph::NodeTypeDesc* desc = app.registry().find(n.type);
        const engine::NodeRuntime* rt = app.runtime().node(n.id);
        const ed::NodeId nid(static_cast<std::uintptr_t>(n.id.value));
        auto kp = known_pos_.find(n.id);
        if (kp == known_pos_.end() || kp->second != std::make_pair(n.x, n.y)) {
            ed::SetNodePosition(nid, ImVec2(n.x, n.y));
            known_pos_[n.id] = {n.x, n.y};
        }
        ed::BeginNode(nid);
        const std::string title = !n.label.empty() ? n.label : desc ? desc->name : ("? " + n.type);
        if (n.bypass) ImGui::TextDisabled(tr("%s (bypass)"), title.c_str());
        else ImGui::TextUnformatted(title.c_str());
        const auto& inputs = inputs_for(app, n);
        const bool has_output = !desc || desc->kind != graph::NodeKind::Output;
        const std::size_t rows = std::max<std::size_t>(inputs.size(), has_output ? 1 : 0);
        for (std::size_t i = 0; i < rows; ++i) {
            if (i < inputs.size()) {
                const std::uint64_t pid = pin_id(n.id, static_cast<int>(i), false);
                ed::BeginPin(ed::PinId(static_cast<std::uintptr_t>(pid)), ed::PinKind::Input);
                ImGui::Text(tr("> %s"), inputs[i].c_str());
                ed::EndPin();
                pin_pos_[pid] = ImVec2(ImGui::GetItemRectMin().x, (ImGui::GetItemRectMin().y + ImGui::GetItemRectMax().y) * 0.5f);
                pins.push_back({pid, n.id, static_cast<int>(i), false});
            } else {
                ImGui::Dummy(ImVec2(60, ImGui::GetTextLineHeight()));
            }
            if (i == 0 && has_output) {
                ImGui::SameLine(110);
                const std::uint64_t pid = pin_id(n.id, 0, true);
                ed::BeginPin(ed::PinId(static_cast<std::uintptr_t>(pid)), ed::PinKind::Output);
                ImGui::TextUnformatted(tr("out >"));
                ed::EndPin();
                pin_pos_[pid] = ImVec2(ImGui::GetItemRectMax().x, (ImGui::GetItemRectMin().y + ImGui::GetItemRectMax().y) * 0.5f);
                pins.push_back({pid, n.id, 0, true});
            }
        }
        if (rt && !rt->error.empty()) {
            ImGui::PushStyleColor(ImGuiCol_Text, theme::c().error_text);
            const std::string first_line = rt->error.substr(0, std::min<std::size_t>(rt->error.find('\n'), 48));
            ImGui::TextUnformatted(first_line.c_str());
            ImGui::PopStyleColor();
        } else if (rt && rt->shader_pending) {
            ImGui::TextDisabled(tr("compiling..."));
        }
        ed::EndNode();
    }
    auto find_pin = [&](std::uint64_t id) -> const Pin* {
        for (const Pin& p : pins)
            if (p.id == id) return &p;
        return nullptr;
    };
    // Visible links with their end points (canvas space).
    struct DrawnLink {
        doc::ObjectId id;
        std::uint64_t from_pin, to_pin;
        ImVec2 a, b;
    };
    std::vector<DrawnLink> drawn;
    for (const doc::Link& l : d.links) {
        const doc::Node* to = d.find_node(l.to);
        if (!to) continue;
        const auto& inputs = inputs_for(app, *to);
        auto it = std::find(inputs.begin(), inputs.end(), l.to_input);
        if (it == inputs.end()) continue;
        const std::uint64_t fp = pin_id(l.from, 0, true), tp = pin_id(l.to, static_cast<int>(it - inputs.begin()), false);
        auto pa = pin_pos_.find(fp), pb = pin_pos_.find(tp);
        if (pa == pin_pos_.end() || pb == pin_pos_.end()) continue;
        drawn.push_back({l.id, fp, tp, pa->second, pb->second});
    }

    // --- drag a node onto a link: splice it in (only unconnected nodes, like Blender) ---
    const ImVec2 mouse = ImGui::GetMousePos(); // canvas space inside the editor
    if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && graph_hovered) {
        const ed::NodeId h = ed::GetHoveredNode();
        drag_node_ = h ? doc::ObjectId{h.Get()} : doc::ObjectId{};
        if (drag_node_.valid()) drag_start_ = ed::GetNodePosition(h);
    }
    doc::ObjectId candidate;
    if (drag_node_.valid() && ImGui::IsMouseDown(ImGuiMouseButton_Left) && ed::GetSelectedObjectCount() <= 1) {
        const ed::NodeId nid(static_cast<std::uintptr_t>(drag_node_.value));
        const ImVec2 p = ed::GetNodePosition(nid);
        const doc::Node* n = d.find_node(drag_node_);
        const bool moved = std::abs(p.x - drag_start_.x) + std::abs(p.y - drag_start_.y) > 2.0f;
        const bool loose = n && std::none_of(d.links.begin(), d.links.end(), [&](const doc::Link& l) { return l.from == n->id || l.to == n->id; });
        if (moved && loose && !inputs_for(app, *n).empty() && pin_pos_.count(pin_id(n->id, 0, true))) {
            const ImVec2 size = ed::GetNodeSize(nid);
            for (const DrawnLink& l : drawn) {
                ImVec2 pts[24];
                link_points(l.a, l.b, pts, 24);
                bool hit = false;
                for (const ImVec2& q : pts)
                    if (q.x >= p.x && q.x <= p.x + size.x && q.y >= p.y && q.y <= p.y + size.y) hit = true;
                if (hit) {
                    candidate = l.id;
                    break;
                }
            }
        }
    }
    // On the release frame the button is already up: use the candidate of the last drag frame.
    if (!ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
        insert_link_ = candidate;
    } else {
        if (insert_link_.valid()) {
            if (const doc::Node* n = d.find_node(drag_node_)) {
                // Commit the drop position first so the node stays where it was released.
                const ImVec2 p = ed::GetNodePosition(ed::NodeId(static_cast<std::uintptr_t>(n->id.value)));
                known_pos_[n->id] = {p.x, p.y};
                app.session().submit(doc::set_node_pos(n->id, p.x, p.y));
                app.session().submit(doc::insert_on_link(insert_link_, n->id, first_free_input(app, *n)));
            }
        }
        insert_link_ = {};
        drag_node_ = {};
    }

    // --- an effect dragged from the FX Browser: the link under the mouse takes it ---
    // (found here in canvas space; the drop target below decides whether the canvas is hovered)
    doc::ObjectId drop_link;
    const ImGuiPayload* fx_payload = ImGui::GetDragDropPayload();
    const bool dragging_fx = fx_payload && (fx_payload->IsDataType("VJ_FX_TYPE") || fx_payload->IsDataType("VJ_FX_PRESET"));
    if (dragging_fx) {
        float best = 16.0f / std::max(0.1f, ed::GetCurrentZoom());
        for (const DrawnLink& l : drawn) {
            ImVec2 pts[48];
            link_points(l.a, l.b, pts, 48);
            for (int s = 1; s < 48; ++s) { // distance to each segment of the curve
                const ImVec2 a = pts[s - 1], b = pts[s];
                const float vx = b.x - a.x, vy = b.y - a.y, len2 = vx * vx + vy * vy;
                const float t = len2 > 0 ? std::clamp(((mouse.x - a.x) * vx + (mouse.y - a.y) * vy) / len2, 0.0f, 1.0f) : 0.0f;
                const float dx = a.x + vx * t - mouse.x, dy = a.y + vy * t - mouse.y;
                const float dist = std::sqrt(dx * dx + dy * dy);
                if (dist < best) best = dist, drop_link = l.id;
            }
        }
    } else {
        fx_drop_hover_ = false;
    }
    if (!fx_drop_hover_) drop_link = {}; // only while the canvas is the drop target (last frame)

    // --- right-button gestures: Alt+drag = connect two nodes, Ctrl+drag = cut links ---
    bool gesture_ended = false;
    if (ImGui::IsMouseClicked(ImGuiMouseButton_Right) && graph_hovered && (io.KeyAlt || io.KeyCtrl)) {
        rmb_ = io.KeyCtrl ? RmbGesture::Knife : RmbGesture::Lazy;
        const ed::NodeId h = ed::GetHoveredNode();
        rmb_from_ = h ? doc::ObjectId{h.Get()} : doc::ObjectId{};
        knife_.assign(1, mouse);
        if (rmb_ == RmbGesture::Lazy && !rmb_from_.valid()) rmb_ = RmbGesture::None;
    }
    if (rmb_ != RmbGesture::None) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        if (rmb_ == RmbGesture::Knife) {
            if (std::abs(mouse.x - knife_.back().x) + std::abs(mouse.y - knife_.back().y) > 4.0f) knife_.push_back(mouse);
            dl->AddPolyline(knife_.data(), static_cast<int>(knife_.size()), theme::c().cut, ImDrawFlags_None, 2.0f);
        } else if (auto it = pin_pos_.find(pin_id(rmb_from_, 0, true)); it != pin_pos_.end()) {
            dl->AddLine(it->second, mouse, theme::c().connect, 2.0f);
        }
        if (ImGui::IsMouseReleased(ImGuiMouseButton_Right)) {
            if (rmb_ == RmbGesture::Knife) {
                std::vector<doc::ObjectId> cut;
                for (const DrawnLink& l : drawn) {
                    ImVec2 pts[24];
                    link_points(l.a, l.b, pts, 24);
                    bool hit = false;
                    for (std::size_t k = 1; k < knife_.size() && !hit; ++k)
                        for (int s = 1; s < 24 && !hit; ++s) hit = segments_cross(knife_[k - 1], knife_[k], pts[s - 1], pts[s]);
                    if (hit) cut.push_back(l.id);
                }
                if (!cut.empty()) app.session().submit(doc::remove_links(std::move(cut)));
            } else {
                const ed::NodeId h = ed::GetHoveredNode();
                const doc::Node* to = h ? d.find_node(doc::ObjectId{h.Get()}) : nullptr;
                if (to && to->id != rmb_from_) {
                    const std::string input = first_free_input(app, *to);
                    if (!input.empty()) app.session().submit(doc::connect(rmb_from_, to->id, input));
                }
            }
            rmb_ = RmbGesture::None;
            gesture_ended = true;
        }
    }

    for (const DrawnLink& l : drawn) {
        const bool hot = l.id == insert_link_ || l.id == drop_link;
        ed::Link(ed::LinkId(static_cast<std::uintptr_t>(l.id.value)), ed::PinId(static_cast<std::uintptr_t>(l.from_pin)),
                 ed::PinId(static_cast<std::uintptr_t>(l.to_pin)), hot ? theme::c().beat_downbeat : theme::c().strong_text, hot ? 4.0f : 1.0f);
    }

    if (ed::BeginCreate()) {
        ed::PinId a, b;
        if (ed::QueryNewLink(&a, &b)) {
            const Pin* pa = find_pin(a.Get());
            const Pin* pb = find_pin(b.Get());
            if (pa && pb && pa->output != pb->output && pa->node != pb->node) {
                const Pin* out = pa->output ? pa : pb;
                const Pin* in = pa->output ? pb : pa;
                if (ed::AcceptNewItem()) {
                    const doc::Node* to = d.find_node(in->node);
                    const auto& inputs = inputs_for(app, *to);
                    app.session().submit(doc::connect(out->node, in->node, inputs[static_cast<std::size_t>(in->index)]));
                }
            } else {
                ed::RejectNewItem(theme::c().error_text);
            }
        }
    }
    ed::EndCreate();
    if (ed::BeginDelete()) {
        ed::LinkId lid;
        while (ed::QueryDeletedLink(&lid)) {
            if (perform_) ed::RejectDeletedItem(); // Delete / Backspace may be learned keys
            else if (ed::AcceptDeletedItem()) app.session().submit(doc::remove_link(doc::ObjectId{lid.Get()}));
        }
        ed::NodeId nid;
        while (ed::QueryDeletedNode(&nid)) {
            if (perform_) ed::RejectDeletedItem();
            else if (ed::AcceptDeletedItem()) {
                app.session().submit(doc::remove_node(doc::ObjectId{nid.Get()}));
                if (selected_.value == nid.Get()) selected_ = {};
            }
        }
    }
    ed::EndDelete();

    // --- keyboard (Blender / Node Wrangler style), only while the graph has focus ---
    if (graph_focused && !io.WantTextInput && !perform_) {
        const std::vector<doc::ObjectId> sel = selected_nodes();
        const bool plain = !io.KeyCtrl && !io.KeyShift && !io.KeyAlt;
        if (io.KeyCtrl && !io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_C, false) && !sel.empty()) {
            ImGui::SetClipboardText(doc::fragment_to_json(doc::extract_fragment(d, sel)).c_str());
        }
        if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_V, false)) paste_nodes(app, mouse);
        if (((io.KeyShift && !io.KeyCtrl) || (io.KeyCtrl && !io.KeyShift)) && ImGui::IsKeyPressed(ImGuiKey_D, false) && !sel.empty()) {
            doc::Fragment f = doc::with_new_ids(doc::extract_fragment(d, sel), mouse.x, mouse.y);
            std::vector<doc::ObjectId> ids;
            for (const doc::Node& n : f.nodes) ids.push_back(n.id);
            app.session().submit(doc::insert_fragment(std::move(f), "Duplicate"));
            pending_select_ = std::move(ids);
        }
        if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_X, false)) {
            for (doc::ObjectId id : sel) app.session().submit(doc::dissolve_node(id));
            selected_ = {};
        }
        if (plain && ImGui::IsKeyPressed(ImGuiKey_X, false)) {
            for (doc::ObjectId id : sel) app.session().submit(doc::remove_node(id));
            selected_ = {};
        }
        if (plain && ImGui::IsKeyPressed(ImGuiKey_M, false) && !sel.empty()) {
            const doc::Node* first = d.find_node(sel.front());
            app.session().submit(doc::set_bypass_many(sel, first ? !first->bypass : true));
        }
        if (plain && ImGui::IsKeyPressed(ImGuiKey_F, false) && sel.size() >= 2) {
            // Connect the selected nodes left to right, each into the next one's first free input.
            std::vector<const doc::Node*> chain;
            for (doc::ObjectId id : sel)
                if (const doc::Node* n = d.find_node(id)) chain.push_back(n);
            std::sort(chain.begin(), chain.end(), [](const doc::Node* a, const doc::Node* b) { return a->x < b->x; });
            for (std::size_t i = 0; i + 1 < chain.size(); ++i) {
                const std::string input = first_free_input(app, *chain[i + 1]);
                if (!input.empty()) app.session().submit(doc::connect(chain[i]->id, chain[i + 1]->id, input));
            }
        }
        if (io.KeyShift && !io.KeyCtrl && !io.KeyAlt && ImGui::IsKeyPressed(ImGuiKey_C, false)) cleanup_request_ = true;
        if (plain && ImGui::IsKeyPressed(ImGuiKey_Home, false)) frame_graph_ = 1;
        if (io.KeyShift && !io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_A, false)) {
            search_open_ = true;
            search_pos_ = mouse;
            search_text_.clear();
        }
    }

    const ImVec2 popup_pos = mouse;
    ed::Suspend();
    // Drop target over the whole canvas (screen space while suspended).
    if (dragging_fx) {
        const ImGuiWindow* canvas = ImGui::GetCurrentWindow();
        fx_drop_hover_ = false;
        if (ImGui::BeginDragDropTargetCustom(canvas->InnerRect, ImGui::GetID("graph_fx_drop"))) {
            fx_drop_hover_ = true;
            if (const ImGuiPayload* p = ImGui::AcceptDragDropPayload("VJ_FX_TYPE")) {
                const std::string type = static_cast<const char*>(p->Data);
                if (const graph::NodeTypeDesc* t = app.registry().find(type)) {
                    doc::Fragment f;
                    doc::Node n;
                    n.id = doc::ObjectId::generate();
                    n.type = type;
                    for (const graph::ParamDef& pd : t->meta.params) n.params[pd.key] = pd.default_value();
                    f.nodes.push_back(std::move(n));
                    drop_fx_in_graph(app, std::move(f), drop_link, popup_pos, "Add " + t->name);
                }
            }
            if (const ImGuiPayload* p = ImGui::AcceptDragDropPayload("VJ_FX_PRESET")) {
                int i = 0;
                std::memcpy(&i, p->Data, sizeof(i));
                if (i >= 0 && i < static_cast<int>(fx_presets_.size()))
                    drop_fx_in_graph(app, fx_presets_[static_cast<std::size_t>(i)].chain, drop_link, popup_pos,
                                     "Add preset " + fx_presets_[static_cast<std::size_t>(i)].name);
            }
            ImGui::EndDragDropTarget();
        }
    }
    static ImVec2 add_pos;
    if (ed::ShowBackgroundContextMenu() && !gesture_ended) {
        add_pos = popup_pos;
        ImGui::OpenPopup(tr("add_node"));
    }
    if (ImGui::BeginPopup(tr("add_node"))) {
        std::string category;
        bool open = false;
        for (const graph::NodeTypeDesc& t : app.registry().types()) {
            if (t.category != category) {
                if (open) ImGui::EndMenu();
                category = t.category;
                open = ImGui::BeginMenu(category.c_str());
            }
            if (open && ImGui::MenuItem(t.name.c_str())) {
                const doc::ObjectId id = doc::ObjectId::generate();
                app.session().submit(doc::add_node(id, t.type, add_pos.x, add_pos.y));
                pending_select_ = {id};
            }
        }
        if (open) ImGui::EndMenu();
        ImGui::Separator();
        if (ImGui::MenuItem(tr("Paste"), "Ctrl+V")) paste_nodes(app, add_pos);
        if (ImGui::MenuItem(tr("Clean up graph"), "Shift+C")) cleanup_request_ = true;
        if (ImGui::MenuItem(tr("Frame all"), "Home")) frame_graph_ = 1;
        ImGui::EndPopup();
    }
    // Shift+A: searchable add menu at the mouse.
    if (search_open_) {
        ImGui::OpenPopup(tr("add_search"));
        search_open_ = false;
        search_focus_ = true;
    }
    if (ImGui::BeginPopup(tr("add_search"))) {
        if (search_focus_) {
            ImGui::SetKeyboardFocusHere();
            search_focus_ = false;
        }
        const bool enter = ImGui::InputTextWithHint("##search", "Search nodes...", &search_text_, ImGuiInputTextFlags_EnterReturnsTrue);
        const graph::NodeTypeDesc* pick = nullptr;
        int shown = 0;
        for (const graph::NodeTypeDesc& t : app.registry().types()) {
            if (!contains_ci(t.name, search_text_) && !contains_ci(t.category, search_text_) && !contains_ci(t.type, search_text_)) continue;
            if (enter && !pick) pick = &t;
            if (ImGui::Selectable(std::format("{}  ##{}", t.name, t.type).c_str())) pick = &t;
            ImGui::SameLine(160);
            ImGui::TextDisabled(tr("%s"), t.category.c_str());
            if (++shown >= 14) break;
        }
        if (pick) {
            const doc::ObjectId id = doc::ObjectId::generate();
            app.session().submit(doc::add_node(id, pick->type, search_pos_.x, search_pos_.y));
            pending_select_ = {id};
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    ed::Resume();

    // Selection and dragged positions back into the document.
    ed::NodeId sel1[1];
    if (ed::GetSelectedNodes(sel1, 1) > 0) selected_ = doc::ObjectId{sel1[0].Get()};
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        for (const doc::Node& n : d.nodes) {
            const ImVec2 p = ed::GetNodePosition(ed::NodeId(static_cast<std::uintptr_t>(n.id.value)));
            if (std::abs(p.x - n.x) > 0.5f || std::abs(p.y - n.y) > 0.5f) {
                known_pos_[n.id] = {p.x, p.y};
                app.session().submit(doc::set_node_pos(n.id, p.x, p.y));
            }
        }
    }
    if (cleanup_request_) {
        cleanup_request_ = false;
        clean_up_graph(app, true);
    }
    if (frame_graph_ > 0 && --frame_graph_ == 0) ed::NavigateToContent(0.25f);
    ed::End();
    ed::SetCurrentEditor(nullptr);
    ImGui::End();
}



} // namespace vjjjj::shell
