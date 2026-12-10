// Collect Media (ADR-039): copy the project's media into "<project>_media" and relink.
#include "../gui_common.hpp"

#include "vjjjj/doc/collect.hpp"

#include <format>

namespace vjjjj::shell {

namespace {
std::string native(std::string p) { // the plan uses '/', Explorer shows '\'
    for (char& c : p)
        if (c == '/') c = '\\';
    return p;
}
std::string mb(std::uint64_t bytes) {
    return std::format("{:.1f} MB", static_cast<double>(bytes) / (1024.0 * 1024.0));
}
} // namespace

void Gui::start_collect(app::App& app, const std::string& project_path) {
    if (collector_.start(doc::referenced_media(app.doc()), project_path)) {
        VJ_LOG_INFO("Collect media into {}", doc::collect_folder(project_path));
    }
}

// Every frame (also with the GUI hidden): when the copy has finished, relink and save.
void Gui::poll_collect(app::App& app) {
    auto r = collector_.take_result();
    if (!r) return;
    if (!r->done.empty()) {
        app.session().submit(doc::relink_media(r->done));
        app.session().submit(doc::save());
    }
    std::uint64_t copied = 0;
    int reused = 0;
    for (const doc::MediaCopy& c : r->done) {
        if (c.reuse) ++reused;
        else copied += c.bytes;
    }
    collect_problems_ = !r->plan.missing.empty() || !r->failed.empty() || r->cancelled;
    if (r->cancelled) collect_headline_ = tr("Cancelled. Files copied so far are used; the rest still point to the originals.");
    else if (!r->done.empty()) collect_headline_ = tr("Done. The project now uses the copies and has been saved.");
    else if (!collect_problems_) collect_headline_ = tr("Nothing to collect: every file is already inside the project folder.");
    else collect_headline_ = tr("Nothing was copied.");
    std::string s;
    if (!r->done.empty()) {
        s += std::format("Folder: {}\n", native(r->plan.folder));
        s += std::format("Copied: {} file(s), {}\n", static_cast<int>(r->done.size()) - reused, mb(copied));
        if (reused) s += std::format("Already there from an earlier collect: {} file(s)\n", reused);
    }
    if (r->plan.already_inside) s += std::format("Already in the project folder: {} file(s)\n", r->plan.already_inside);
    if (!r->plan.missing.empty()) {
        s += std::format("\nMissing ({}), left as they are:\n", r->plan.missing.size());
        for (const std::string& m : r->plan.missing) s += "  " + native(m) + "\n";
    }
    if (!r->failed.empty()) {
        s += std::format("\nCould not copy ({}), left as they are:\n", r->failed.size());
        for (const std::string& f : r->failed) s += "  " + native(f) + "\n";
    }
    collect_report_ = std::move(s);
    open_collect_report_ = true;
}

void Gui::collect_menu_item(app::App& app) {
    const bool busy = collector_.status().state != app::MediaCollector::State::Idle;
    if (ImGui::MenuItem(tr("Collect Media into Project..."), nullptr, false, !busy)) {
        const std::string& path = app.doc().file_path;
        if (path.empty()) {
            services_.post({ShellServices::Dialog::SaveFile, L"Save the project first", L"VJJJJ project", L"*.vjjjj", L"vjjjj",
                            L"set.vjjjj", SaveAndCollect});
        } else {
            start_collect(app, path);
        }
    }
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip(tr("Copies every video and image this project uses into a folder next to the project\n"
                          "file and points the project at the copies. The originals are not changed."));
}

// Menu bar: progress while copying, click to cancel.
void Gui::collect_status() {
    const app::MediaCollector::Status s = collector_.status();
    if (s.state != app::MediaCollector::State::Running) return;
    const int pct = s.bytes_total ? static_cast<int>(100 * s.bytes_done / s.bytes_total) : 0;
    ImGui::PushStyleColor(ImGuiCol_Text, theme::c().warning_text);
    if (ImGui::MenuItem(trf("Collecting {}/{}  {}%  (cancel)", s.files_done, s.files_total, pct).c_str()))
        collector_.cancel();
    ImGui::PopStyleColor();
    if (ImGui::IsItemHovered()) ImGui::SetTooltip(tr("%s of %s"), mb(s.bytes_done).c_str(), mb(s.bytes_total).c_str());
}

void Gui::collect_popup() {
    if (open_collect_report_) {
        ImGui::OpenPopup(tr("Collect Media"));
        open_collect_report_ = false;
    }
    ImGui::SetNextWindowSize(ImVec2(560 * theme::current().scale, 0), ImGuiCond_Appearing);
    if (!ImGui::BeginPopupModal(tr("Collect Media"), nullptr, ImGuiWindowFlags_NoSavedSettings)) return;
    ImGui::PushTextWrapPos(0.0f);
    if (collect_problems_) ImGui::TextColored(theme::c().warning_text, tr("%s"), collect_headline_.c_str());
    else ImGui::TextUnformatted(collect_headline_.c_str());
    ImGui::PopTextWrapPos();
    if (!collect_report_.empty()) ImGui::Separator();
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextUnformatted(collect_report_.c_str());
    ImGui::PopTextWrapPos();
    if (ImGui::Button(tr("Close")) || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}

} // namespace vjjjj::shell
