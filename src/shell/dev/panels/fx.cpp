// FX Browser and FX Chain panels (FX_LIBRARY.md §4, FX_PROCESSING_PIPELINE.md §1, §4).
// A chain is computed from the graph every frame: the run of single-input effect nodes after a
// host (a layer source) or before the Output. Every edit here is an ordinary document command.
#include "../gui_common.hpp"

#include <cstdlib>
#include <fstream>
#include <shlobj.h>
#include <sstream>

namespace vjjjj::shell {

namespace {
constexpr const char* kFxCategories[] = {"Flash", "Grain", "Glitch", "3D Space", "Psychedelic", "Simulation", "Analog", "Retro", "Time", "Composite"};

bool contains_ci(const std::string& hay, const std::string& needle) {
    if (needle.empty()) return true;
    auto it = std::search(hay.begin(), hay.end(), needle.begin(), needle.end(),
                          [](char a, char b) { return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b)); });
    return it != hay.end();
}

std::filesystem::path env_dir(const wchar_t* var) {
    wchar_t* v = nullptr;
    std::size_t len = 0;
    std::filesystem::path p;
    if (_wdupenv_s(&v, &len, var) == 0 && v) p = v;
    std::free(v);
    return p;
}

std::string read_all(const std::filesystem::path& p) {
    std::ifstream f(p, std::ios::binary);
    std::ostringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

std::string utf8(const std::filesystem::path& p) {
    const std::u8string s = p.u8string();
    return std::string(s.begin(), s.end());
}
} // namespace

bool Gui::is_fx_category(const std::string& category) {
    for (const char* c : kFxCategories)
        if (category == c) return true;
    return false;
}

bool Gui::is_effect(app::App& app, const doc::Node& n) {
    const graph::NodeTypeDesc* t = app.registry().find(n.type);
    return t && (t->kind == graph::NodeKind::Shader || t->kind == graph::NodeKind::ShaderFile) && is_fx_category(t->meta.category) &&
           !t->meta.inputs.empty();
}

std::string Gui::chain_input(app::App& app, const doc::Node& n) {
    const graph::NodeTypeDesc* t = app.registry().find(n.type);
    return t && !t->meta.inputs.empty() ? t->meta.inputs[0] : std::string("src");
}

// Downstream from a host (layer source), or upstream from the Output when host is the Output.
Gui::Chain Gui::compute_chain(app::App& app, doc::ObjectId host_id) {
    const doc::Document& d = app.doc();
    Chain c;
    const doc::Node* host = d.find_node(host_id);
    if (!host) return c;
    if (host->type == graph::kOutputType) {
        c.program = true;
        const doc::Link* l = d.find_input_link(host->id, "src");
        c.end = l ? l->id : doc::ObjectId{};
        std::vector<doc::ObjectId> rev;
        while (l) {
            const doc::Node* n = d.find_node(l->from);
            int consumers = 0;
            if (n)
                for (const doc::Link& o : d.links) consumers += o.from == n->id ? 1 : 0;
            if (!n || !is_effect(app, *n) || consumers != 1) {
                c.host = l->from;
                break;
            }
            rev.push_back(n->id);
            l = d.find_input_link(n->id, chain_input(app, *n));
        }
        c.nodes.assign(rev.rbegin(), rev.rend());
        return c;
    }
    c.host = host->id;
    doc::ObjectId cur = host->id;
    for (int guard = 0; guard < 64; ++guard) {
        const doc::Link* only = nullptr;
        int count = 0;
        for (const doc::Link& l : d.links) {
            if (l.from == cur) {
                only = &l;
                ++count;
            }
        }
        if (count != 1) break;
        c.end = only->id;
        const doc::Node* n = d.find_node(only->to);
        if (!n || !is_effect(app, *n) || only->to_input != chain_input(app, *n)) break;
        c.nodes.push_back(n->id);
        cur = n->id;
        c.end = {};
    }
    return c;
}

doc::ObjectId Gui::fx_target(app::App& app) {
    const doc::Document& d = app.doc();
    if (const doc::Node* n = d.find_node(fx_target_)) return n->id;
    // default: the Media Bin target layer, else the program
    if (!d.bins.empty()) {
        const doc::MediaBin* b = d.find_bin(bin_page_);
        if (!b) b = &d.bins.front();
        if (const doc::ObjectId t = bin_target(d, *b); t.valid()) return t;
    }
    for (const doc::Node& n : d.nodes)
        if (n.type == graph::kOutputType) return n.id;
    return {};
}

