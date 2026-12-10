// Workspaces (WORKSPACE_SYSTEM.md): one dockspace under the global bar, presets built in code,
// layouts kept per user in %LOCALAPPDATA%\VJJJJ\workspaces. Switching only changes GUI layout;
// the graph, decks and outputs keep running.
#include "gui_common.hpp"

#include <imgui_internal.h> // DockBuilder API

#include <cstdlib>
#include <fstream>
#include <sstream>

namespace vjjjj::shell {

namespace {
constexpr int kLayoutVersion = 4; // bump when a preset gains or loses panels or is rearranged
constexpr ImGuiID kDockId = 0x564A4A44; // "VJJD": fixed so saved layouts find the dockspace

std::filesystem::path workspace_dir() {
    wchar_t* base = nullptr;
    std::size_t len = 0;
    std::filesystem::path dir;
    // VJJJJ_WORKSPACE_DIR overrides the location (automated GUI tests must not touch user layouts).
    if (_wdupenv_s(&base, &len, L"VJJJJ_WORKSPACE_DIR") == 0 && base) {
        dir = base;
    } else if (std::free(base), base = nullptr; _wdupenv_s(&base, &len, L"LOCALAPPDATA") == 0 && base) {
        dir = std::filesystem::path(base) / L"VJJJJ" / L"workspaces";
    }
    std::free(base);
    return dir;
}

std::string read_text(const std::filesystem::path& p) {
    std::ifstream f(p, std::ios::binary);
    std::ostringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

std::filesystem::path slot_file(const std::filesystem::path& dir, const std::string& name, bool custom) {
    std::u8string n(name.begin(), name.end());
    if (!custom) {
        for (char8_t& c : n) c = static_cast<char8_t>(std::tolower(static_cast<unsigned char>(c)));
        return dir / (n + u8".ini");
    }
    for (char8_t& c : n)
        if (c == u8'/' || c == u8'\\' || c == u8':' || c == u8'*' || c == u8'?' || c == u8'"' || c == u8'<' || c == u8'>' || c == u8'|') c = u8'_';
    return dir / (u8"custom-" + n + u8".ini");
}
} // namespace

const std::vector<Gui::PanelEntry>& Gui::panels() {
    static const std::vector<PanelEntry> list = {
        {"Program", &Gui::show_program_},     {"Preview", &Gui::show_preview_},   {"Layers", &Gui::show_layers_},
        {"Media Bin", &Gui::show_bin_},       {"Graph", &Gui::show_graph_},       {"Inspector", &Gui::show_inspector_},
        {"Modulators", &Gui::show_modulators_}, {"Timeline", &Gui::show_timeline_}, {"Cues", &Gui::show_cues_},
        {"Monitor", &Gui::show_monitor_},     {"Project settings", &Gui::show_settings_}, {"Log", &Gui::show_log_},
        {"Shortcuts", &Gui::show_help_},       {"FX Browser", &Gui::show_fx_browser_}, {"FX Chain", &Gui::show_fx_chain_}, {"Glitch Sequencer", &Gui::show_sequencer_},
        {"Theme", &Gui::show_theme_},         {"Beat Barrage", &Gui::show_game_},
        {"Signal Maze", &Gui::show_maze_},
        {"Music", &Gui::show_music_},
        {"Keyboard", &Gui::show_keyboard_},
        {"Sections", &Gui::show_sections_},
    };
    return list;
}

const std::vector<Gui::PresetInfo>& Gui::presets() {
    // F-keys are fixed per preset (F3 = FX LAB and F5 = 3D SPACE once those panels exist).
    static const std::vector<PresetInfo> list = {
        {"LIVE", ImGuiKey_F1, Preset::Live}, {"CREATION", ImGuiKey_F2, Preset::Creation}, {"FX LAB", ImGuiKey_F3, Preset::FxLab},
        {"NODE", ImGuiKey_F4, Preset::Node}};
    return list;
}

// Panel visibility is stored inside the ImGui settings text, so a layout restores which panels
// are open together with where they are docked.
void Gui::register_workspace_handler() {
    ImGuiSettingsHandler h;
    h.TypeName = "VJJJJPanels";
    h.TypeHash = ImHashStr("VJJJJPanels");
    h.UserData = this;
    h.ReadOpenFn = [](ImGuiContext*, ImGuiSettingsHandler*, const char* name) -> void* { return std::strcmp(name, "Open") == 0 ? (void*)1 : nullptr; };
    h.ReadLineFn = [](ImGuiContext*, ImGuiSettingsHandler* handler, void*, const char* line) {
        auto* self = static_cast<Gui*>(handler->UserData);
        const char* eq = std::strchr(line, '=');
        if (!eq) return;
        const std::string key(line, eq);
        for (const PanelEntry& p : panels())
            if (key == p.name) self->*(p.flag) = eq[1] == '1';
    };
    h.WriteAllFn = [](ImGuiContext*, ImGuiSettingsHandler* handler, ImGuiTextBuffer* buf) {
        auto* self = static_cast<Gui*>(handler->UserData);
        buf->appendf("[%s][Open]\n", handler->TypeName);
        buf->appendf("LayoutVersion=%d\n", kLayoutVersion);
        for (const PanelEntry& p : panels()) buf->appendf("%s=%d\n", p.name, self->*(p.flag) ? 1 : 0);
        buf->append("\n");
    };
    ImGui::AddSettingsHandler(&h);
}

void Gui::load_workspaces() {
    workspace_dir_ = workspace_dir();
    // Layouts saved before ADR-041 name the panel windows without "###" (i18n::migrate_layout).
    std::vector<const char*> names;
    for (const PanelEntry& p : panels()) names.push_back(p.name);
    auto migrate = [&](std::string ini) { return i18n::migrate_layout(std::move(ini), names); };
    slots_.clear();
    customs_.clear();
    std::error_code ec;
    if (!workspace_dir_.empty() && std::filesystem::is_directory(workspace_dir_, ec)) {
        // A preset layout saved by an older build is dropped when the preset gained panels.
        const std::string version_tag = "LayoutVersion=" + std::to_string(kLayoutVersion);
        for (const PresetInfo& p : presets()) {
            const auto f = slot_file(workspace_dir_, p.name, false);
            if (!std::filesystem::exists(f, ec)) continue;
            std::string text = read_text(f);
            // A preset layout without dock nodes is broken (every panel floating on top of the
            // others): rebuild the preset instead of loading it.
            if (text.find(version_tag) != std::string::npos && layout_is_docked(text)) slots_[p.name] = migrate(std::move(text));
        }
        for (const auto& e : std::filesystem::directory_iterator(workspace_dir_, ec)) {
            const std::u8string stem = e.path().stem().u8string();
            if (e.path().extension() != L".ini" || stem.rfind(u8"custom-", 0) != 0) continue;
            const std::string name(stem.begin() + 7, stem.end());
            customs_.push_back(name);
            slots_[name] = migrate(read_text(e.path()));
        }
        std::sort(customs_.begin(), customs_.end());
        const std::string last = read_text(workspace_dir_ / L"last.txt");
        if (slots_.count(last)) workspace_ = last;
    }
    if (auto it = slots_.find(workspace_); it != slots_.end()) {
        ImGui::LoadIniSettingsFromMemory(it->second.data(), it->second.size());
    } else {
        rebuild_preset_ = true; // first start (or no saved layout): build the preset
    }
}

bool Gui::layout_is_docked(const std::string& ini) { return ini.find("DockNode") != std::string::npos; }

bool Gui::is_preset(const std::string& name) {
    for (const PresetInfo& p : presets())
        if (name == p.name) return true;
    return false;
}

void Gui::store_workspace(bool to_disk) {
    std::size_t size = 0;
    const char* ini = ImGui::SaveIniSettingsToMemory(&size);
    std::string text(ini, size);
    ImGui::GetIO().WantSaveIniSettings = false;
    if (!layout_is_docked(text)) {
        // Never keep a layout whose dock tree is gone: the next start would show every panel
        // floating. Rebuild the preset (or LIVE for a custom workspace) instead.
        core::log(core::LogLevel::Warning, "workspace '{}' lost its dock layout; rebuilding it", workspace_);
        slots_.erase(workspace_);
        rebuild_preset_ = true;
        return;
    }
    slots_[workspace_] = text;
    if (!to_disk || workspace_dir_.empty()) return;
    services_.write_file(slot_file(workspace_dir_, workspace_, !is_preset(workspace_)).wstring(), std::move(text));
    services_.write_file((workspace_dir_ / L"last.txt").wstring(), workspace_);
}

void Gui::switch_workspace(const std::string& name) {
    if (name == workspace_ && !rebuild_preset_) return;
    store_workspace(true);
    pending_workspace_ = name;
}

// Called between frames (before NewFrame): ImGui applies loaded docking settings there.
void Gui::apply_pending_workspace() {
    if (pending_workspace_.empty()) return;
    workspace_ = std::move(pending_workspace_);
    pending_workspace_.clear();
    if (auto it = slots_.find(workspace_); it != slots_.end()) {
        ImGui::LoadIniSettingsFromMemory(it->second.data(), it->second.size());
        was_open_.clear();
    } else {
        rebuild_preset_ = true;
    }
    if (!workspace_dir_.empty()) services_.write_file((workspace_dir_ / L"last.txt").wstring(), workspace_);
}

void Gui::build_preset(Preset preset) {
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::DockBuilderRemoveNode(kDockId);
    ImGui::DockBuilderAddNode(kDockId, ImGuiDockNodeFlags_DockSpace);
    ImGui::DockBuilderSetNodeSize(kDockId, vp->WorkSize);
    for (const PanelEntry& p : panels()) this->*(p.flag) = false;
    auto dock = [&](const char* panel, ImGuiID node) {
        ImGui::DockBuilderDockWindow(i18n::panel_window(panel).c_str(), node);
        for (const PanelEntry& p : panels())
            if (std::strcmp(p.name, panel) == 0) this->*(p.flag) = true;
    };
    auto split = [](ImGuiID node, ImGuiDir dir, float ratio, ImGuiID* rest) { return ImGui::DockBuilderSplitNode(node, dir, ratio, nullptr, rest); };
    ImGuiID rest = kDockId;
    switch (preset) {
    case Preset::Live: {
        // Resolume Arena / VDMX: the clip grid and layer strips across the top with the output on
        // the right; the selected layer's effects, the sequencer and the effect browser along the
        // bottom with the preview monitor on the left. Every panel has its own pane (no tabs).
        ImGuiID top = 0;
        const ImGuiID bottom = ImGui::DockBuilderSplitNode(kDockId, ImGuiDir_Down, 0.48f, nullptr, &top);
        ImGuiID top_rest = 0;
        const ImGuiID layers = ImGui::DockBuilderSplitNode(top, ImGuiDir_Left, 0.20f, nullptr, &top_rest);
        ImGuiID bin = 0;
        const ImGuiID out_col = ImGui::DockBuilderSplitNode(top_rest, ImGuiDir_Right, 0.38f, nullptr, &bin);
        ImGuiID cues = 0;
        const ImGuiID program = ImGui::DockBuilderSplitNode(out_col, ImGuiDir_Up, 0.74f, nullptr, &cues);
        ImGuiID b_rest = 0;
        const ImGuiID mon_col = ImGui::DockBuilderSplitNode(bottom, ImGuiDir_Left, 0.20f, nullptr, &b_rest);
        ImGuiID inspector = 0;
        const ImGuiID preview = ImGui::DockBuilderSplitNode(mon_col, ImGuiDir_Up, 0.56f, nullptr, &inspector);
        ImGuiID b_mid = 0;
        const ImGuiID browser = ImGui::DockBuilderSplitNode(b_rest, ImGuiDir_Right, 0.22f, nullptr, &b_mid);
        ImGuiID seq = 0;
        const ImGuiID chain = ImGui::DockBuilderSplitNode(b_mid, ImGuiDir_Left, 0.42f, nullptr, &seq);
        dock("Layers", layers);
        dock("Media Bin", bin);
        dock("Program", program);
        dock("Cues", cues);
        dock("Preview", preview);
        dock("Inspector", inspector);
        dock("FX Chain", chain);
        dock("Glitch Sequencer", seq);
        dock("FX Browser", browser);
        break;
    }
    case Preset::Creation: {
        const ImGuiID right = split(kDockId, ImGuiDir_Right, 0.34f, &rest);
        ImGuiID graph = 0;
        const ImGuiID bottom = ImGui::DockBuilderSplitNode(rest, ImGuiDir_Down, 0.30f, nullptr, &graph);
        ImGuiID r2 = 0;
        const ImGuiID program = ImGui::DockBuilderSplitNode(right, ImGuiDir_Up, 0.30f, nullptr, &r2);
        ImGuiID r3 = 0;
        const ImGuiID preview = ImGui::DockBuilderSplitNode(r2, ImGuiDir_Up, 0.40f, nullptr, &r3);
        ImGuiID timeline = 0;
        const ImGuiID mods = ImGui::DockBuilderSplitNode(bottom, ImGuiDir_Right, 0.40f, nullptr, &timeline);
        dock("Graph", graph);
        dock("Timeline", timeline);
        dock("Modulators", mods);
        dock("Program", program);
        dock("Preview", preview);
        dock("Inspector", r3);
        break;
    }
    case Preset::FxLab: {
        ImGuiID rest2 = 0;
        const ImGuiID browser = ImGui::DockBuilderSplitNode(kDockId, ImGuiDir_Left, 0.22f, nullptr, &rest2);
        ImGuiID top = 0;
        const ImGuiID bottom = ImGui::DockBuilderSplitNode(rest2, ImGuiDir_Down, 0.26f, nullptr, &top);
        ImGuiID center = 0;
        const ImGuiID right = ImGui::DockBuilderSplitNode(top, ImGuiDir_Right, 0.40f, nullptr, &center);
        ImGuiID chain = 0;
        const ImGuiID preview = ImGui::DockBuilderSplitNode(center, ImGuiDir_Up, 0.45f, nullptr, &chain);
        ImGuiID inspector = 0;
        const ImGuiID program = ImGui::DockBuilderSplitNode(right, ImGuiDir_Up, 0.45f, nullptr, &inspector);
        dock("FX Browser", browser);
        dock("Preview", preview);
        dock("FX Chain", chain);
        dock("Program", program);
        dock("Inspector", inspector);
        ImGuiID mods = 0;
        const ImGuiID seq = ImGui::DockBuilderSplitNode(bottom, ImGuiDir_Left, 0.62f, nullptr, &mods);
        dock("Glitch Sequencer", seq);
        dock("Modulators", mods);
        break;
    }
    case Preset::Node: {
        const ImGuiID right = split(kDockId, ImGuiDir_Right, 0.28f, &rest);
        ImGuiID graph = 0;
        const ImGuiID log = ImGui::DockBuilderSplitNode(rest, ImGuiDir_Down, 0.18f, nullptr, &graph);
        ImGuiID r2 = 0;
        const ImGuiID preview = ImGui::DockBuilderSplitNode(right, ImGuiDir_Up, 0.32f, nullptr, &r2);
        ImGuiID mods = 0;
        const ImGuiID inspector = ImGui::DockBuilderSplitNode(r2, ImGuiDir_Up, 0.62f, nullptr, &mods);
        dock("Graph", graph);
        dock("Log", log);
        dock("Preview", preview);
        dock("Inspector", inspector);
        dock("Modulators", mods);
        break;
    }
    }
    ImGui::DockBuilderFinish(kDockId);
    was_open_.clear(); // the preset decided which panels are open
}

// Inside the frame, right after the global bar: rebuild a preset if asked, then the dockspace.
void Gui::dockspace() {
    if (rebuild_preset_) {
        rebuild_preset_ = false;
        Preset p = Preset::Live;
        for (const PresetInfo& info : presets())
            if (info.name == workspace_) p = info.preset;
        if (!is_preset(workspace_)) workspace_ = "LIVE";
        build_preset(p);
        store_workspace(true);
    }
    dock_opened_panels();
    ImGui::DockSpaceOverViewport(kDockId, ImGui::GetMainViewport(), ImGuiDockNodeFlags_PassthruCentralNode);
    // Keep the per-user layout file current (ImGui flags changes; write at most every 2 s).
    const double now = ImGui::GetTime();
    if (ImGui::GetIO().WantSaveIniSettings && now - last_layout_save_ > 2.0) {
        last_layout_save_ = now;
        store_workspace(true);
    }
}

// A panel opened from the View or Workspace menu (or by a button) that has no place in the current
// layout gets its own pane next to a related panel instead of floating over the others.
void Gui::dock_opened_panels() {
    const auto& list = panels();
    if (was_open_.size() != list.size()) {
        was_open_.assign(list.size(), 0);
        for (std::size_t i = 0; i < list.size(); ++i) was_open_[i] = this->*(list[i].flag) ? 1 : 0;
        return;
    }
    // Where each panel goes when opened: the first visible docked panel of its list.
    static const std::unordered_map<std::string, std::vector<const char*>> homes = {
        {"Graph", {"Media Bin", "FX Chain", "Program"}},
        {"Inspector", {"FX Chain", "Preview", "Program"}},
        {"Modulators", {"Inspector", "FX Chain", "Program"}},
        {"Timeline", {"Media Bin", "FX Chain", "Graph"}},
        {"Cues", {"Program", "Inspector"}},
        {"Monitor", {"Program", "Preview"}},
        {"Project settings", {"Inspector", "Program"}},
        {"Log", {"Media Bin", "Graph", "FX Chain"}},
        {"Shortcuts", {"Inspector", "Program"}},
        {"FX Browser", {"Media Bin", "FX Chain", "Graph"}},
        {"FX Chain", {"Inspector", "Preview", "Graph"}},
        {"Glitch Sequencer", {"FX Chain", "Media Bin", "Graph"}},
        {"Layers", {"Media Bin", "Preview", "Graph"}},
        {"Media Bin", {"Layers", "FX Chain", "Graph"}},
        {"Preview", {"Program", "Inspector", "Graph"}},
        {"Program", {"Preview", "Inspector", "Graph"}},
        {"Theme", {"Media Bin", "Graph", "Program"}},
        {"Beat Barrage", {"Media Bin", "Graph", "Program"}},
        {"Signal Maze", {"Media Bin", "Graph", "Program"}},
        {"Music", {"Media Bin", "Inspector", "Program"}},
        {"Keyboard", {"Media Bin", "Timeline", "Program"}},
        {"Sections", {"Glitch Sequencer", "Timeline", "Cues"}},
    };
    bool changed = false;
    for (std::size_t i = 0; i < list.size(); ++i) {
        const bool open = this->*(list[i].flag);
        const bool opened = open && !was_open_[i];
        was_open_[i] = open ? 1 : 0;
        if (!opened) continue;
        ImGuiID dock_id = 0;
        const std::string win = i18n::panel_window(list[i].name);
        if (ImGuiWindow* w = ImGui::FindWindowByName(win.c_str())) dock_id = w->DockId;
        else if (ImGuiWindowSettings* ws = ImGui::FindWindowSettingsByID(ImHashStr(win.c_str()))) dock_id = ws->DockId;
        if (dock_id && ImGui::DockBuilderGetNode(dock_id)) continue; // already has a place
        ImGuiDockNode* target = nullptr;
        if (auto it = homes.find(list[i].name); it != homes.end())
            for (const char* home : it->second) {
                ImGuiWindow* hw = ImGui::FindWindowByName(i18n::panel_window(home).c_str());
                if (hw && hw->WasActive && hw->DockNode && hw->DockNode->IsLeafNode()) {
                    target = hw->DockNode;
                    break;
                }
            }
        if (!target) { // otherwise next to the largest visible docked panel
            float best = 0.0f;
            for (const PanelEntry& p : list) {
                ImGuiWindow* hw = ImGui::FindWindowByName(i18n::panel_window(p.name).c_str());
                if (!hw || !hw->WasActive || !hw->DockNode || !hw->DockNode->IsLeafNode()) continue;
                const float area = hw->DockNode->Size.x * hw->DockNode->Size.y;
                if (area > best) best = area, target = hw->DockNode;
            }
        }
        if (!target) continue; // nothing docked: let it float
        const ImGuiDir dir = target->Size.x > target->Size.y * 1.2f ? ImGuiDir_Right : ImGuiDir_Down;
        ImGuiID rest = 0;
        const ImGuiID pane = ImGui::DockBuilderSplitNode(target->ID, dir, 0.45f, nullptr, &rest);
        ImGui::DockBuilderDockWindow(win.c_str(), pane);
        changed = true;
    }
    if (changed) ImGui::DockBuilderFinish(kDockId);
}

void Gui::workspace_switcher() {
    for (const PresetInfo& p : presets()) {
        const bool active = workspace_ == p.name;
        if (active) ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
        if (ImGui::SmallButton(p.name)) switch_workspace(p.name);
        if (active) ImGui::PopStyleColor();
        if (ImGui::IsItemHovered()) ImGui::SetTooltip(tr("%s workspace (%s)"), p.name, ImGui::GetKeyName(p.key));
    }
    if (!is_preset(workspace_)) {
        ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
        ImGui::SmallButton(workspace_.c_str());
        ImGui::PopStyleColor();
    }
}

void Gui::workspace_menu() {
    if (!ImGui::BeginMenu(tr("Workspace"))) return;
    for (const PresetInfo& p : presets())
        if (ImGui::MenuItem(p.name, ImGui::GetKeyName(p.key), workspace_ == p.name)) switch_workspace(p.name);
    if (!customs_.empty()) ImGui::Separator();
    for (const std::string& c : customs_)
        if (ImGui::MenuItem(c.c_str(), nullptr, workspace_ == c)) switch_workspace(c);
    ImGui::Separator();
    if (ImGui::MenuItem(tr("Reset workspace"), nullptr, false, is_preset(workspace_))) {
        slots_.erase(workspace_);
        rebuild_preset_ = true;
    }
    if (ImGui::BeginMenu(tr("Save workspace as"))) {
        ImGui::SetNextItemWidth(180);
        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
        if (ImGui::InputTextWithHint("##wsname", "name, then Enter", &workspace_name_, ImGuiInputTextFlags_EnterReturnsTrue) &&
            !workspace_name_.empty() && !is_preset(workspace_name_)) {
            store_workspace(true);
            workspace_ = workspace_name_;
            if (std::find(customs_.begin(), customs_.end(), workspace_) == customs_.end()) customs_.push_back(workspace_);
            store_workspace(true);
            workspace_name_.clear();
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndMenu();
    }
    if (ImGui::MenuItem(tr("Delete this workspace"), nullptr, false, !is_preset(workspace_))) {
        if (!workspace_dir_.empty()) services_.write_file(slot_file(workspace_dir_, workspace_, true).wstring(), {}, true);
        std::erase(customs_, workspace_);
        slots_.erase(workspace_);
        pending_workspace_ = "LIVE";
    }
    ImGui::Separator();
    ImGui::TextDisabled(tr("Panels"));
    for (const PanelEntry& p : panels()) ImGui::MenuItem(tr(p.name), nullptr, &(this->*(p.flag)));
    ImGui::EndMenu();
}

} // namespace vjjjj::shell
