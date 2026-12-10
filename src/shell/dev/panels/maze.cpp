// Signal Maze (ADR-047): an original first-person maze tab. The walls show the live program
// output, enemies hop on the beat and shots on the beat hit twice as hard. Game logic lives in
// game/maze.cpp; this file only reads input and draws with ImGui draw lists (a raycaster: one
// textured slice of the program per screen column).
#include "../game/maze.hpp"
#include "../gui_common.hpp"

namespace vjjjj::shell {

namespace {

constexpr float kFov = 1.15f;       // horizontal field of view, radians
constexpr int kMaxColumns = 360;

ImU32 scale_rgb(ImU32 c, float k, float alpha = 1.0f) {
    ImVec4 v = ImGui::ColorConvertU32ToFloat4(c);
    return ImGui::GetColorU32(ImVec4(std::min(v.x * k, 1.0f), std::min(v.y * k, 1.0f), std::min(v.z * k, 1.0f), v.w * alpha));
}

void maze_text(ImDrawList* dl, float size, ImVec2 at, ImU32 col, const char* text, bool centre = true) {
    ImFont* font = ImGui::GetFont();
    const ImVec2 ts = font->CalcTextSizeA(size, FLT_MAX, 0.0f, text);
    const ImVec2 p = centre ? ImVec2(at.x - ts.x * 0.5f, at.y - ts.y * 0.5f) : at;
    dl->AddText(font, size, ImVec2(p.x + 2, p.y + 2), IM_COL32(0, 0, 0, 160), text);
    dl->AddText(font, size, p, col, text);
}

// An enemy, drawn at screen centre `c` with radius `r` (original designs: a ball of TV static, a
// glitching diamond, a feedback tunnel with an eye).
void draw_enemy(ImDrawList* dl, const game::Enemy& e, ImVec2 c, float r, float t, float pulse) {
    const theme::Palette& pal = theme::c();
    const ImU32 cols[3] = {pal.maze_enemy_a, pal.maze_enemy_b, pal.maze_enemy_c};
    const ImU32 col = e.hit > 0.0f ? IM_COL32(255, 255, 255, 255) : cols[e.kind % 3];
    c.y -= r * 0.15f * pulse; // hop on the beat
    if (e.kind == 0) {
        dl->AddCircleFilled(c, r, scale_rgb(col, 0.35f), 32);
        // noise bars that change every frame of game time
        const int bars = 7;
        for (int k = 0; k < bars; ++k) {
            const float h = std::fmod(std::sin(static_cast<float>(k) * 12.9898f + std::floor(t * 24.0f) * 78.233f) * 43758.5453f, 1.0f);
            const float y = c.y - r + (static_cast<float>(k) + 0.5f) * (2.0f * r / bars);
            const float half = std::sqrt(std::max(0.0f, r * r - (y - c.y) * (y - c.y)));
            const float x0 = c.x - half + std::abs(h) * half;
            dl->AddRectFilled(ImVec2(x0, y - r * 0.06f), ImVec2(c.x + half * (0.4f + std::abs(h) * 0.6f), y + r * 0.06f), scale_rgb(col, 0.6f + std::abs(h) * 0.6f));
        }
        dl->AddCircle(c, r, col, 32, std::max(1.0f, r * 0.06f));
    } else if (e.kind == 1) {
        // RGB-split diamond
        const ImU32 rgb[3] = {IM_COL32(255, 40, 80, 150), IM_COL32(40, 255, 120, 150), IM_COL32(60, 120, 255, 150)};
        for (int k = 0; k < 3; ++k) {
            const float off = (static_cast<float>(k) - 1.0f) * r * 0.12f * (0.5f + pulse);
            const ImVec2 q(c.x + off, c.y);
            dl->AddQuadFilled(ImVec2(q.x, q.y - r), ImVec2(q.x + r * 0.75f, q.y), ImVec2(q.x, q.y + r), ImVec2(q.x - r * 0.75f, q.y), e.hit > 0 ? col : rgb[k]);
        }
        dl->AddQuad(ImVec2(c.x, c.y - r), ImVec2(c.x + r * 0.75f, c.y), ImVec2(c.x, c.y + r), ImVec2(c.x - r * 0.75f, c.y), col, std::max(1.0f, r * 0.05f));
    } else {
        // feedback tunnel: rings shrinking into the centre, slowly turning
        for (int k = 6; k >= 1; --k) {
            const float rr = r * static_cast<float>(k) / 6.0f;
            dl->AddCircleFilled(ImVec2(c.x + std::sin(t * 2.0f + k) * r * 0.05f, c.y), rr, scale_rgb(col, 0.25f + 0.13f * static_cast<float>(6 - k)), 24);
        }
    }
    // eyes
    const float ex = r * 0.28f, ey = r * 0.1f, er = std::max(1.5f, r * 0.1f);
    dl->AddCircleFilled(ImVec2(c.x - ex, c.y - ey), er, IM_COL32(255, 255, 255, 235), 12);
    dl->AddCircleFilled(ImVec2(c.x + ex, c.y - ey), er, IM_COL32(255, 255, 255, 235), 12);
    dl->AddCircleFilled(ImVec2(c.x - ex, c.y - ey), er * 0.5f, IM_COL32(0, 0, 0, 255), 8);
    dl->AddCircleFilled(ImVec2(c.x + ex, c.y - ey), er * 0.5f, IM_COL32(0, 0, 0, 255), 8);
}

void draw_tape(ImDrawList* dl, ImVec2 c, float r, float t) {
    const theme::Palette& pal = theme::c();
    c.y += std::sin(t * 3.0f) * r * 0.15f;
    const ImVec2 a(c.x - r, c.y - r * 0.62f), b(c.x + r, c.y + r * 0.62f);
    dl->AddRectFilled(a, b, scale_rgb(pal.maze_tape, 0.35f), r * 0.12f);
    dl->AddRect(a, b, pal.maze_tape, r * 0.12f, 0, std::max(1.0f, r * 0.06f));
    for (int k = -1; k <= 1; k += 2) {
        const ImVec2 w(c.x + static_cast<float>(k) * r * 0.45f, c.y - r * 0.05f);
        dl->AddCircle(w, r * 0.22f, pal.maze_tape, 12, std::max(1.0f, r * 0.05f));
        const float an = t * 4.0f;
        dl->AddLine(ImVec2(w.x + std::cos(an) * r * 0.2f, w.y + std::sin(an) * r * 0.2f), ImVec2(w.x - std::cos(an) * r * 0.2f, w.y - std::sin(an) * r * 0.2f),
                    pal.maze_tape, std::max(1.0f, r * 0.04f));
    }
}

} // namespace

void Gui::maze_panel(app::App& app, realtime::FrameContext& ctx) {
    ImGui::SetNextWindowSize(ImVec2(640, 560), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin(panel_title("Signal Maze"), &show_maze_, ImGuiWindowFlags_NoNavInputs | ImGuiWindowFlags_NoScrollbar)) {
        ImGui::End();
        return;
    }
    const ImGuiIO& io = ImGui::GetIO();
    const bool focused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && !io.WantTextInput;
    if (focused) game_focused_ = true; // the shared game gate: single-key shortcuts and learned keys pause
    const theme::Palette& pal = theme::c();
    const double beats = app.beats();
    const float beat_frac = static_cast<float>(beats - std::floor(beats));
    const float pulse = std::max(0.0f, 1.0f - beat_frac * 4.0f);

    ImGui::Checkbox(tr("Walls show the program"), &maze_program_walls_);
    ImGui::SameLine();
    ImGui::Checkbox(tr("Map"), &maze_map_);
    ImGui::SameLine();
    ImGui::TextDisabled("(?)");
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip(tr("Up / Down or W / S: move   Left / Right: turn   A / D: step sideways\n"
                          "Z: shoot (hold)   X: shock pulse (recharges in 16 beats)   M: map\n\n"
                          "Collect every tape, then find the exit.\n"
                          "The walls are your live show. Enemies hop on the beat;\n"
                          "a shot right on the beat does double damage (JUST)."));

    game::MazeInput in;
    if (focused) {
        const auto key = [](ImGuiKey k) { return ImGui::IsKeyDown(k) ? 1.0f : 0.0f; };
        in.forward = key(ImGuiKey_UpArrow) + key(ImGuiKey_W) - key(ImGuiKey_DownArrow) - key(ImGuiKey_S);
        in.turn = key(ImGuiKey_RightArrow) - key(ImGuiKey_LeftArrow);
        in.strafe = key(ImGuiKey_D) - key(ImGuiKey_A);
        in.shoot = ImGui::IsKeyDown(ImGuiKey_Z);
        in.pulse = ImGui::IsKeyPressed(ImGuiKey_X, false);
        if (ImGui::IsKeyPressed(ImGuiKey_M, false)) maze_map_ = !maze_map_;
        if (ImGui::IsKeyPressed(ImGuiKey_Z, false)) {
            if (maze_.mode() == game::MazeMode::Title || maze_.mode() == game::MazeMode::GameOver) {
                maze_.start(static_cast<std::uint32_t>(beats * 1000.0) * 2654435761u + 7u);
                in.shoot = false;
            } else if (maze_.mode() == game::MazeMode::Cleared) {
                maze_.next_level();
                in.shoot = false;
            }
        }
    }
    const bool paused = !focused && maze_.mode() == game::MazeMode::Playing;
    if (!paused) maze_.update(io.DeltaTime, in, beats);

    // --- view: 4:3, centred ---
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    float vw = avail.x, vh = avail.x * 0.75f;
    if (vh > avail.y) {
        vh = std::max(avail.y, 60.0f);
        vw = vh / 0.75f;
    }
    ImVec2 o = ImGui::GetCursorScreenPos();
    o.x += (avail.x - vw) * 0.5f;
    ImGui::SetCursorScreenPos(o);
    ImGui::InvisibleButton("##view", ImVec2(std::max(vw, 1.0f), std::max(vh, 1.0f))); // click to focus
    const ImVec2 o2(o.x + vw, o.y + vh);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->PushClipRect(o, o2, true);
    const float horizon = o.y + vh * 0.5f;
    const float t = maze_.time();

    // ceiling and floor, with floor lines that flash on the beat
    dl->AddRectFilledMultiColor(o, ImVec2(o2.x, horizon), pal.maze_sky, pal.maze_sky, pal.maze_fog, pal.maze_fog);
    dl->AddRectFilledMultiColor(ImVec2(o.x, horizon), o2, pal.maze_fog, pal.maze_fog, pal.maze_floor, pal.maze_floor);
    for (int k = 1; k <= 10; ++k) {
        const float d = static_cast<float>(k);
        const float y = horizon + vh * 0.5f / d;
        dl->AddLine(ImVec2(o.x, y), ImVec2(o2.x, y), scale_rgb(pal.maze_accent, 1.0f, (0.08f + 0.25f * pulse) / d), 1.0f);
    }

    const int columns = std::clamp(static_cast<int>(vw / 2.0f), 40, kMaxColumns);
    std::array<float, kMaxColumns> zbuf{};
    const float plane = std::tan(kFov * 0.5f);
    const float colw = vw / static_cast<float>(columns);
    const D3D12_GPU_DESCRIPTOR_HANDLE prog = image_for(app, ctx, &app.runtime().output(), 1);
    const bool open = maze_.exit_open();
    for (int x = 0; x < columns; ++x) {
        const float cam = (2.0f * (static_cast<float>(x) + 0.5f) / static_cast<float>(columns) - 1.0f);
        const float ray = maze_.angle() + std::atan(cam * plane);
        game::RayHit h = maze_.cast(ray);
        const float dist = std::max(h.dist * std::cos(ray - maze_.angle()), 0.05f); // no fish-eye
        zbuf[static_cast<std::size_t>(x)] = dist;
        const float wall_h = vh / (dist * plane * 2.0f) * 1.0f;
        float top = horizon - wall_h * 0.5f, bottom = horizon + wall_h * 0.5f;
        float v0 = 0.0f, v1 = 1.0f;
        if (top < o.y) {
            v0 = (o.y - top) / wall_h;
            top = o.y;
        }
        if (bottom > o2.y) {
            v1 = 1.0f - (bottom - o2.y) / wall_h;
            bottom = o2.y;
        }
        const float x0 = o.x + static_cast<float>(x) * colw, x1 = x0 + colw + 0.5f;
        const float fog = std::clamp(dist / 9.0f, 0.0f, 1.0f);
        const float shade = (h.side ? 0.72f : 1.0f) * (1.0f + 0.25f * pulse);
        ImU32 tint = h.tile == game::Tile::Accent ? pal.maze_accent : pal.maze_wall;
        if (h.tile == game::Tile::Exit) tint = open ? scale_rgb(pal.maze_exit, 0.7f + 0.6f * pulse) : scale_rgb(pal.maze_exit, 0.25f);
        if (maze_program_walls_ && h.tile != game::Tile::Exit) {
            dl->AddImage(static_cast<ImTextureID>(prog.ptr), ImVec2(x0, top), ImVec2(x1, bottom), ImVec2(h.u, v0), ImVec2(h.u + 1.0f / 64.0f, v1),
                         scale_rgb(tint, shade));
            // a faint panel colour and frame lines keep the walls readable where the program is black
            const float edge = std::min(h.u, 1.0f - h.u);
            dl->AddRectFilled(ImVec2(x0, top), ImVec2(x1, bottom), scale_rgb(tint, shade, edge < 0.03f ? 0.75f : 0.14f));
        } else {
            // plain neon panels: a bright frame line near each face edge
            const float edge = std::min(h.u, 1.0f - h.u);
            dl->AddRectFilled(ImVec2(x0, top), ImVec2(x1, bottom), scale_rgb(tint, shade * (edge < 0.05f ? 0.9f : 0.3f)));
        }
        dl->AddRectFilled(ImVec2(x0, top), ImVec2(x1, bottom), scale_rgb(pal.maze_fog, 1.0f, fog));
    }

    // sprites (enemies, tapes), far to near, clipped to the columns where they are in front of the wall
    struct Spr {
        float depth, sx, size;
        int kind; // -1 tape, else enemy index
    };
    std::array<Spr, game::Maze::kMaxEnemies + game::Maze::kMaxTapes> sprites{};
    int ns = 0;
    const float ca = std::cos(maze_.angle()), sa = std::sin(maze_.angle());
    const auto project = [&](float wx, float wy, float scale, int kind) {
        const float rx = wx - maze_.px(), ry = wy - maze_.py();
        const float depth = rx * ca + ry * sa;
        const float lateral = -rx * sa + ry * ca;
        if (depth < 0.15f) return;
        const float sx = o.x + vw * 0.5f * (1.0f + lateral / (depth * plane));
        sprites[static_cast<std::size_t>(ns++)] = {depth, sx, vh / (depth * plane * 2.0f) * scale, kind};
    };
    for (int i = 0; i < game::Maze::kMaxEnemies; ++i) {
        const game::Enemy& e = maze_.enemies()[static_cast<std::size_t>(i)];
        if (e.alive) project(e.x, e.y, e.kind == 2 ? 0.7f : 0.5f, i);
    }
    for (const game::Tape& tp : maze_.tapes())
        if (tp.alive && !tp.taken) project(static_cast<float>(tp.cx) + 0.5f, static_cast<float>(tp.cy) + 0.5f, 0.25f, -1);
    std::sort(sprites.begin(), sprites.begin() + ns, [](const Spr& a, const Spr& b) { return a.depth > b.depth; });
    for (int k = 0; k < ns; ++k) {
        const Spr& s = sprites[static_cast<std::size_t>(k)];
        const float r = s.size * 0.5f;
        // visible column spans
        const int c0 = std::clamp(static_cast<int>((s.sx - r - o.x) / colw), 0, columns - 1);
        const int c1 = std::clamp(static_cast<int>((s.sx + r - o.x) / colw), 0, columns - 1);
        int c = c0;
        while (c <= c1) {
            while (c <= c1 && zbuf[static_cast<std::size_t>(c)] < s.depth) ++c;
            const int start = c;
            while (c <= c1 && zbuf[static_cast<std::size_t>(c)] >= s.depth) ++c;
            if (c == start) continue;
            dl->PushClipRect(ImVec2(o.x + static_cast<float>(start) * colw, o.y), ImVec2(o.x + static_cast<float>(c) * colw, o2.y), true);
            const ImVec2 at(s.sx, horizon + (s.kind < 0 ? vh * 0.25f / (s.depth * plane * 2.0f) : 0.0f));
            if (s.kind < 0) draw_tape(dl, at, r, t);
            else draw_enemy(dl, maze_.enemies()[static_cast<std::size_t>(s.kind)], at, r, t, pulse);
            const float fog = std::clamp(s.depth / 9.0f, 0.0f, 1.0f);
            if (fog > 0.05f) dl->AddRectFilled(ImVec2(s.sx - r * 1.2f, at.y - r * 1.3f), ImVec2(s.sx + r * 1.2f, at.y + r * 1.3f), scale_rgb(pal.maze_fog, 1.0f, fog * 0.9f));
            dl->PopClipRect();
        }
    }

    // the emitter, crosshair and muzzle flash; the crosshair lights up inside the JUST window
    const ImVec2 mid(o.x + vw * 0.5f, horizon);
    const bool just_window = std::min(beat_frac, 1.0f - beat_frac) < game::kMazeJustWindow;
    const ImU32 cross = just_window ? pal.maze_exit : pal.maze_hud;
    const float cs = std::max(6.0f, vh * 0.02f);
    dl->AddLine(ImVec2(mid.x - cs, mid.y), ImVec2(mid.x - cs * 0.35f, mid.y), cross, 2.0f);
    dl->AddLine(ImVec2(mid.x + cs * 0.35f, mid.y), ImVec2(mid.x + cs, mid.y), cross, 2.0f);
    dl->AddLine(ImVec2(mid.x, mid.y - cs), ImVec2(mid.x, mid.y - cs * 0.35f), cross, 2.0f);
    dl->AddLine(ImVec2(mid.x, mid.y + cs * 0.35f), ImVec2(mid.x, mid.y + cs), cross, 2.0f);
    if (maze_.muzzle() > 0.0f) {
        dl->AddCircleFilled(mid, cs * 2.5f * maze_.muzzle(), scale_rgb(pal.maze_tape, 1.0f, 0.35f * maze_.muzzle()), 24);
        dl->AddLine(ImVec2(mid.x, o2.y - vh * 0.12f), mid, scale_rgb(pal.maze_tape, 1.0f, maze_.muzzle()), std::max(2.0f, vh * 0.006f));
    }
    {
        const float gw = vw * 0.09f, gh = vh * 0.16f, bob = std::sin(t * 6.0f) * vh * 0.004f;
        const ImVec2 b0(mid.x - gw, o2.y + bob), b1(mid.x + gw, o2.y + bob), t0(mid.x - gw * 0.35f, o2.y - gh + bob), t1(mid.x + gw * 0.35f, o2.y - gh + bob);
        dl->AddQuadFilled(b0, t0, t1, b1, scale_rgb(pal.maze_hud, 0.18f));
        dl->AddQuad(b0, t0, t1, b1, scale_rgb(pal.maze_hud, 0.7f), 2.0f);
        dl->AddCircleFilled(ImVec2(mid.x, o2.y - gh * 0.75f + bob), gw * 0.22f, scale_rgb(pal.maze_tape, 0.5f + 0.5f * pulse + maze_.muzzle()), 16);
    }
    if (maze_.pulse_wave() > 0.0f)
        dl->AddCircle(mid, (1.0f - maze_.pulse_wave()) * vw * 0.7f, scale_rgb(pal.maze_tape, 1.0f, maze_.pulse_wave()), 48, 6.0f * maze_.pulse_wave());
    if (maze_.hurt() > 0.0f) dl->AddRectFilled(o, o2, scale_rgb(pal.maze_enemy_b, 1.0f, maze_.hurt() * 0.35f));

    // HUD
    const float fs = std::clamp(vh * 0.045f, 12.0f, 40.0f);
    char buf[96];
    std::snprintf(buf, sizeof buf, "LV %d   SCORE %d", maze_.level(), maze_.score());
    maze_text(dl, fs, ImVec2(o.x + fs * 0.5f, o.y + fs * 0.4f), pal.maze_hud, buf, false);
    for (int k = 0; k < 5; ++k) {
        const ImVec2 a(o.x + fs * 0.5f + static_cast<float>(k) * fs * 0.8f, o2.y - fs * 1.2f);
        dl->AddRectFilled(a, ImVec2(a.x + fs * 0.6f, a.y + fs * 0.6f), k < maze_.hp() ? pal.maze_enemy_b : scale_rgb(pal.maze_hud, 0.25f), 2.0f);
    }
    std::snprintf(buf, sizeof buf, "TAPES %d / %d", maze_.tapes_taken(), maze_.tapes_needed());
    maze_text(dl, fs, ImVec2(o2.x - fs * 7.5f, o2.y - fs * 1.4f), open ? pal.maze_exit : pal.maze_tape, buf, false);
    // shock pulse charge and the beat
    const float pr = maze_.pulse_ready();
    dl->AddRectFilled(ImVec2(o.x + vw * 0.35f, o2.y - fs * 0.5f), ImVec2(o.x + vw * (0.35f + 0.3f * pr), o2.y - fs * 0.25f), pr >= 1.0f ? pal.maze_tape : scale_rgb(pal.maze_tape, 0.4f));
    dl->AddRectFilled(ImVec2(mid.x - fs * 0.25f, o.y + fs * 0.3f), ImVec2(mid.x + fs * 0.25f, o.y + fs * 0.8f), scale_rgb(pal.maze_exit, 1.0f, pulse));

    // map
    if (maze_map_) {
        const int n = maze_.size();
        const float cell = std::min(vw, vh) * 0.3f / static_cast<float>(n);
        const ImVec2 m0(o2.x - cell * static_cast<float>(n) - fs * 0.4f, o.y + fs * 0.4f);
        dl->AddRectFilled(m0, ImVec2(m0.x + cell * n, m0.y + cell * n), IM_COL32(0, 0, 0, 150));
        for (int y = 0; y < n; ++y)
            for (int x = 0; x < n; ++x) {
                const game::Tile tl = maze_.tile(x, y);
                if (tl == game::Tile::Empty) continue;
                const ImU32 c = tl == game::Tile::Exit ? pal.maze_exit : tl == game::Tile::Accent ? scale_rgb(pal.maze_accent, 0.6f) : scale_rgb(pal.maze_hud, 0.35f);
                dl->AddRectFilled(ImVec2(m0.x + x * cell, m0.y + y * cell), ImVec2(m0.x + (x + 1) * cell, m0.y + (y + 1) * cell), c);
            }
        for (const game::Tape& tp : maze_.tapes())
            if (tp.alive && !tp.taken) dl->AddCircleFilled(ImVec2(m0.x + (tp.cx + 0.5f) * cell, m0.y + (tp.cy + 0.5f) * cell), cell * 0.3f, pal.maze_tape, 8);
        const ImVec2 pp(m0.x + maze_.px() * cell, m0.y + maze_.py() * cell);
        dl->AddCircleFilled(pp, cell * 0.4f, pal.maze_hud, 8);
        dl->AddLine(pp, ImVec2(pp.x + ca * cell * 1.2f, pp.y + sa * cell * 1.2f), pal.maze_hud, 1.5f);
    }

    // popups
    for (const game::MazePopup& p : maze_.popups()) {
        if (!p.alive) continue;
        const float a = std::clamp(1.0f - p.age / 1.2f, 0.0f, 1.0f);
        const char* label = "";
        ImU32 col = pal.maze_hud;
        switch (p.kind) {
        case game::MazePopup::Kind::Just: label = "JUST!"; col = pal.maze_exit; break;
        case game::MazePopup::Kind::Tape: label = "TAPE"; col = pal.maze_tape; break;
        case game::MazePopup::Kind::Open: label = tr("EXIT OPEN"); col = pal.maze_exit; break;
        case game::MazePopup::Kind::Hurt: label = "NOISE!"; col = pal.maze_enemy_b; break;
        case game::MazePopup::Kind::Clear: label = "CLEAR!"; col = pal.maze_exit; break;
        }
        maze_text(dl, fs * 1.6f, ImVec2(mid.x, horizon - vh * 0.18f - p.age * fs * 2.0f), scale_rgb(col, 1.0f, a), label);
    }

    // title, game over and level clear screens
    if (maze_.mode() != game::MazeMode::Playing) {
        dl->AddRectFilled(o, o2, scale_rgb(pal.maze_sky, 1.0f, 0.55f));
        const char* head = "SIGNAL MAZE";
        if (maze_.mode() == game::MazeMode::GameOver) head = "SIGNAL LOST";
        if (maze_.mode() == game::MazeMode::Cleared) head = "LEVEL CLEAR";
        maze_text(dl, fs * 2.6f, ImVec2(mid.x, horizon - fs * 2.0f), scale_rgb(pal.maze_exit, 0.8f + 0.4f * pulse), head);
        if (maze_.mode() != game::MazeMode::Title) {
            std::snprintf(buf, sizeof buf, "SCORE %d", maze_.score());
            maze_text(dl, fs * 1.2f, ImVec2(mid.x, horizon), pal.maze_hud, buf);
        }
        const char* sub = maze_.mode() == game::MazeMode::Cleared ? tr("Z: next level") : tr("Click here, then Z to start");
        maze_text(dl, fs, ImVec2(mid.x, horizon + fs * 2.0f), pal.maze_hud, sub);
    } else if (paused) {
        maze_text(dl, fs, ImVec2(mid.x, o.y + vh * 0.12f), pal.maze_hud, tr("Paused: click to play"));
    }
    dl->PopClipRect();
    ImGui::End();
}

} // namespace vjjjj::shell
