// Theme panel and theme packs (ADR-037, docs/superpowers/specs/2026-11-24-theme-packs-design.md).
// Packs live in %LOCALAPPDATA%\VJJJJ\themes\<name>\theme.json (VJJJJ_THEME_DIR overrides). Reads
// happen only on explicit actions (start-up, switch, reload); writes go through the window thread.
#include "../gui_common.hpp"

#include <cwctype>
#include <fstream>
#include <sstream>

namespace vjjjj::shell {

namespace {

std::filesystem::path env_path(const wchar_t* var) {
    wchar_t* v = nullptr;
    std::size_t len = 0;
    std::filesystem::path p;
    if (_wdupenv_s(&v, &len, var) == 0 && v) p = v;
    std::free(v);
    return p;
}

bool slurp(const std::filesystem::path& p, std::string& out) {
    std::ifstream f(p, std::ios::binary);
    if (!f) return false;
    std::ostringstream ss;
    ss << f.rdbuf();
    out = ss.str();
    return true;
}

std::filesystem::path windows_fonts_dir() {
    wchar_t dir[MAX_PATH] = {};
    const UINT n = GetWindowsDirectoryW(dir, MAX_PATH);
    return n ? std::filesystem::path(dir) / L"Fonts" : std::filesystem::path(L"C:\\Windows\\Fonts");
}

bool contains_text(const char* hay, const std::string& needle) {
    if (needle.empty()) return true;
    const std::string h(hay);
    auto it = std::search(h.begin(), h.end(), needle.begin(), needle.end(), [](char a, char b) {
        return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
    });
    return it != h.end();
}

bool font_name(const std::filesystem::path& p) {
    std::wstring ext = p.extension().wstring();
    for (wchar_t& ch : ext) ch = static_cast<wchar_t>(std::towlower(ch));
    return ext == L".ttf" || ext == L".otf" || ext == L".ttc";
}

} // namespace

std::filesystem::path Gui::pack_dir(const std::string& name) const {
    if (theme_root_.empty() || name == "Default") return {};
    return theme_root_ / theme::u8path(name);
}

void Gui::theme_message(std::string text, bool error) {
    if (error) VJ_LOG_WARN("theme: {}", text);
    else VJ_LOG_INFO("theme: {}", text);
    theme_msg_ = std::move(text);
    theme_msg_error_ = error;
    theme_msg_time_ = ImGui::GetTime();
}

bool Gui::theme_dirty() const { return theme_changed_; }

void Gui::load_theme_state() {
    theme_root_ = env_path(L"VJJJJ_THEME_DIR");
    if (theme_root_.empty()) {
        const std::filesystem::path base = env_path(L"LOCALAPPDATA");
        if (!base.empty()) theme_root_ = base / L"VJJJJ" / L"themes";
    }
    packs_ = theme::list_packs(theme_root_);
    std::string active = "Default";
    std::string text;
    if (!theme_root_.empty() && slurp(theme_root_ / L"active.txt", text)) {
        while (!text.empty() && (text.back() == '\n' || text.back() == '\r' || text.back() == ' ')) text.pop_back();
        if (!text.empty()) active = text;
    }
    std::string error;
    if (!load_pack(active, error)) {
        theme_message(std::format("Theme \"{}\" could not be loaded ({}). Using Default.", active, error), true);
        load_pack("Default", error);
    }
}

bool Gui::load_pack(const std::string& name, std::string& error) {
    theme::Theme t;
    if (name == "Default") {
        t = theme::default_theme();
    } else {
        std::string text;
        if (!slurp(pack_dir(name) / L"theme.json", text)) {
            error = "theme.json not found";
            return false;
        }
        auto parsed = theme::from_json(text);
        if (!parsed) {
            error = parsed.error();
            return false;
        }
        t = std::move(*parsed);
    }
    t.name = name;
    pack_ = name;
    pack_saved_ = theme::to_json(t);
    theme::current() = std::move(t);
    theme_changed_ = false;
    font_request_ = true;
    style_request_ = true;
    return true;
}

void Gui::save_pack(const std::string& name) {
    if (theme_root_.empty() || name == "Default") return;
    const std::filesystem::path from = pack_dir(pack_), to = pack_dir(name);
    theme::Theme& t = theme::current();
    // fonts kept in the old pack's folder come along to the new one
    if (name != pack_ && !from.empty()) {
        for (const std::string* f : {&t.ui_font, &t.jp_font}) {
            if (f->empty() || theme::u8path(*f).is_absolute()) continue;
            const std::filesystem::path src = theme::resolve_font(*f, from, {});
            if (!src.empty()) services_.file_op(ShellServices::FileOp::Copy, (to / theme::u8path(*f)).wstring(), src.wstring());
        }
    }
    t.name = name;
    pack_saved_ = theme::to_json(t);
    services_.write_file((to / L"theme.json").wstring(), pack_saved_);
    services_.write_file((theme_root_ / L"active.txt").wstring(), name);
    if (std::none_of(packs_.begin(), packs_.end(), [&](const theme::PackInfo& p) { return p.name == name; })) {
        packs_.push_back({name, to, false});
        std::sort(packs_.begin() + 1, packs_.end(), [](const theme::PackInfo& a, const theme::PackInfo& b) { return a.name < b.name; });
    }
    pack_ = name;
    theme_changed_ = false;
    theme_message(std::format("Saved \"{}\"", name));
}

void Gui::switch_pack(const std::string& name) {
    std::string error;
    if (!load_pack(name, error)) {
        theme_message(std::format("Theme \"{}\" could not be loaded: {}", name, error), true);
        return;
    }
    if (!theme_root_.empty()) services_.write_file((theme_root_ / L"active.txt").wstring(), name);
    theme_message(std::format("Theme \"{}\"", name));
}

void Gui::build_fonts() {
    ImGuiIO& io = ImGui::GetIO();
    io.Fonts->Clear();
    const theme::Theme& t = theme::current();
    const float px = std::round(t.font_size * t.scale);
    const std::filesystem::path dir = pack_dir(pack_), win = windows_fonts_dir();
    font_status_.clear();
    bool have_ui = false;
    if (!t.ui_font.empty()) {
        const std::filesystem::path p = theme::resolve_font(t.ui_font, dir, win);
        if (p.empty()) {
            font_status_ = std::format("UI font \"{}\" not found; using the built-in font", t.ui_font);
        } else if (theme::font_file_kind(p) == theme::FontKind::None) {
            font_status_ = std::format("\"{}\" is not a font file; using the built-in font", t.ui_font);
        } else {
            ImFontConfig cfg;
            cfg.OversampleH = 2;
            have_ui = io.Fonts->AddFontFromFileTTF(theme::utf8(p).c_str(), px, &cfg, io.Fonts->GetGlyphRangesDefault()) != nullptr;
        }
    }
    auto add_builtin = [&] {
        ImFontConfig d;
        d.SizePixels = std::round(13.0f * t.font_size / 14.0f * t.scale); // 13 px at the default size
        io.Fonts->AddFontDefault(&d);
    };
    auto add_japanese = [&] {
        std::vector<std::filesystem::path> candidates;
        if (!t.jp_font.empty()) {
            const std::filesystem::path p = theme::resolve_font(t.jp_font, dir, win);
            if (p.empty() || theme::font_file_kind(p) == theme::FontKind::None) {
                if (!font_status_.empty()) font_status_ += "\n";
                font_status_ += std::format("Japanese font \"{}\" not usable; using Yu Gothic", t.jp_font);
            } else {
                candidates.push_back(p);
            }
        }
        for (const wchar_t* f : {L"YuGothM.ttc", L"meiryo.ttc", L"msgothic.ttc"}) candidates.push_back(win / f);
        for (const std::filesystem::path& p : candidates) {
            if (theme::font_file_kind(p) == theme::FontKind::None) continue;
            ImFontConfig m;
            m.MergeMode = true;
            m.PixelSnapH = true;
            m.OversampleH = 1;
            if (io.Fonts->AddFontFromFileTTF(theme::utf8(p).c_str(), px, &m, io.Fonts->GetGlyphRangesJapanese())) break;
        }
    };
    if (!have_ui) add_builtin();
    add_japanese();
    if (!io.Fonts->Build()) {
        if (!font_status_.empty()) font_status_ += "\n";
        font_status_ += "The fonts could not be built; using the built-in font";
        io.Fonts->Clear();
        add_builtin();
        io.Fonts->Build();
    }
    if (!font_status_.empty()) VJ_LOG_WARN("theme: {}", font_status_);
}

void Gui::apply_font_request() {
    if (style_request_) {
        style_request_ = false;
        theme::apply_style();
    }
    if (!font_request_) return;
    font_request_ = false;
    // The old font texture may still be used by frames in flight: drain once (a font change is a
    // rare, explicit action; colour and size edits never come here).
    device_->wait_idle();
    ImGui_ImplDX12_InvalidateDeviceObjects();
    build_fonts();
    ImGui_ImplDX12_CreateDeviceObjects();
}

void Gui::theme_panel() {
    if (!ImGui::Begin(panel_title("Theme"), &show_theme_)) {
        ImGui::End();
        return;
    }
    theme::Theme& t = theme::current();
    const theme::Theme def = theme::default_theme();
    const bool builtin = pack_ == "Default";
    auto changed = [&] {
        theme_changed_ = true;
        style_request_ = true;
    };
    auto ask_or = [&](std::string target, bool) {
        if (theme_dirty()) {
            pending_pack_ = std::move(target);
            pending_reload_ = true; // the question opens below, at window level (not inside the combo)
        } else {
            switch_pack(target);
        }
    };

    auto fits = [](const char* label) { // same line when the button fits, else a new line
        const ImGuiStyle& st = ImGui::GetStyle();
        const float w = ImGui::CalcTextSize(label).x + st.FramePadding.x * 2.0f + st.ItemSpacing.x;
        ImGui::SameLine();
        if (ImGui::GetContentRegionAvail().x < w) ImGui::NewLine();
    };
    // --- pack row ---
    ImGui::SetNextItemWidth(std::min(220.0f, ImGui::GetContentRegionAvail().x));
    if (ImGui::BeginCombo("##pack", pack_.c_str())) {
        for (const theme::PackInfo& p : packs_) {
            const std::string label = p.builtin ? p.name + "  (built in)" : p.name;
            if (ImGui::Selectable(label.c_str(), p.name == pack_) && p.name != pack_) ask_or(p.name, false);
        }
        ImGui::EndCombo();
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip(tr("Theme pack. A pack is a folder: copy it to share the look."));
    fits("Duplicate");
    if (ImGui::Button(tr("Duplicate"))) {
        pack_name_input_ = theme::sanitize_pack_name(pack_ + " copy", packs_);
        ImGui::OpenPopup(tr("New theme pack"));
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip(tr("Save the current look (with unsaved edits) as a new pack"));
    fits("Rename");
    ImGui::BeginDisabled(builtin);
    if (ImGui::Button(tr("Rename"))) {
        pack_name_input_ = pack_;
        ImGui::OpenPopup(tr("Rename theme pack"));
    }
    fits("Delete");
    if (ImGui::Button(tr("Delete"))) ImGui::OpenPopup(tr("Delete theme pack?"));
    fits("Open folder");
    if (ImGui::Button(tr("Open folder"))) {
        ShellServices::Request r;
        r.kind = ShellServices::Dialog::OpenExternal;
        r.initial = pack_dir(pack_).wstring();
        services_.post(std::move(r));
    }
    ImGui::EndDisabled();
    if (builtin && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip(tr("Default is built in and cannot be changed: duplicate it to make your own pack"));

    // --- save row ---
    if (theme_dirty()) ImGui::TextColored(theme::c().warning_text, tr("* Unsaved changes"));
    else ImGui::TextDisabled(tr("Saved"));
    if (builtin) {
        fits("Save as new pack...");
        if (ImGui::Button(tr("Save as new pack..."))) {
            pack_name_input_ = theme::sanitize_pack_name("My theme", packs_);
            ImGui::OpenPopup(tr("New theme pack"));
        }
    } else {
        fits("Save");
        ImGui::BeginDisabled(!theme_dirty());
        if (ImGui::Button(tr("Save"))) save_pack(pack_);
        ImGui::EndDisabled();
    }
    fits("Revert");
    ImGui::BeginDisabled(!theme_dirty());
    if (ImGui::Button(tr("Revert"))) {
        if (auto saved = theme::from_json(pack_saved_)) {
            saved->name = pack_;
            t = std::move(*saved);
            theme_changed_ = false;
            font_request_ = style_request_ = true;
        }
    }
    ImGui::EndDisabled();
    fits("Reload");
    ImGui::BeginDisabled(builtin);
    if (ImGui::Button(tr("Reload"))) ask_or(pack_, true);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip(tr("Read theme.json again (after editing it by hand)"));
    ImGui::EndDisabled();
    if (!theme_msg_.empty() && (theme_msg_error_ || ImGui::GetTime() - theme_msg_time_ < 4.0)) {
        if (theme_msg_error_) ImGui::TextColored(theme::c().error_text, tr("%s"), theme_msg_.c_str());
        else ImGui::TextDisabled(tr("%s"), theme_msg_.c_str());
        if (theme_msg_error_) {
            ImGui::SameLine();
            if (ImGui::SmallButton(tr("OK"))) theme_msg_.clear();
        }
    }

    // --- popups ---
    if (pending_reload_) {
        pending_reload_ = false;
        ImGui::OpenPopup(tr("Discard theme changes?"));
    }
    if (ImGui::BeginPopupModal(tr("Discard theme changes?"), nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextUnformatted(tr("The current theme has unsaved changes."));
        if (ImGui::Button(tr("Discard changes"))) {
            switch_pack(pending_pack_);
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button(tr("Cancel"))) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    if (ImGui::BeginPopupModal(tr("New theme pack"), nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextUnformatted(tr("Name of the new pack:"));
        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
        ImGui::InputText("##name", &pack_name_input_);
        const std::string name = theme::sanitize_pack_name(pack_name_input_, packs_);
        if (name != pack_name_input_) ImGui::TextDisabled(tr("Saved as \"%s\""), name.c_str());
        ImGui::BeginDisabled(theme_root_.empty());
        if (ImGui::Button(tr("Create")) || ImGui::IsKeyPressed(ImGuiKey_Enter)) {
            save_pack(name);
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button(tr("Cancel"))) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    if (ImGui::BeginPopupModal(tr("Rename theme pack"), nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
        ImGui::InputText("##rename", &pack_name_input_);
        std::vector<theme::PackInfo> others;
        for (const theme::PackInfo& p : packs_)
            if (p.name != pack_) others.push_back(p);
        const std::string name = theme::sanitize_pack_name(pack_name_input_, others);
        if (name != pack_name_input_) ImGui::TextDisabled(tr("Renamed to \"%s\""), name.c_str());
        if (ImGui::Button(tr("Rename")) || ImGui::IsKeyPressed(ImGuiKey_Enter)) {
            if (name != pack_) {
                services_.file_op(ShellServices::FileOp::Rename, pack_dir(pack_).wstring(), pack_dir(name).wstring());
                for (theme::PackInfo& p : packs_)
                    if (p.name == pack_) {
                        p.name = name;
                        p.dir = pack_dir(name);
                    }
                pack_ = name;
                t.name = name;
                services_.write_file((theme_root_ / L"active.txt").wstring(), name);
                theme_message(std::format("Renamed to \"{}\"", name));
            }
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button(tr("Cancel"))) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    if (ImGui::BeginPopupModal(tr("Delete theme pack?"), nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::Text(tr("Move the pack \"%s\" to the recycle bin?"), pack_.c_str());
        if (ImGui::Button(tr("Move to recycle bin"))) {
            services_.file_op(ShellServices::FileOp::Recycle, pack_dir(pack_).wstring());
            std::erase_if(packs_, [&](const theme::PackInfo& p) { return p.name == pack_; });
            const std::string gone = pack_;
            theme_changed_ = false;
            switch_pack("Default");
            theme_message(std::format("\"{}\" moved to the recycle bin", gone));
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button(tr("Cancel"))) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }

    ImGui::Separator();
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::InputTextWithHint("##filter", tr("Filter (e.g. button, text, playing)"), &theme_filter_);
    const std::string& filter = theme_filter_;
    auto reset_menu = [&](auto&& reset) {
        if (ImGui::BeginPopupContextItem()) {
            if (ImGui::MenuItem(tr("Reset to Default"))) {
                reset();
                changed();
            }
            ImGui::EndPopup();
        }
    };

    ImGui::BeginChild("##theme_items");
    // --- fonts ---
    if (filter.empty() && ImGui::CollapsingHeader(tr("Fonts"), ImGuiTreeNodeFlags_DefaultOpen)) {
        auto font_combo = [&](const char* label, std::string& value, const char* none) {
            ImGui::SetNextItemWidth(std::min(260.0f, ImGui::GetContentRegionAvail().x * 0.6f));
            if (ImGui::BeginCombo(label, value.empty() ? none : value.c_str(), ImGuiComboFlags_HeightLarge)) {
                if (windows_fonts_.empty()) { // read once, when a list is first opened
                    std::error_code ec;
                    for (const auto& e : std::filesystem::directory_iterator(windows_fonts_dir(), ec))
                        if (font_name(e.path())) windows_fonts_.push_back(theme::utf8(e.path().filename()));
                    std::sort(windows_fonts_.begin(), windows_fonts_.end());
                }
                if (ImGui::Selectable(none, value.empty())) {
                    value.clear();
                    font_request_ = true;
                    theme_changed_ = true;
                }
                std::vector<std::string> mine; // fonts in this pack's folder
                std::error_code ec;
                if (!pack_dir(pack_).empty())
                    for (const auto& e : std::filesystem::directory_iterator(pack_dir(pack_), ec))
                        if (font_name(e.path())) mine.push_back(theme::utf8(e.path().filename()));
                if (!mine.empty()) ImGui::SeparatorText(tr("In this pack"));
                for (const std::string& f : mine)
                    if (ImGui::Selectable((f + "##pack").c_str(), value == f)) {
                        value = f;
                        font_request_ = theme_changed_ = true;
                    }
                ImGui::SeparatorText(tr("Windows fonts"));
                for (const std::string& f : windows_fonts_)
                    if (ImGui::Selectable(f.c_str(), value == f)) {
                        value = f;
                        font_request_ = theme_changed_ = true;
                    }
                ImGui::EndCombo();
            }
        };
        font_combo(tr("UI font"), t.ui_font, tr("(built-in)"));
        if (ImGui::IsItemHovered()) ImGui::SetTooltip(tr("Put .ttf / .otf files in the pack folder to use your own fonts"));
        ImGui::SetNextItemWidth(120);
        ImGui::DragFloat(tr("Font size"), &t.font_size, 0.1f, 6.0f, 48.0f, "%.1f px", ImGuiSliderFlags_AlwaysClamp);
        if (ImGui::IsItemDeactivatedAfterEdit()) font_request_ = theme_changed_ = true;
        reset_menu([&] {
            t.font_size = def.font_size;
            font_request_ = true;
        });
        font_combo(tr("Japanese font"), t.jp_font, tr("(automatic: Yu Gothic)"));
        if (ImGui::IsItemHovered()) ImGui::SetTooltip(tr("Japanese characters come from this font, merged into the UI font"));
        if (!font_status_.empty()) ImGui::TextColored(theme::c().warning_text, tr("%s"), font_status_.c_str());
        ImGui::TextDisabled(tr("Font changes apply when you pick a font or release the size slider."));
    }
    // --- sizes ---
    if (ImGui::CollapsingHeader(tr("Size and shape"), ImGuiTreeNodeFlags_DefaultOpen)) {
        if (contains_text("Scale (whole GUI)", filter)) {
            ImGui::SetNextItemWidth(160);
            ImGui::DragFloat(tr("Scale (whole GUI)"), &t.scale, 0.01f, 0.5f, 3.0f, "%.2fx", ImGuiSliderFlags_AlwaysClamp);
            if (ImGui::IsItemDeactivatedAfterEdit()) {
                font_request_ = true;
                changed();
            }
            reset_menu([&] {
                t.scale = 1.0f;
                font_request_ = true;
            });
        }
        for (const theme::SizeEntry& e : theme::size_entries()) {
            if (!contains_text(e.label, filter)) continue;
            ImGui::SetNextItemWidth(160);
            const bool edit = e.f ? ImGui::DragFloat(e.label, &(t.style.*(e.f)), 0.1f, e.min, e.max, "%.1f", ImGuiSliderFlags_AlwaysClamp)
                                  : ImGui::DragFloat2(e.label, &(t.style.*(e.v2)).x, 0.1f, e.min, e.max, "%.1f", ImGuiSliderFlags_AlwaysClamp);
            if (edit) changed();
            reset_menu([&] {
                if (e.f) t.style.*(e.f) = def.style.*(e.f);
                else t.style.*(e.v2) = def.style.*(e.v2);
            });
        }
        if (contains_text("Cell rounding", filter)) {
            ImGui::SetNextItemWidth(160);
            if (ImGui::DragFloat(tr("Cell rounding"), &t.pal.cell_rounding, 0.1f, 0.0f, 16.0f, "%.1f", ImGuiSliderFlags_AlwaysClamp)) changed();
            reset_menu([&] { t.pal.cell_rounding = def.pal.cell_rounding; });
        }
    }
    const ImGuiColorEditFlags cflags = ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_AlphaPreviewHalf;
    // --- ImGui widget colours ---
    if (ImGui::CollapsingHeader(tr("Base colours (windows, buttons, text...)"), ImGuiTreeNodeFlags_DefaultOpen)) {
        for (int i = 0; i < ImGuiCol_COUNT; ++i) {
            const char* name = ImGui::GetStyleColorName(i);
            if (!contains_text(name, filter)) continue;
            if (ImGui::ColorEdit4(name, &t.style.Colors[i].x, cflags)) changed();
            reset_menu([&] { t.style.Colors[i] = def.style.Colors[i]; });
        }
    }
    // --- VJJJJ colours, by group ---
    for (const char* group : {"Text", "States", "Surfaces", "Timeline"}) {
        bool any = false;
        for (const theme::ColorEntry& e : theme::color_entries())
            any |= std::strcmp(e.group, group) == 0 && contains_text(e.label, filter);
        if (!any) continue;
        if (!ImGui::CollapsingHeader(std::format("VJJJJ: {}", group).c_str(), ImGuiTreeNodeFlags_DefaultOpen)) continue;
        for (const theme::ColorEntry& e : theme::color_entries()) {
            if (std::strcmp(e.group, group) != 0 || !contains_text(e.label, filter)) continue;
            if (e.v4) {
                if (ImGui::ColorEdit4(e.label, &(t.pal.*(e.v4)).x, cflags)) changed();
                reset_menu([&] { t.pal.*(e.v4) = def.pal.*(e.v4); });
            } else {
                ImVec4 c = ImGui::ColorConvertU32ToFloat4(t.pal.*(e.u32));
                if (ImGui::ColorEdit4(e.label, &c.x, cflags)) {
                    t.pal.*(e.u32) = ImGui::ColorConvertFloat4ToU32(c);
                    changed();
                }
                reset_menu([&] { t.pal.*(e.u32) = def.pal.*(e.u32); });
            }
        }
    }
    ImGui::EndChild();
    ImGui::End();
}

} // namespace vjjjj::shell