// Splices a fragment (one effect or a chain preset) into the chain of `host` before position
// `index` (index == chain size: at the end).
doc::ObjectId Gui::insert_into_chain(app::App& app, doc::ObjectId host, int index, doc::Fragment f, const std::string& label) {
    if (f.nodes.empty()) return {};
    const doc::Document& d = app.doc();
    const Chain c = compute_chain(app, host);
    doc::ObjectId link;
    doc::ObjectId append_host = c.program ? c.host : host;
    if (index < static_cast<int>(c.nodes.size())) {
        const doc::Node* n = d.find_node(c.nodes[static_cast<std::size_t>(std::max(0, index))]);
        if (const doc::Link* l = n ? d.find_input_link(n->id, chain_input(app, *n)) : nullptr) link = l->id;
    } else if (c.program) {
        link = c.end; // the link into the Output
    } else {
        link = c.end;
        if (!c.nodes.empty()) append_host = c.nodes.back();
    }
    // place the new nodes next to the host in the graph
    float x = 0, y = 0;
    if (const doc::Node* h = d.find_node(append_host.valid() ? append_host : host)) {
        x = h->x + 220.0f;
        y = h->y + 40.0f;
    }
    const std::string head_type = f.nodes.front().type;
    f = doc::with_new_modulator_ids(doc::with_new_ids(std::move(f), x, y)); // a preset brings its own macros
    // the head is the node without an incoming link inside the fragment
    std::string head_input = "src";
    doc::ObjectId head;
    for (const doc::Node& n : f.nodes) {
        bool has_in = false;
        for (const doc::Link& l : f.links) has_in |= l.to == n.id;
        if (!has_in) {
            head_input = chain_input(app, n);
            pending_select_ = {n.id};
            selected_ = n.id; // the Inspector shows the new effect
            head = n.id;
            break;
        }
    }
    app.session().submit(doc::insert_chain(std::move(f), head_input, link, append_host, label));
    note_recent(head_type);
    return head;
}

void Gui::copy_chain(app::App& app, doc::ObjectId host, int only) {
    const Chain c = compute_chain(app, host);
    std::vector<doc::ObjectId> ids;
    if (only >= 0 && only < static_cast<int>(c.nodes.size())) ids.push_back(c.nodes[static_cast<std::size_t>(only)]);
    else ids = c.nodes;
    if (ids.empty()) {
        fx_note_ = "Nothing to copy: the chain is empty";
    } else {
        ImGui::SetClipboardText(doc::fragment_to_json(doc::extract_fragment(app.doc(), ids)).c_str());
        fx_note_ = ids.size() == 1 ? "Copied 1 effect" : std::format("Copied {} effects", ids.size());
    }
    fx_note_time_ = ImGui::GetTime();
}

// The clipboard holds a pasteable chain when it is node JSON whose nodes are all effects joined
// one after another (each takes the previous one into its chain input).
bool Gui::clipboard_chain(app::App& app, doc::Fragment& out) {
    const char* text = ImGui::GetClipboardText();
    if (!text || !*text) return false;
    auto f = doc::fragment_from_json(text);
    if (!f || f->nodes.empty()) return false;
    int heads = 0;
    for (const doc::Node& n : f->nodes) {
        if (!is_effect(app, n)) return false;
        int in = 0, outs = 0;
        for (const doc::Link& l : f->links) {
            if (l.to == n.id) {
                ++in;
                if (l.to_input != chain_input(app, n)) return false;
            }
            outs += l.from == n.id ? 1 : 0;
        }
        if (in > 1 || outs > 1) return false;
        heads += in == 0 ? 1 : 0;
    }
    if (heads != 1) return false;
    out = std::move(*f);
    return true;
}

void Gui::paste_chain(app::App& app, doc::ObjectId host, int index, bool replace) {
    doc::Fragment f;
    if (!clipboard_chain(app, f)) {
        fx_note_ = "The clipboard holds no effects (copy a chain or an effect first)";
        fx_note_time_ = ImGui::GetTime();
        return;
    }
    const std::size_t count = f.nodes.size();
    const Chain c = compute_chain(app, host);
    if (replace && !c.nodes.empty()) {
        const doc::Document& d = app.doc();
        const doc::Node* first = d.find_node(c.nodes.front());
        if (!first) return;
        f = doc::with_new_modulator_ids(doc::with_new_ids(std::move(f), first->x, first->y));
        std::string head_input = "src";
        for (const doc::Node& n : f.nodes)
            if (std::none_of(f.links.begin(), f.links.end(), [&](const doc::Link& l) { return l.to == n.id; })) {
                head_input = chain_input(app, n);
                pending_select_ = {n.id};
                selected_ = n.id;
            }
        app.session().submit(doc::replace_chain(c.nodes, chain_input(app, *first), std::move(f), head_input, "Paste effects (replace)"));
    } else {
        insert_into_chain(app, host, index, std::move(f), "Paste effects");
    }
    fx_note_ = std::format("Pasted {} effect{}", count, count == 1 ? "" : "s");
    fx_note_time_ = ImGui::GetTime();
}

