// Beat Barrage (ADR-040): a bullet-pattern shooter tab drawn as pixel art. The boss is the owner's
// drawing and fires on the project's beat clock; the live program output can be the background.
#include "../game/barrage.hpp"
#include "../gui_common.hpp"

namespace vjjjj::shell {

namespace {

ImVec2 to_screen(ImVec2 o, float s, game::Vec2 p) { return ImVec2(o.x + p.x * s, o.y + p.y * s); }

ImU32 bullet_colour(int index, bool party, float time, int i) {
    if (party) { // rainbow, a different hue per bullet, drifting
        float r, g, b;
        ImGui::ColorConvertHSVtoRGB(std::fmod(time * 0.6f + static_cast<float>(i) * 0.013f, 1.0f), 0.75f, 1.0f, r, g, b);
        return ImGui::GetColorU32(ImVec4(r, g, b, 1.0f));
    }
    const theme::Palette& p = theme::c();
    const ImU32 cols[4] = {p.game_bullet_a, p.game_bullet_b, p.game_bullet_c, p.game_bullet_d};
    return cols[index & 3];
}

// Pixel-art sprites: '#' = main colour, 'o' = second colour, '.' = empty. One art pixel is
// kArtPixel game units; sprites are snapped to that grid so every dot stays crisp.
constexpr float kArtPixel = 2.0f;
constexpr const char* kBulletSmall[] = {".###.", "#ooo#", "#ooo#", "#ooo#", ".###."};
constexpr const char* kBulletMedium[] = {"..###..", ".#####.", "##ooo##", "##ooo##", "##ooo##", ".#####.", "..###.."};
constexpr const char* kBulletLarge[] = {"..#####..", ".#######.", "###ooo###", "##ooooo##", "##ooooo##",
                                        "##ooooo##", "###ooo###", ".#######.", "..#####.."};
constexpr const char* kShip[] = {"....#....", "...###...", "...#o#...", "..##o##..", "..#ooo#..",
                                 ".##ooo##.", "##.ooo.##", "#..###..#", "...#.#..."};
constexpr const char* kHitbox[] = {".#.", "#o#", ".#."};

// Draws a sprite centred on `c` (screen), `d` screen pixels per art pixel; rows as runs.
template <std::size_t N>
void sprite(ImDrawList* dl, const char* const (&rows)[N], ImVec2 c, float d, ImU32 main, ImU32 second) {
    const int w = static_cast<int>(std::strlen(rows[0]));
    const float x0 = std::floor(c.x / d - static_cast<float>(w) * 0.5f + 0.5f) * d;
    const float y0 = std::floor(c.y / d - static_cast<float>(N) * 0.5f + 0.5f) * d;
    for (std::size_t y = 0; y < N; ++y) {
        int x = 0;
        while (x < w) {
            const char ch = rows[y][x];
            int e = x + 1;
            while (e < w && rows[y][e] == ch) ++e;
            if (ch != '.') {
                const float fy = static_cast<float>(y);
                dl->AddRectFilled(ImVec2(x0 + static_cast<float>(x) * d, y0 + fy * d), ImVec2(x0 + static_cast<float>(e) * d, y0 + (fy + 1) * d),
                                  ch == '#' ? main : second);
            }
            x = e;
        }
    }
}

// A ring of dots (Bass Drop, sparks, the beat ring around the boss).
void dot_ring(ImDrawList* dl, ImVec2 c, float radius, float d, ImU32 col) {
    const int n = std::clamp(static_cast<int>(radius * 6.2832f / (d * 2.5f)), 8, 400);
    for (int i = 0; i < n; ++i) {
        const float a = 6.2832f * static_cast<float>(i) / static_cast<float>(n);
        const float x = std::floor((c.x + std::cos(a) * radius) / d) * d, y = std::floor((c.y + std::sin(a) * radius) / d) * d;
        dl->AddRectFilled(ImVec2(x, y), ImVec2(x + d, y + d), col);
    }
}

void centered(ImDrawList* dl, ImFont* font, float size, ImVec2 at, ImU32 col, const char* text) {
    const ImVec2 ts = font->CalcTextSizeA(size, FLT_MAX, 0.0f, text);
    dl->AddText(font, size, ImVec2(at.x - ts.x * 0.5f, at.y - ts.y * 0.5f), col, text);
}

} // namespace

void Gui::game_panel(app::App& app, realtime::FrameContext& ctx) {
    ImGui::SetNextWindowSize(ImVec2(520, 620), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin(panel_title("Beat Barrage"), &show_game_, ImGuiWindowFlags_NoNavInputs | ImGuiWindowFlags_NoScrollbar)) {
        game_focused_ = false;
        ImGui::End();
        return;
    }
    const ImGuiIO& io = ImGui::GetIO();
    game_focused_ = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && !io.WantTextInput;
    const theme::Palette& pal = theme::c();
    const float beats = static_cast<float>(app.beats());
    const control::AudioFeatures& audio = app.audio();

    // --- toolbar ---
    ImGui::Checkbox(tr("Program as background"), &game_bg_program_);
    ImGui::SameLine();
    ImGui::TextDisabled("(?)");
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip(tr("Arrows: move   Shift: focus (slow, shows your hitbox)\n"
                          "Z: shoot / start   X: Bass Drop (clears bullets)\n\n"
                          "The boss fires on the project's beat: change the BPM, change the game.\n"
                          "Louder audio = denser waves.\n"
                          "A Bass Drop right on the beat is a JUST: free, and it hurts the boss.\n"
                          "Grazing bullets fills HYPE. Full HYPE = FEVER.\n"
                          "There is one more thing. It has something to do with this app's name."));
    ImGui::SameLine();
    ImGui::TextDisabled(tr("%.1f BPM"), app.doc().settings.bpm);

    // --- input ---
    game::Input in;
    if (game_focused_) {
        in.dx = (ImGui::IsKeyDown(ImGuiKey_RightArrow) ? 1.0f : 0.0f) - (ImGui::IsKeyDown(ImGuiKey_LeftArrow) ? 1.0f : 0.0f);
        in.dy = (ImGui::IsKeyDown(ImGuiKey_DownArrow) ? 1.0f : 0.0f) - (ImGui::IsKeyDown(ImGuiKey_UpArrow) ? 1.0f : 0.0f);
        in.focus = io.KeyShift;
        in.shoot = ImGui::IsKeyDown(ImGuiKey_Z);
        in.bomb = ImGui::IsKeyPressed(ImGuiKey_X, false);
        for (ImWchar c : io.InputQueueCharacters)
            if (c < 128) game_.type(static_cast<char>(c));
        if (game_.mode() != game::Mode::Playing && ImGui::IsKeyPressed(ImGuiKey_Z, false)) {
            // seeded from the beat clock: a different game each time, reproducible in tests
            game_.start(static_cast<std::uint32_t>(app.beats() * 1000.0) * 2654435761u + 1u);
            in.shoot = false;
        }
    }
    const bool paused = !game_focused_ && game_.mode() == game::Mode::Playing;
    if (!paused) game_.update(io.DeltaTime, in, app.beats(), audio.active ? audio.level : 0.0f);

    // --- field placement: fit 384x448 into the window, centred ---
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float s = std::max(0.1f, std::min(avail.x / game::kFieldW, avail.y / game::kFieldH));
    const ImVec2 size(game::kFieldW * s, game::kFieldH * s);
    ImVec2 o = ImGui::GetCursorScreenPos();
    o.x += (avail.x - size.x) * 0.5f;
    ImGui::SetCursorScreenPos(o);
    ImGui::InvisibleButton("##field", size); // click to focus
    const ImVec2 o2(o.x + size.x, o.y + size.y);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->PushClipRect(o, o2, true);

    // background: the live program output (cropped to the field's shape) or a plain field
    if (game_bg_program_) {
        const float aspect = static_cast<float>(app.doc().settings.width) / static_cast<float>(app.doc().settings.height);
        const float field_aspect = game::kFieldW / game::kFieldH;
        const float u = std::clamp(field_aspect / aspect, 0.0f, 1.0f);
        const D3D12_GPU_DESCRIPTOR_HANDLE h = image_for(app, ctx, &app.runtime().output(), 1);
        dl->AddImage(static_cast<ImTextureID>(h.ptr), o, o2, ImVec2(0.5f - u * 0.5f, 0), ImVec2(0.5f + u * 0.5f, 1));
    }
    dl->AddRectFilled(o, o2, game_bg_program_ ? theme::with_alpha(pal.game_bg, 0.72f) : pal.game_bg);

    const float t = game_.time();
    const float beat_frac = beats - std::floor(beats);
    const float pulse = std::max(0.0f, 1.0f - beat_frac * 4.0f); // flashes on each beat
    ImFont* font = ImGui::GetFont();
    const float fs = ImGui::GetFontSize();

    const float d = std::max(2.0f, std::round(kArtPixel * s)); // screen pixels per art pixel (chunky even in a small tab)

    // player shots
    for (const game::Shot& sh : game_.shots()) {
        if (!sh.alive) continue;
        const ImVec2 p = to_screen(o, s, sh.p);
        const float x = std::floor(p.x / d) * d, y = std::floor(p.y / d) * d;
        dl->AddRectFilled(ImVec2(x, y - 3 * d), ImVec2(x + d, y + 3 * d), pal.game_shot);
    }

    // enemy bullets (under the boss so it stays readable while it fires; the ship and its hitbox go on top)
    {
        int i = 0;
        for (const game::Bullet& b : game_.bullets()) {
            ++i;
            if (!b.alive) continue;
            const ImVec2 p = to_screen(o, s, b.p);
            const ImU32 col = bullet_colour(b.colour, game_.party(), t, i);
            const ImU32 core = audio.beat > 0.6f ? col : pal.game_bullet_core; // cores flash on a loud kick
            if (b.r < 4.75f) sprite(dl, kBulletSmall, p, d, col, core);
            else if (b.r < 6.75f) sprite(dl, kBulletMedium, p, d, col, core);
            else sprite(dl, kBulletLarge, p, d, col, core);
        }
    }

    // boss: the owner's drawing as pixel art; it sways (party mode: spins) and hops on the kick
    {
        const game::Vec2 b = game_.boss();
        ImVec2 c = to_screen(o, s, b);
        c.y -= std::round(3.0f * pulse) * d;              // a small hop on each beat, in whole dots
        const float half = std::round(64.0f * s / d) * d; // sprite half size, on the dot grid
        const float a = game_.party() ? game_.boss_angle() : 0.12f * std::sin(game_.boss_angle() * 2.0f);
        const ImU32 tint = game_.boss_flash() > 0.5f ? pal.game_hitbox : pal.game_bullet_core; // red flash when hit
        const EmbeddedImage& img = boss_.ready ? boss_ : logo_;
        if (img.ready) {
            ImVec2 q[4];
            for (int i = 0; i < 4; ++i) {
                const float ang = a + 3.14159265f * (1.25f + 0.5f * static_cast<float>(i));
                q[i] = ImVec2(c.x + std::cos(ang) * half * 1.41421f, c.y + std::sin(ang) * half * 1.41421f);
            }
            dl->AddImageQuad(static_cast<ImTextureID>(img.gpu.ptr), q[0], q[1], q[2], q[3], ImVec2(0, 0), ImVec2(1, 0), ImVec2(1, 1),
                             ImVec2(0, 1), tint);
        } else {
            dl->AddRectFilled(ImVec2(c.x - half * 0.5f, c.y - half * 0.5f), ImVec2(c.x + half * 0.5f, c.y + half * 0.5f), pal.game_frame);
        }
        if (pulse > 0.25f)
            dot_ring(dl, to_screen(o, s, b), (60.0f + 30.0f * (1.0f - pulse)) * s, d, theme::with_alpha(pal.game_frame, pulse));
    }

    // player
    if (game_.mode() == game::Mode::Playing) {
        const ImVec2 p = to_screen(o, s, game_.player());
        const bool blink = game_.invulnerable() > 0.0f && std::fmod(t * 12.0f, 1.0f) < 0.5f;
        if (!blink) sprite(dl, kShip, p, d, pal.game_player, theme::with_alpha(pal.game_shot, 0.6f + 0.4f * pulse));
        if (game_.focused()) {
            dot_ring(dl, p, game::kGrazeRadius * s, d, theme::with_alpha(pal.game_hitbox, 0.4f));
            sprite(dl, kHitbox, p, d, pal.game_hitbox, pal.game_bullet_core);
        }
    }

    // Bass Drop ring
    if (game_.bomb_wave() > 0.0f) {
        const ImVec2 p = to_screen(o, s, game_.player());
        const float w = game_.bomb_wave();
        const ImU32 col = theme::with_alpha(pal.game_shot, std::max(0.0f, 1.0f - w / 700.0f));
        dot_ring(dl, p, w * s, d * 2.0f, col);
        dot_ring(dl, p, w * s * 0.92f, d, col);
    }

    // popups
    for (const game::Popup& q : game_.popups()) {
        if (!q.alive) continue;
        const float k = 1.0f - q.age / 1.5f;
        ImVec2 p = to_screen(o, s, q.p);
        p.y -= q.age * 30.0f * s;
        const ImU32 col = theme::with_alpha(pal.game_text, k);
        switch (q.kind) {
        case game::Popup::Kind::Just: centered(dl, font, fs * 2.0f, p, theme::with_alpha(pal.game_bullet_d, k), "JUST!"); break;
        case game::Popup::Kind::Hit: centered(dl, font, fs * 1.6f, p, theme::with_alpha(pal.game_hitbox, k), "OUCH"); break;
        case game::Popup::Kind::Fever: centered(dl, font, fs * 2.2f, p, theme::with_alpha(pal.game_bullet_a, k), "FEVER!!"); break;
        case game::Popup::Kind::Party:
            centered(dl, font, fs * 2.4f, ImVec2((o.x + o2.x) * 0.5f, (o.y + o2.y) * 0.5f), bullet_colour(0, true, t, 0),
                     game_.party() ? "PARTY MODE" : "party's over");
            break;
        case game::Popup::Kind::Phase: {
            const std::string name = std::format("~ {} ~", game_.phase_name());
            centered(dl, font, fs * 1.4f, ImVec2((o.x + o2.x) * 0.5f, o.y + size.y * 0.42f), col, name.c_str());
            break;
        }
        case game::Popup::Kind::Spark: dot_ring(dl, p, (4.0f + q.age * 30.0f) * s, d, theme::with_alpha(pal.game_bullet_d, k)); break;
        }
    }

    // HUD
    if (game_.mode() == game::Mode::Playing) {
        const float pad = 6.0f;
        const float bar_w = size.x - 2 * pad;
        dl->AddRectFilled(ImVec2(o.x + pad, o.y + pad), ImVec2(o.x + pad + bar_w * std::max(0.0f, game_.boss_hp()), o.y + pad + 4),
                          pal.game_hitbox);
        // all text at the top: the player lives near the bottom edge
        const std::string top = std::format("{}  loop {}", game_.phase_name(), game_.loop() + 1);
        dl->AddText(ImVec2(o.x + pad, o.y + pad + 6), theme::with_alpha(pal.game_text, 0.8f), top.c_str());
        const std::string score = std::format("{}  HI {}", game_.score(), game_.hi_score());
        const float sw = ImGui::CalcTextSize(score.c_str()).x;
        dl->AddText(ImVec2(o2.x - pad - sw, o.y + pad + 6), pal.game_text, score.c_str());
        const std::string hud = std::format("LIFE {}  DROP {}  GRAZE {}  JUST {}", game_.lives(), game_.bombs(), game_.graze(), game_.justs());
        dl->AddText(ImVec2(o.x + pad, o.y + pad + 8 + fs), theme::with_alpha(pal.game_text, 0.8f), hud.c_str());
        // HYPE meter (FEVER when full)
        const float hy = game_.fever() > 0.0f ? game_.fever() / 6.0f : game_.hype();
        dl->AddRectFilled(ImVec2(o.x + pad, o2.y - pad - 4), ImVec2(o.x + pad + bar_w * hy, o2.y - pad),
                          game_.fever() > 0.0f ? bullet_colour(0, true, t, 0) : pal.game_bullet_a);
    } else {
        const ImVec2 c((o.x + o2.x) * 0.5f, o.y + size.y * 0.62f);
        if (game_.mode() == game::Mode::Title) {
            centered(dl, font, fs * 2.6f, c, pal.game_text, "BEAT BARRAGE");
            centered(dl, font, fs, ImVec2(c.x, c.y + fs * 2.2f), theme::with_alpha(pal.game_text, 0.8f), tr("arrows move   Z shoot"));
            centered(dl, font, fs, ImVec2(c.x, c.y + fs * 3.3f), theme::with_alpha(pal.game_text, 0.8f), tr("X bass drop   shift focus"));
        } else {
            centered(dl, font, fs * 2.4f, c, pal.game_hitbox, "GAME OVER");
            const std::string sc = std::format("score {}   hi {}   just {}   graze {}", game_.score(), game_.hi_score(), game_.justs(), game_.graze());
            centered(dl, font, fs, ImVec2(c.x, c.y + fs * 2.2f), pal.game_text, sc.c_str());
        }
        const float blink = 0.5f + 0.5f * pulse;
        centered(dl, font, fs, ImVec2(c.x, c.y + fs * 5.0f), theme::with_alpha(pal.game_text, blink),
                 game_focused_ ? tr("press Z") : tr("click here, then press Z"));
    }
    if (paused) {
        dl->AddRectFilled(o, o2, pal.shade);
        centered(dl, font, fs * 1.6f, ImVec2((o.x + o2.x) * 0.5f, (o.y + o2.y) * 0.5f), pal.game_text, tr("PAUSED - click to play"));
    }
    if (game_.party()) // party mode: the frame cycles colours on every beat
        dl->AddRect(o, o2, bullet_colour(0, true, std::floor(beats) * 0.37f, 0), 0.0f, 0, 3.0f + 4.0f * pulse);
    else
        dl->AddRect(o, o2, theme::with_alpha(pal.game_frame, 0.5f + 0.5f * pulse), 0.0f, 0, 2.0f);
    dl->PopClipRect();
    ImGui::End();
}

} // namespace vjjjj::shell
