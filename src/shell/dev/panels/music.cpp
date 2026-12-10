// Music panel (ADR-043): a playlist of audio files played on the default output device, drawn as a
// spinning record with the cover art as its label. The sound reaches the audio analysis through
// the same loopback capture as any other program, so modulators and the beat react to it.
#include "../gui_common.hpp"
#include "vjjjj/media/audio_file.hpp"
#include "vjjjj/media/music_player.hpp"

#include <cmath>
#include <numbers>

namespace vjjjj::shell {

namespace {

constexpr float kTau = 2.0f * std::numbers::pi_v<float>;
constexpr float kRpm = 100.0f / 3.0f; // 33 1/3

std::string clock_text(double s) {
    const int t = std::max(0, static_cast<int>(s));
    return std::format("{}:{:02}", t / 60, t % 60);
}

std::string file_title(const std::string& path) {
    const std::u8string s = std::filesystem::path(std::u8string(path.begin(), path.end())).stem().u8string();
    return std::string(s.begin(), s.end());
}

ImVec2 on_circle(ImVec2 c, float r, float a) { return ImVec2(c.x + std::cos(a) * r, c.y + std::sin(a) * r); }

// A disc textured with `tex`; the picture turns with `angle` (vertex positions rotate, UVs stay).
void textured_disc(ImDrawList* dl, ImTextureID tex, ImVec2 c, float r, float angle, ImU32 tint) {
    constexpr int n = 72;
    dl->PushTextureID(tex);
    dl->PrimReserve(n * 3, n + 1);
    const auto base = static_cast<ImDrawIdx>(dl->_VtxCurrentIdx);
    dl->PrimWriteVtx(c, ImVec2(0.5f, 0.5f), tint);
    for (int i = 0; i < n; ++i) {
        const float u = kTau * static_cast<float>(i) / n;
        dl->PrimWriteVtx(on_circle(c, r, u + angle), ImVec2(0.5f + 0.5f * std::cos(u), 0.5f + 0.5f * std::sin(u)), tint);
    }
    for (int i = 0; i < n; ++i) {
        dl->PrimWriteIdx(base);
        dl->PrimWriteIdx(static_cast<ImDrawIdx>(base + 1 + i));
        dl->PrimWriteIdx(static_cast<ImDrawIdx>(base + 1 + (i + 1) % n));
    }
    dl->PopTextureID();
}

} // namespace

void Gui::music_play_index(app::App& app, int index) {
    const doc::Document& d = app.doc();
    if (index < 0 || index >= static_cast<int>(d.music.tracks.size())) return;
    music_index_ = index;
    music_path_ = d.music.tracks[static_cast<std::size_t>(index)];
    app.music().open(doc::resolve_media_path(d, music_path_), true);
}

void Gui::add_music(app::App& app, const std::vector<std::string>& files) {
    const doc::Document& d = app.doc();
    doc::Music m = d.music;
    std::vector<std::string> added;
    for (const std::string& f : files) {
        if (!media::is_audio_file(f)) continue;
        added.push_back(doc::make_stored_path(d.file_path, f));
        m.tracks.push_back(added.back());
    }
    if (added.empty()) return;
    app.session().submit(doc::set_music(std::move(m)));
    show_music_ = true;
    const auto st = app.music().state();
    if (st != media::MusicPlayer::State::Playing && st != media::MusicPlayer::State::Loading) {
        // Nothing is playing: start the first new track (the playlist edit arrives a frame later).
        music_index_ = static_cast<int>(d.music.tracks.size());
        music_path_ = added.front();
        app.music().open(doc::resolve_media_path(d, music_path_), true);
    }
}

// Every frame, with or without the panel: track info, cover upload, next track, record motion.
void Gui::music_tick(app::App& app, realtime::FrameContext& ctx) {
    using State = media::MusicPlayer::State;
    media::MusicPlayer& mp = app.music();
    const doc::Music& m = app.doc().music;
    mp.volume.store(m.volume, std::memory_order_relaxed);

    media::MusicPlayer::Track t;
    if (mp.poll_track(music_track_.version, t)) {
        music_track_ = std::move(t);
        music_cover_ = !music_track_.info.cover_rgba.empty() && cover_.tex.valid() &&
                       music_track_.info.cover_size == static_cast<int>(cover_.w);
        if (music_cover_) {
            cover_.rgba = std::move(music_track_.info.cover_rgba);
            cover_.ready = false;
        }
        music_track_.info.cover_rgba.clear();
    }
    upload_embedded(app, ctx, cover_);

    // Keep the playing index on the same file when the playlist is edited.
    const int count = static_cast<int>(m.tracks.size());
    if (music_index_ >= 0 && (music_index_ >= count || m.tracks[static_cast<std::size_t>(music_index_)] != music_path_)) {
        music_index_ = -1;
        for (int i = 0; i < count; ++i)
            if (m.tracks[static_cast<std::size_t>(i)] == music_path_) music_index_ = i;
    }

    // Next track at the end; a file that cannot be played is skipped, but one pass at most.
    const State st = mp.state();
    if ((st == State::Ended || st == State::Failed) && mp.serial() != music_handled_ && music_index_ >= 0 && count > 0) {
        music_handled_ = mp.serial();
        music_fail_streak_ = st == State::Failed ? music_fail_streak_ + 1 : 0;
        int next = music_index_ + 1;
        if (next >= count) next = music_loop_ ? 0 : -1;
        if (next >= 0 && music_fail_streak_ < count) music_play_index(app, next);
    }
    if (st == State::Playing) music_fail_streak_ = 0;

    // The platter spins up quickly and coasts down; the arm rests off the record when stopped.
    const float dt = std::min(ImGui::GetIO().DeltaTime, 0.1f);
    const float spin = st == State::Playing ? 1.0f : 0.0f;
    music_speed_ += (spin - music_speed_) * std::min(1.0f, dt * (spin > music_speed_ ? 4.0f : 1.5f));
    music_angle_ = std::fmod(music_angle_ + dt * music_speed_ * kRpm / 60.0f * kTau, kTau);
    const float arm = (st == State::Playing || st == State::Paused) ? 1.0f : 0.0f;
    music_arm_ += (arm - music_arm_) * std::min(1.0f, dt * 3.0f);
}

void Gui::music_record(app::App& app, ImVec2 c, float r) {
    const theme::Palette& pal = theme::c();
    media::MusicPlayer& mp = app.music();
    ImDrawList* dl = ImGui::GetWindowDrawList();

    // Spectrum ring: the live audio analysis, so it shows what the visuals hear.
    const control::AudioFeatures& a = app.audio();
    if (a.active) {
        constexpr int bars = 64;
        for (int i = 0; i < bars; ++i) {
            const int band = i < bars / 2 ? i : bars - 1 - i; // mirrored: lows at the top and bottom
            const float v = std::clamp(a.spectrum[static_cast<std::size_t>(band)], 0.0f, 1.0f);
            const float ang = kTau * (static_cast<float>(i) + 0.5f) / bars - kTau * 0.25f;
            dl->AddLine(on_circle(c, r * 1.03f, ang), on_circle(c, r * (1.04f + 0.16f * v), ang),
                        theme::with_alpha(pal.music_spectrum, 0.35f + 0.65f * v), std::max(2.0f, r * 0.035f));
        }
    }

    // Vinyl: body, grooves, two fixed reflections, a turning glint so the spin always shows.
    dl->AddCircleFilled(ImVec2(c.x + r * 0.03f, c.y + r * 0.04f), r, theme::with_alpha(pal.shade, 0.6f), 96);
    dl->AddCircleFilled(c, r, pal.music_vinyl, 96);
    for (int g = 0; g < 26; ++g) {
        const float gr = r * (0.38f + 0.6f * static_cast<float>(g) / 26.0f);
        dl->AddCircle(c, gr, theme::with_alpha(pal.music_groove, (g % 5 == 0) ? 0.55f : 0.25f), 96, 1.0f);
    }
    for (float base : {-0.7f, 2.45f}) {
        for (int k = 0; k < 6; ++k) {
            const float a0 = base + 0.05f * static_cast<float>(k), a1 = a0 + 0.42f - 0.06f * static_cast<float>(k);
            dl->PathArcTo(c, r * (0.55f + 0.07f * static_cast<float>(k)), a0, a1, 24);
            dl->PathStroke(theme::with_alpha(pal.music_sheen, 0.10f), ImDrawFlags_None, r * 0.06f);
        }
    }
    dl->AddCircleFilled(on_circle(c, r * 0.86f, music_angle_), std::max(1.5f, r * 0.012f), theme::with_alpha(pal.music_sheen, 0.5f));

    // Label: the cover art turning with the record, or a plain label with a stripe.
    const float lr = r * 0.34f;
    if (music_cover_ && cover_.ready) {
        textured_disc(dl, static_cast<ImTextureID>(cover_.gpu.ptr), c, lr, music_angle_, IM_COL32_WHITE);
    } else {
        dl->AddCircleFilled(c, lr, pal.music_label, 64);
        dl->PathArcTo(c, lr * 0.72f, music_angle_ - 0.5f, music_angle_ + 0.5f, 20);
        dl->PathStroke(pal.music_vinyl, ImDrawFlags_None, lr * 0.16f);
    }
    dl->AddCircle(c, lr, theme::with_alpha(pal.music_vinyl, 0.9f), 64, 2.0f);
    dl->AddCircleFilled(c, std::max(2.0f, r * 0.025f), pal.music_vinyl, 24); // spindle hole

    // Tonearm: pivot top right, the needle travels inward with the track, lifted when stopped.
    const double dur = music_track_.info.duration;
    const float progress = dur > 0 ? static_cast<float>(std::clamp(mp.position() / dur, 0.0, 1.0)) : 0.0f;
    const ImVec2 pivot(c.x + r * 1.02f, c.y - r * 0.92f);
    const float rest = 1.50f, outer = 2.28f, inner = 2.62f; // radians, measured at the pivot
    const float ang = rest + (outer + (inner - outer) * progress - rest) * music_arm_;
    const float len = r * 1.42f;
    const ImVec2 head = on_circle(pivot, len, ang);
    const float w = std::max(2.0f, r * 0.03f);
    dl->AddLine(pivot, head, pal.music_arm, w);
    dl->AddLine(head, on_circle(head, r * 0.1f, ang + 0.6f), pal.music_arm, w * 1.8f); // head shell
    dl->AddCircleFilled(pivot, r * 0.08f, pal.music_arm, 32);
    dl->AddCircleFilled(pivot, r * 0.04f, pal.music_vinyl, 24);
}

void Gui::music_panel(app::App& app) {
    using State = media::MusicPlayer::State;
    ImGui::SetNextWindowSize(ImVec2(620, 420), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin(panel_title("Music"), &show_music_)) {
        ImGui::End();
        return;
    }
    media::MusicPlayer& mp = app.music();
    const doc::Document& d = app.doc();
    const State st = mp.state();
    const bool playing = st == State::Playing;
    const int count = static_cast<int>(d.music.tracks.size());

    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const bool side_by_side = avail.x > 520.0f;
    const float rec = side_by_side ? std::min(avail.x * 0.45f, avail.y) : std::min(avail.x, std::max(160.0f, avail.y * 0.5f));
    {
        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        ImGui::InvisibleButton("record", ImVec2(rec, rec));
        if (ImGui::IsItemClicked()) {
            if (playing) mp.pause();
            else if (st == State::Empty && count > 0) music_play_index(app, std::max(0, music_index_));
            else mp.play();
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("Click: play / pause"));
        const float r = rec * 0.40f;
        music_record(app, ImVec2(p0.x + rec * 0.46f, p0.y + rec * 0.52f), r);
    }
    if (side_by_side) ImGui::SameLine();
    ImGui::BeginGroup();

    // Now playing
    const media::AudioFileInfo& in = music_track_.info;
    const bool has_track = st != State::Empty && !music_track_.path.empty();
    const std::string title = !has_track ? std::string(tr("No track")) : (in.title.empty() ? file_title(music_track_.path) : in.title);
    ImGui::TextUnformatted(title.c_str());
    if (has_track) {
        std::string sub = in.artist;
        if (!in.album.empty()) sub += (sub.empty() ? "" : "  -  ") + in.album;
        if (!sub.empty()) ImGui::TextDisabled("%s", sub.c_str());
    }
    if (st == State::Failed) {
        ImGui::TextColored(theme::c().error_text, "%s", music_track_.error.c_str());
    } else if (st == State::Loading) {
        ImGui::TextDisabled("%s", tr("Loading..."));
    }

    // Transport
    const double dur = in.duration;
    if (ImGui::Button("|<")) {
        if (mp.position() > 3.0 || music_index_ <= 0) mp.seek(0.0);
        else music_play_index(app, music_index_ - 1);
    }
    ImGui::SameLine();
    if (ImGui::Button(playing ? tr("Pause") : tr("Play"), ImVec2(70, 0))) {
        if (playing) mp.pause();
        else if (st == State::Empty || st == State::Failed) music_play_index(app, std::clamp(music_index_, 0, std::max(0, count - 1)));
        else mp.play();
    }
    ImGui::SameLine();
    if (ImGui::Button(">|") && count > 0) music_play_index(app, (music_index_ + 1) % count);
    ImGui::SameLine();
    ImGui::Checkbox(tr("Loop playlist"), &music_loop_);

    float pos = music_seeking_ ? music_seek_value_ : static_cast<float>(mp.position());
    ImGui::SetNextItemWidth(-1);
    ImGui::BeginDisabled(!has_track || dur <= 0);
    const std::string label = clock_text(pos) + " / " + clock_text(dur);
    if (ImGui::SliderFloat("##seek", &pos, 0.0f, static_cast<float>(std::max(dur, 0.01)), label.c_str(), ImGuiSliderFlags_NoInput)) {
        music_seek_value_ = pos;
    }
    if (ImGui::IsItemActivated()) {
        music_seeking_ = true;
        music_seek_value_ = pos;
    }
    if (ImGui::IsItemDeactivated()) {
        music_seeking_ = false;
        mp.seek(music_seek_value_);
    }
    ImGui::EndDisabled();

    float vol = d.music.volume * 100.0f;
    ImGui::SetNextItemWidth(-1);
    if (ImGui::SliderFloat("##volume", &vol, 0.0f, 100.0f, tr("Volume %.0f%%"))) {
        doc::Music m = d.music;
        m.volume = vol / 100.0f;
        mp.volume.store(m.volume, std::memory_order_relaxed); // heard now, stored with the drag
        app.session().submit(doc::set_music(std::move(m), gesture_));
    }
    if (ImGui::IsItemActivated()) gesture_ = ++gesture_counter_;

    // Playlist
    ImGui::Separator();
    if (ImGui::Button(tr("+ Add"))) {
        services_.post({ShellServices::Dialog::OpenFiles, L"Add music", L"Audio", L"*.mp3;*.wav;*.flac;*.ogg;*.opus;*.m4a;*.aac;*.wma;*.aif;*.aiff",
                        L"", L"", AddMusic});
    }
    ImGui::SameLine();
    ImGui::TextDisabled("%s", trf("{} tracks", count).c_str());
    if (count == 0) {
        ImGui::TextWrapped("%s", tr("Add music files with + Add or drop them onto this window (mp3, wav, flac, ogg, m4a). "
                                    "They play on the PC's sound output and the audio analysis follows them, so the visuals react."));
    }
    int remove = -1, move_from = -1, move_to = -1;
    if (count > 0 && ImGui::BeginChild("playlist", ImVec2(0, 0), ImGuiChildFlags_Borders)) {
        for (int i = 0; i < count; ++i) {
            const std::string& path = d.music.tracks[static_cast<std::size_t>(i)];
            ImGui::PushID(i);
            const bool current = i == music_index_ && st != State::Empty;
            const std::string row = std::format("{}{:>2}  {}", current ? (playing ? "> " : "| ") : "  ", i + 1, file_title(path));
            if (ImGui::Selectable(row.c_str(), current, ImGuiSelectableFlags_AllowDoubleClick) && ImGui::IsMouseDoubleClicked(0)) {
                music_play_index(app, i);
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", doc::resolve_media_path(d, path).c_str());
            if (ImGui::BeginPopupContextItem("track")) {
                if (ImGui::MenuItem(tr("Play"))) music_play_index(app, i);
                if (ImGui::MenuItem(tr("Move up"), nullptr, false, i > 0)) {
                    move_from = i;
                    move_to = i - 1;
                }
                if (ImGui::MenuItem(tr("Move down"), nullptr, false, i + 1 < count)) {
                    move_from = i;
                    move_to = i + 1;
                }
                if (ImGui::MenuItem(tr("Remove from playlist"))) remove = i;
                ImGui::EndPopup();
            }
            ImGui::PopID();
        }
    }
    if (count > 0) ImGui::EndChild();
    if (remove >= 0 || move_from >= 0) {
        doc::Music m = d.music;
        if (remove >= 0) {
            if (remove == music_index_) {
                mp.close();
                music_index_ = -1;
            }
            m.tracks.erase(m.tracks.begin() + remove);
        } else {
            std::swap(m.tracks[static_cast<std::size_t>(move_from)], m.tracks[static_cast<std::size_t>(move_to)]);
        }
        app.session().submit(doc::set_music(std::move(m)));
    }
    ImGui::EndGroup();
    ImGui::End();
}

} // namespace vjjjj::shell