// Copy / paste items shared by the FX Chain (effect rows, header) and the Layers panel.
// `after`: paste position (chain index to insert before; 1 << 20 = at the end).
void Gui::chain_clipboard_menu(app::App& app, doc::ObjectId host, int after) {
    const Chain c = compute_chain(app, host);
    if (ImGui::MenuItem(tr("Copy FX chain"), "Ctrl+C", false, !c.nodes.empty())) copy_chain(app, host);
    doc::Fragment probe;
    const bool can = clipboard_chain(app, probe);
    const std::string n = can ? std::format(" ({})", probe.nodes.size()) : std::string();
    if (ImGui::MenuItem((after < static_cast<int>(c.nodes.size()) ? "Paste effects here" + n : "Paste effects at the end" + n).c_str(), "Ctrl+V", false, can))
        paste_chain(app, host, after, false);
    if (ImGui::MenuItem(("Paste, replacing the chain" + n).c_str(), "Ctrl+Shift+V", false, can && !c.nodes.empty())) paste_chain(app, host, after, true);
}

doc::ObjectId Gui::add_effect(app::App& app, doc::ObjectId host, int index, const std::string& type) {
    const graph::NodeTypeDesc* t = app.registry().find(type);
    if (!t) return {};
    doc::Fragment f;
    doc::Node n;
    n.id = doc::ObjectId::generate();
    n.type = type;
    for (const graph::ParamDef& p : t->meta.params) n.params[p.key] = p.default_value();
    f.nodes.push_back(std::move(n));
    return insert_into_chain(app, host, index, std::move(f), "Add " + t->name);
}

void Gui::randomize_node(app::App& app, const doc::Node& n) {
    const graph::NodeTypeDesc* t = app.registry().find(n.type);
    if (!t) return;
    const std::uint64_t group = doc::ObjectId::generate().value; // one undo step
    std::uint64_t r = group;
    auto next = [&r]() {
        r ^= r << 13;
        r ^= r >> 7;
        r ^= r << 17;
        return static_cast<float>(r % 100000) / 100000.0f;
    };
    for (const graph::ParamDef& p : t->meta.params) {
        if (!p.random || p.integrate || p.type == graph::ParamType::String) continue;
        doc::Value v = p.default_value();
        const float amt = fx_random_amount_;
        auto pick = [&](float def) { return std::clamp(def + (p.min + next() * (p.max - p.min) - def) * amt, std::min(p.min, p.max), std::max(p.min, p.max)); };
        switch (p.type) {
        case graph::ParamType::Float: v.v[0] = pick(n.params.count(p.key) ? n.params.at(p.key).v[0] : p.def[0]); break;
        case graph::ParamType::Int:
        case graph::ParamType::Enum: v.v[0] = std::round(p.min + next() * (p.max - p.min)); break;
        case graph::ParamType::Bool: v.v[0] = next() > 0.5f ? 1.0f : 0.0f; break;
        case graph::ParamType::Vec2: v.v[0] = pick(p.def[0]); v.v[1] = pick(p.def[1]); break;
        case graph::ParamType::Color: v.v = {next(), next(), next(), 1.0f}; break;
        case graph::ParamType::String: break;
        }
        auto cmd = doc::set_param(n.id, p.key, v);
        cmd->merge_key = group;
        cmd->label = "Randomise " + t->name;
        app.session().submit(std::move(cmd));
    }
}

void Gui::note_recent(const std::string& type) {
    std::erase(fx_recent_, type);
    fx_recent_.insert(fx_recent_.begin(), type);
    if (fx_recent_.size() > 20) fx_recent_.resize(20);
    save_fx_prefs();
}

void Gui::load_fx_prefs() {
    std::filesystem::path base = env_dir(L"VJJJJ_WORKSPACE_DIR");
    if (base.empty()) {
        base = env_dir(L"LOCALAPPDATA");
        if (!base.empty()) base = base / L"VJJJJ";
    }
    fx_prefs_path_ = base.empty() ? std::filesystem::path() : base / L"fx_prefs.txt";
    if (!fx_prefs_path_.empty()) {
        std::istringstream in(read_all(fx_prefs_path_));
        std::string line;
        while (std::getline(in, line)) {
            if (line.rfind("fav=", 0) == 0) fx_favorites_.insert(line.substr(4));
            if (line.rfind("recent=", 0) == 0) fx_recent_.push_back(line.substr(7));
        }
    }
    // chain presets: Documents\VJJJJ\FX Presets (VJJJJ_PRESET_DIR overrides, for tests)
    fx_preset_dir_ = env_dir(L"VJJJJ_PRESET_DIR");
    if (fx_preset_dir_.empty()) {
        PWSTR docs = nullptr;
        if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Documents, 0, nullptr, &docs))) fx_preset_dir_ = std::filesystem::path(docs) / L"VJJJJ" / L"FX Presets";
        CoTaskMemFree(docs);
    }
    fx_presets_.clear();
    std::error_code ec;
    for (const auto& e : std::filesystem::directory_iterator(fx_preset_dir_, ec)) {
        if (e.path().extension() != L".vjfx") continue;
        auto f = doc::fragment_from_json(read_all(e.path()));
        if (!f || f->nodes.empty()) {
            VJ_LOG_WARN("FX preset {} could not be read", utf8(e.path()));
            continue;
        }
        fx_presets_.push_back({utf8(e.path().stem()), std::move(*f)});
    }
}

void Gui::load_language() {
    std::filesystem::path base = env_dir(L"VJJJJ_WORKSPACE_DIR");
    if (base.empty()) {
        base = env_dir(L"LOCALAPPDATA");
        if (!base.empty()) base = base / L"VJJJJ";
    }
    ui_prefs_path_ = base.empty() ? std::filesystem::path() : base / L"ui_prefs.txt";
    if (ui_prefs_path_.empty()) return;
    std::istringstream in(read_all(ui_prefs_path_));
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.rfind("language=", 0) == 0) i18n::set_language(i18n::language_from_code(line.substr(9)));
    }
}

void Gui::set_language(i18n::Language l) {
    i18n::set_language(l);
    if (!ui_prefs_path_.empty())
        services_.write_file(ui_prefs_path_.wstring(), std::string("language=") + i18n::language_code(l) + "\n");
}

void Gui::save_fx_prefs() {
    if (fx_prefs_path_.empty()) return;
    std::string text;
    for (const std::string& f : fx_favorites_) text += "fav=" + f + "\n";
    for (const std::string& r : fx_recent_) text += "recent=" + r + "\n";
    services_.write_file(fx_prefs_path_.wstring(), std::move(text));
}

void Gui::fx_browser(app::App& app) {
    if (!ImGui::Begin(panel_title("FX Browser"), &show_fx_browser_)) {
        ImGui::End();
        return;
    }
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::InputTextWithHint("##fxsearch", tr("search effects, tags..."), &fx_search_);
    const char* specials[] = {"All", "Favourites", "Recent", "Presets"};
    if (ImGui::GetContentRegionAvail().x < theme::kFxBrowserNarrow) {
        // narrow pane (Arena-style browser column): categories in a combo above the list
        ImGui::SetNextItemWidth(-FLT_MIN);
        if (ImGui::BeginCombo("##fxcat", fx_category_.c_str())) {
            for (const char* s : specials)
                if (ImGui::Selectable(s, fx_category_ == s)) fx_category_ = s;
            ImGui::Separator();
            for (const char* c : kFxCategories)
                if (ImGui::Selectable(c, fx_category_ == c)) fx_category_ = c;
            ImGui::EndCombo();
        }
    } else {
        ImGui::BeginChild("cats", ImVec2(theme::kFxCategoryWidth, 0), ImGuiChildFlags_Borders);
        for (const char* s : specials)
            if (ImGui::Selectable(s, fx_category_ == s)) fx_category_ = s;
        ImGui::Separator();
        for (const char* c : kFxCategories)
            if (ImGui::Selectable(c, fx_category_ == c)) fx_category_ = c;
        ImGui::EndChild();
        ImGui::SameLine();
    }
    ImGui::BeginChild("list", ImVec2(0, 0), ImGuiChildFlags_Borders);
    const doc::ObjectId target = fx_target(app);

    if (fx_category_ == "Presets") {
        if (fx_presets_.empty()) ImGui::TextDisabled(tr("No presets yet. Use \"Save as preset\" in the FX Chain panel."));
        for (std::size_t i = 0; i < fx_presets_.size(); ++i) {
            const FxPreset& p = fx_presets_[i];
            if (!fx_search_.empty() && !contains_ci(p.name, fx_search_)) continue;
            ImGui::PushID(static_cast<int>(i));
            const std::string label = p.name + "  (" + std::to_string(p.chain.nodes.size()) + " effects)";
            if (ImGui::Selectable(label.c_str(), false, ImGuiSelectableFlags_AllowDoubleClick) && ImGui::IsMouseDoubleClicked(0))
                insert_into_chain(app, target, 1 << 20, p.chain, "Add preset " + p.name);
            if (ImGui::BeginDragDropSource()) {
                const int idx = static_cast<int>(i);
                ImGui::SetDragDropPayload("VJ_FX_PRESET", &idx, sizeof(idx));
                ImGui::TextUnformatted(p.name.c_str());
                ImGui::EndDragDropSource();
            }
            ImGui::PopID();
        }
        ImGui::EndChild();
        ImGui::End();
        return;
    }

    std::vector<const graph::NodeTypeDesc*> list;
    if (fx_category_ == "Recent") {
        for (const std::string& r : fx_recent_)
            if (const graph::NodeTypeDesc* t = app.registry().find(r)) list.push_back(t);
    } else {
        for (const graph::NodeTypeDesc& t : app.registry().types()) {
            if (t.meta.internal || !is_fx_category(t.category) || t.kind != graph::NodeKind::Shader) continue;
            if (fx_category_ == "Favourites" && !fx_favorites_.count(t.type)) continue;
            if (fx_category_ != "All" && fx_category_ != "Favourites" && t.category != fx_category_) continue;
            list.push_back(&t);
        }
        std::sort(list.begin(), list.end(), [](auto* a, auto* b) { return a->category != b->category ? a->category < b->category : a->name < b->name; });
    }
    for (const graph::NodeTypeDesc* t : list) {
        bool match = contains_ci(t->name, fx_search_) || contains_ci(t->category, fx_search_) || contains_ci(t->meta.description, fx_search_);
        for (const std::string& tag : t->meta.tags) match |= contains_ci(tag, fx_search_);
        if (!match) continue;
        ImGui::PushID(t->type.c_str());
        bool fav = fx_favorites_.count(t->type) > 0;
        if (ImGui::SmallButton(fav ? "*" : ".")) {
            if (fav) fx_favorites_.erase(t->type);
            else fx_favorites_.insert(t->type);
            save_fx_prefs();
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip(fav ? tr("Remove from favourites") : tr("Add to favourites"));
        ImGui::SameLine();
        const std::string label = t->name + (t->meta.flash ? "  [flash]" : "");
        if (ImGui::Selectable(label.c_str(), false, ImGuiSelectableFlags_AllowDoubleClick) && ImGui::IsMouseDoubleClicked(0))
            add_effect(app, target, 1 << 20, t->type);
        if (ImGui::BeginPopupContextItem("fx_key_ctx")) {
            if (ImGui::MenuItem(tr("Add to the chain"))) add_effect(app, target, 1 << 20, t->type);
            new_effect_key_items(target, t->type, t->name);
            ImGui::EndPopup();
        }
        if (ImGui::BeginItemTooltip()) {
            ImGui::TextUnformatted(t->name.c_str());
            ImGui::TextDisabled(tr("%s"), t->category.c_str());
            if (!t->meta.description.empty()) {
                ImGui::PushTextWrapPos(320);
                ImGui::TextUnformatted(t->meta.description.c_str());
                ImGui::PopTextWrapPos();
            }
            std::string tags;
            for (const std::string& tag : t->meta.tags) tags += (tags.empty() ? "" : ", ") + tag;
            if (!tags.empty()) ImGui::TextDisabled(tr("tags: %s"), tags.c_str());
            if (t->meta.flash) ImGui::TextColored(theme::c().warning_text, tr("Can flash rapidly (see the flash guard)"));
            ImGui::TextDisabled(tr("double-click: add to the FX Chain target; drag: onto a layer, the chain, Program or a graph link"));
            ImGui::EndTooltip();
        }
        if (ImGui::BeginDragDropSource()) {
            ImGui::SetDragDropPayload("VJ_FX_TYPE", t->type.c_str(), t->type.size() + 1);
            ImGui::TextUnformatted(t->name.c_str());
            ImGui::EndDragDropSource();
        }
        ImGui::SameLine();
        ImGui::TextDisabled(tr("%s"), t->category.c_str());
        ImGui::PopID();
    }
    ImGui::EndChild();
    ImGui::End();
}

// Accepts an effect or preset dropped on the last item; inserts it into `host`'s chain at `index`.
void Gui::accept_fx_drop(app::App& app, doc::ObjectId host, int index) {
    if (!ImGui::BeginDragDropTarget()) return;
    if (const ImGuiPayload* p = ImGui::AcceptDragDropPayload("VJ_FX_TYPE")) add_effect(app, host, index, static_cast<const char*>(p->Data));
    if (const ImGuiPayload* p = ImGui::AcceptDragDropPayload("VJ_FX_PRESET")) {
        int i = 0;
        std::memcpy(&i, p->Data, sizeof(i));
        if (i >= 0 && i < static_cast<int>(fx_presets_.size()))
            insert_into_chain(app, host, index, fx_presets_[static_cast<std::size_t>(i)].chain, "Add preset " + fx_presets_[static_cast<std::size_t>(i)].name);
    }
    ImGui::EndDragDropTarget();
}

void Gui::fx_chain(app::App& app) {
    if (!ImGui::Begin(panel_title("FX Chain"), &show_fx_chain_)) {
        ImGui::End();
        return;
    }
    const doc::Document& d = app.doc();
    const doc::ObjectId target = fx_target(app);
    const std::vector<LayerInfo> rows = layer_infos(d);
    std::string current = "(nothing)";
    doc::ObjectId output;
    for (const doc::Node& n : d.nodes)
        if (n.type == graph::kOutputType) output = n.id;
    if (target == output && output.valid()) current = "Program (before Output)";
    for (const LayerInfo& l : rows)
        if (l.deck->id == target) current = layer_name(l);
    ImGui::SetNextItemWidth(200);
    if (ImGui::BeginCombo("##fxtarget", current.c_str())) {
        for (const LayerInfo& l : rows) {
            ImGui::PushID(static_cast<int>(l.deck->id.value & 0x7fffffff));
            if (ImGui::Selectable(layer_name(l).c_str(), l.deck->id == target)) fx_target_ = l.deck->id;
            ImGui::PopID();
        }
        if (output.valid() && ImGui::Selectable(tr("Program (before Output)"), target == output)) fx_target_ = output;
        if (const doc::Node* sel = d.find_node(selected_); sel && sel->type != graph::kOutputType && !is_effect(app, *sel)) {
            const std::string s = "Selected node: " + (sel->label.empty() ? sel->type : sel->label);
            if (ImGui::Selectable(s.c_str(), target == sel->id)) fx_target_ = sel->id;
        }
        ImGui::EndCombo();
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip(tr("Whose effects are shown: a layer, the program, or the selected source node"));
    const Chain c = compute_chain(app, target);
    // Header buttons wrap to the next line in a narrow pane instead of being cut off.
    auto same_line_if_fits = [](const char* label) {
        const ImGuiStyle& st = ImGui::GetStyle();
        const float w = ImGui::CalcTextSize(label).x + st.FramePadding.x * 2.0f + st.ItemSpacing.x;
        ImGui::SameLine();
        if (ImGui::GetContentRegionAvail().x < w) ImGui::NewLine();
    };
    same_line_if_fits("0.50");
    ImGui::SetNextItemWidth(70);
    fine_drag("##rndamt", &fx_random_amount_, 1, 0.0f, 1.0f);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip(tr("Randomise amount (0 = no change, 1 = anywhere in range)"));
    same_line_if_fits("Randomise all");
    if (ImGui::Button(tr("Randomise all")))
        for (doc::ObjectId id : c.nodes)
            if (const doc::Node* n = d.find_node(id)) randomize_node(app, *n);
    same_line_if_fits("Bypass all");
    if (ImGui::Button(tr("Bypass all")) && !c.nodes.empty()) {
        bool any_on = false;
        for (doc::ObjectId id : c.nodes)
            if (const doc::Node* n = d.find_node(id)) any_on |= !n->bypass;
        app.session().submit(doc::set_bypass_many(c.nodes, any_on));
    }
    same_line_if_fits("Save as preset");
    if (ImGui::Button(tr("Save as preset")) && !c.nodes.empty()) ImGui::OpenPopup(tr("save_preset"));
    if (ImGui::BeginPopup(tr("save_preset"))) {
        ImGui::SetNextItemWidth(200);
        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
        if (ImGui::InputTextWithHint("##pname", "preset name, then Enter", &fx_preset_name_, ImGuiInputTextFlags_EnterReturnsTrue) && !fx_preset_name_.empty() &&
            !fx_preset_dir_.empty()) {
            doc::Fragment f = doc::extract_fragment(d, c.nodes);
            const std::string json = doc::fragment_to_json(f);
            const std::u8string n8(fx_preset_name_.begin(), fx_preset_name_.end());
            services_.write_file((fx_preset_dir_ / (n8 + u8".vjfx")).wstring(), json);
            std::erase_if(fx_presets_, [&](const FxPreset& p) { return p.name == fx_preset_name_; });
            fx_presets_.push_back({fx_preset_name_, std::move(f)});
            fx_preset_name_.clear();
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    same_line_if_fits("Copy");
    if (ImGui::Button(tr("Copy"))) copy_chain(app, target);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip(tr("Copy this FX chain (Ctrl+C). Paste it on any layer or the program."));
    same_line_if_fits("Paste");
    if (ImGui::Button(tr("Paste"))) ImGui::OpenPopup(tr("paste_menu"));
    if (ImGui::IsItemHovered()) ImGui::SetTooltip(tr("Paste copied effects: Ctrl+V appends, Ctrl+Shift+V replaces this chain"));
    if (ImGui::BeginPopup(tr("paste_menu"))) {
        chain_clipboard_menu(app, target, 1 << 20);
        ImGui::EndPopup();
    }
    if (ImGui::GetTime() - fx_note_time_ < 2.5 && !fx_note_.empty()) {
        same_line_if_fits(fx_note_.c_str());
        ImGui::TextDisabled(tr("%s"), fx_note_.c_str());
    }
    // keyboard: while the FX Chain has focus
    if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && !ImGui::GetIO().WantTextInput && ImGui::GetIO().KeyCtrl) {
        if (ImGui::IsKeyPressed(ImGuiKey_C, false)) copy_chain(app, target);
        if (ImGui::IsKeyPressed(ImGuiKey_V, false)) paste_chain(app, target, 1 << 20, ImGui::GetIO().KeyShift);
    }
    // Macros (MOD-2): manual knobs; right-click any parameter > Map to modulator to drive it.
    {
        int count = 0;
        for (const doc::Modulator& m : d.modulators) {
            if (m.type != "macro") continue;
            ImGui::PushID(static_cast<int>(m.id.value & 0x7fffffff));
            if (count++ % 4 != 0) ImGui::SameLine();
            float v = 0.0f;
            if (auto it = m.params.find("value"); it != m.params.end() && !it->second.is_string) v = it->second.v[0];
            ImGui::SetNextItemWidth(theme::kMacroKnobWidth);
            if (ImGui::SliderFloat("##macro", &v, 0.0f, 1.0f, (m.label + " %.2f").c_str()))
                app.session().submit(doc::set_modulator_param(m.id, "value", doc::Value::number(v), gesture_));
            if (ImGui::IsItemActivated()) gesture_ = ++gesture_counter_;
            if (ImGui::IsItemHovered()) {
                int n = 0;
                for (const doc::Mapping& mp : d.mappings) n += mp.source == m.id ? 1 : 0;
                ImGui::SetTooltip(tr("%s: drives %d parameter(s).\nRight-click any parameter > Map to modulator > %s"), m.label.c_str(), n, m.label.c_str());
            }
            ImGui::PopID();
        }
        if (count % 4 != 0) ImGui::SameLine();
        if (ImGui::SmallButton(tr("+ Macro"))) {
            const doc::ObjectId id = doc::ObjectId::generate();
            int macros = 0;
            for (const doc::Modulator& m : d.modulators) macros += m.type == "macro" ? 1 : 0;
            app.session().submit(doc::add_modulator(id, "macro"));
            app.session().submit(doc::set_modulator_param(id, "label", doc::Value::string(std::format("Macro {}", macros + 1))));
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip(tr("Add a macro knob. Map it to parameters with right-click > Map to modulator."));
    }
    ImGui::Separator();

    if (!target.valid()) {
        ImGui::TextDisabled(tr("No layer or output to add effects to yet."));
        ImGui::End();
        return;
    }
    ImGui::BeginChild("chain", ImVec2(0, 0));
    // drop zone before the first effect
    ImGui::Selectable(c.nodes.empty() ? "Drop effects here (or double-click one in the FX Browser)" : "-- top --", false, ImGuiSelectableFlags_Disabled);
    accept_fx_drop(app, target, 0);
    for (std::size_t k = 0; k < c.nodes.size(); ++k) {
        const doc::Node* n = d.find_node(c.nodes[k]);
        if (!n) continue;
        const graph::NodeTypeDesc* t = app.registry().find(n->type);
        ImGui::PushID(static_cast<int>(n->id.value & 0x7fffffff));
        bool on = !n->bypass;
        if (ImGui::Checkbox("##on", &on)) app.session().submit(doc::set_bypass(n->id, !on));
        if (ImGui::IsItemHovered()) ImGui::SetTooltip(tr("on / bypass"));
        ImGui::SameLine();
        const engine::NodeRuntime* rt = app.runtime().node(n->id);
        std::string title = (n->label.empty() ? (t ? t->name : n->type) : n->label);
        if (rt && rt->skipped) title += "  (idle)";
        if (rt && !rt->error.empty()) title += "  (error)";
        title += "###hdr";
        const bool open = ImGui::CollapsingHeader(title.c_str(), ImGuiTreeNodeFlags_AllowOverlap | (k + 1 == c.nodes.size() ? ImGuiTreeNodeFlags_DefaultOpen : 0));
        if (ImGui::IsItemClicked()) selected_ = n->id;
        accept_fx_drop(app, target, static_cast<int>(k) + 1);
        if (ImGui::BeginDragDropSource()) { // drag within the chain to reorder by one step at a time
            const int from = static_cast<int>(k);
            ImGui::SetDragDropPayload("VJ_FX_MOVE", &from, sizeof(from));
            ImGui::TextUnformatted(title.c_str());
            ImGui::EndDragDropSource();
        }
        if (ImGui::BeginDragDropTarget()) {
            if (const ImGuiPayload* p = ImGui::AcceptDragDropPayload("VJ_FX_MOVE")) {
                int from = 0;
                std::memcpy(&from, p->Data, sizeof(from));
                if (from + 1 == static_cast<int>(k) || from == static_cast<int>(k) + 1) {
                    const std::size_t a = static_cast<std::size_t>(std::min(from, static_cast<int>(k)));
                    if (const doc::Node* an = d.find_node(c.nodes[a])) app.session().submit(doc::swap_adjacent(an->id, chain_input(app, *an), c.nodes[a + 1]));
                }
            }
            ImGui::EndDragDropTarget();
        }
        // right-click the effect header (after its drag source / target, which need it as last item)
        if (ImGui::BeginPopupContextItem("fx_row_ctx")) {
            if (ImGui::MenuItem(tr("Copy this effect"))) copy_chain(app, target, static_cast<int>(k));
            effect_key_items(n->id, n->label.empty() ? (t ? t->name : n->type) : n->label);
            ImGui::Separator();
            chain_clipboard_menu(app, target, static_cast<int>(k) + 1);
            ImGui::EndPopup();
        }
        const float bw = ImGui::GetFrameHeight();
        ImGui::SameLine(ImGui::GetContentRegionMax().x - bw * 5 - 16);
        // Solo: hear (see) only this effect; the others are bypassed. Click again to restore.
        const bool soloed = solo_node_ == n->id;
        if (soloed) ImGui::PushStyleColor(ImGuiCol_Button, theme::c().solo_button);
        if (ImGui::SmallButton(tr("S"))) {
            if (!solo_saved_.empty()) { // undo the current solo first
                std::vector<doc::ObjectId> was_on, was_off;
                for (const auto& [id, bypass] : solo_saved_) (bypass ? was_off : was_on).push_back(id);
                if (!was_on.empty()) app.session().submit(doc::set_bypass_many(was_on, false));
                if (!was_off.empty()) app.session().submit(doc::set_bypass_many(was_off, true));
                solo_saved_.clear();
            }
            if (soloed) {
                solo_node_ = {};
            } else {
                std::vector<doc::ObjectId> others;
                for (doc::ObjectId id : c.nodes) {
                    if (const doc::Node* o = d.find_node(id)) solo_saved_.push_back({id, o->bypass});
                    if (id != n->id) others.push_back(id);
                }
                if (!others.empty()) app.session().submit(doc::set_bypass_many(others, true));
                app.session().submit(doc::set_bypass(n->id, false));
                solo_node_ = n->id;
            }
        }
        if (soloed) ImGui::PopStyleColor();
        if (ImGui::IsItemHovered()) ImGui::SetTooltip(soloed ? tr("Solo on: click to restore the other effects") : tr("Solo: bypass every other effect in this chain"));
        ImGui::SameLine();
        if (ImGui::SmallButton("^") && k > 0) {
            if (const doc::Node* prev = d.find_node(c.nodes[k - 1])) app.session().submit(doc::swap_adjacent(prev->id, chain_input(app, *prev), n->id));
        }
        ImGui::SameLine();
        if (ImGui::SmallButton(tr("v")) && k + 1 < c.nodes.size()) app.session().submit(doc::swap_adjacent(n->id, chain_input(app, *n), c.nodes[k + 1]));
        ImGui::SameLine();
        if (ImGui::SmallButton("?")) randomize_node(app, *n);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip(tr("Randomise"));
        ImGui::SameLine();
        if (ImGui::SmallButton(tr("x"))) app.session().submit(doc::dissolve_node(n->id));
        if (ImGui::IsItemHovered()) ImGui::SetTooltip(tr("Remove (reconnects around it)"));
        if (open && t) {
            ImGui::Indent();
            ImGui::PushItemWidth(-120);
            for (const graph::ParamDef& p : params_for(app, *n)) param_widget(app, *n, p);
            ImGui::PopItemWidth();
            ImGui::Unindent();
        }
        ImGui::PopID();
    }
    ImGui::Dummy(ImVec2(ImGui::GetContentRegionAvail().x, std::max(40.0f, ImGui::GetContentRegionAvail().y)));
    accept_fx_drop(app, target, 1 << 20);
    ImGui::EndChild();
    ImGui::End();
}

} // namespace vjjjj::shell
