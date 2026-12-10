#include "barrage.hpp"

#include <algorithm>
#include <cmath>

namespace vjjjj::shell::game {
namespace {

constexpr float kStep = 1.0f / 120.0f;
constexpr float kPi = 3.14159265f;
constexpr float kSpeed = 210.0f, kFocusSpeed = 90.0f; // player, units per second
constexpr float kBossRadius = 30.0f;
constexpr float kPhaseSeconds = 45.0f; // a phase ends by itself after this long

float len(Vec2 v) { return std::sqrt(v.x * v.x + v.y * v.y); }
float dist2(Vec2 a, Vec2 b) { return (a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y); }

} // namespace

Barrage::Barrage(std::uint32_t seed) { rng_ = seed ? seed : 1u; }

float Barrage::rnd() {
    rng_ ^= rng_ << 13;
    rng_ ^= rng_ >> 17;
    rng_ ^= rng_ << 5;
    return static_cast<float>(rng_ & 0xFFFFFF) / static_cast<float>(0x1000000);
}

void Barrage::start(std::uint32_t seed) {
    const std::uint64_t hi = hi_score_;
    const bool party = party_;
    *this = Barrage(seed);
    hi_score_ = hi;
    party_ = party;
    mode_ = Mode::Playing;
    popup(Popup::Kind::Phase, boss_);
}

const char* Barrage::phase_name() const {
    static const char* names[kPhases] = {"Kick Rings", "Hi-hat Spiral", "Bloom", "Drop Rain"};
    return names[phase_];
}

int Barrage::bullet_count() const {
    int n = 0;
    for (const Bullet& b : bullets_) n += b.alive ? 1 : 0;
    return n;
}

Bullet* Barrage::spawn(Vec2 p, Vec2 v, float r, std::uint8_t colour) {
    for (Bullet& b : bullets_) {
        if (b.alive) continue;
        b = Bullet{p, v, r, 0.0f, 0.0f, colour, true, false};
        return &b;
    }
    return nullptr; // full: the wave is simply thinner
}

void Barrage::popup(Popup::Kind k, Vec2 p) {
    Popup* oldest = &popups_[0];
    for (Popup& q : popups_) {
        if (!q.alive) {
            q = Popup{k, p, 0.0f, true};
            return;
        }
        if (q.age > oldest->age) oldest = &q;
    }
    *oldest = Popup{k, p, 0.0f, true};
}

bool Barrage::type(char c) {
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    for (std::size_t i = 0; i + 1 < typed_.size(); ++i) typed_[i] = typed_[i + 1];
    typed_.back() = c;
    constexpr char code[5] = {'v', 'j', 'j', 'j', 'j'};
    for (std::size_t i = 0; i < typed_.size(); ++i)
        if (typed_[i] != code[i]) return false;
    party_ = !party_;
    typed_ = {};
    popup(Popup::Kind::Party, Vec2{kFieldW * 0.5f, kFieldH * 0.5f});
    return true;
}

void Barrage::ring(Vec2 at, int n, float speed, float offset, float r, std::uint8_t colour, float spin, float accel) {
    for (int i = 0; i < n; ++i) {
        const float a = offset + 2.0f * kPi * static_cast<float>(i) / static_cast<float>(n);
        if (Bullet* b = spawn(at, Vec2{std::cos(a) * speed, std::sin(a) * speed}, r, colour)) {
            b->spin = spin;
            b->accel = accel;
        }
    }
}

void Barrage::aimed(Vec2 at, int n, float spread, float speed, float r, std::uint8_t colour) {
    const float base = std::atan2(player_.y - at.y, player_.x - at.x);
    for (int i = 0; i < n; ++i) {
        const float a = base + (n > 1 ? spread * (static_cast<float>(i) / static_cast<float>(n - 1) - 0.5f) : 0.0f);
        spawn(at, Vec2{std::cos(a) * speed, std::sin(a) * speed}, r, colour);
    }
}

// One call per beat of the project's clock.
void Barrage::fire_beat(long long beat, float level) {
    const float dense = (1.0f + 0.25f * static_cast<float>(loop_) + 0.8f * level) * (party_ ? 1.5f : 1.0f);
    const float speed = party_ ? 0.8f : 1.0f;
    const bool downbeat = beat % 4 == 0;
    if (downbeat) { // a new spot every bar
        boss_target_ = Vec2{80.0f + rnd() * (kFieldW - 160.0f), 70.0f + rnd() * 60.0f};
    }
    switch (phase_) {
    case 0: // Kick Rings: a ring on every beat, a heavy slow ring on the downbeat
        ring(boss_, static_cast<int>(14 * dense), 95.0f * speed, static_cast<float>(beat) * 0.17f, 4.5f, 0);
        if (downbeat) ring(boss_, static_cast<int>(8 * dense), 55.0f * speed, rnd() * kPi, 8.0f, 1);
        break;
    case 1: // Hi-hat Spiral: streams come from fire_sub; aimed triples on the beat
        aimed(boss_, 3, 0.5f, 150.0f * speed, 5.0f, 1);
        break;
    case 2: { // Bloom: curving rings, alternating direction
        const float spin = (beat % 2 == 0 ? 0.7f : -0.7f);
        ring(boss_, static_cast<int>(18 * dense), 80.0f * speed, static_cast<float>(beat) * 0.31f, 4.5f, 2, spin);
        if (beat % 2 == 0) aimed(boss_, 5, 0.9f, 120.0f * speed, 5.5f, 3);
        break;
    }
    default: // Drop Rain: big ring on the downbeat (rain comes from fire_sub)
        if (downbeat) ring(boss_, static_cast<int>(24 * dense), 70.0f * speed, rnd() * kPi, 7.0f, 3, 0.0f, 25.0f);
        else aimed(boss_, 1, 0.0f, 170.0f * speed, 6.0f, 2);
        break;
    }
}

// One call per sixteenth of a beat.
void Barrage::fire_sub(long long sub, float level) {
    const float speed = party_ ? 0.8f : 1.0f;
    if (phase_ == 1) {
        const int arms = 3 + loop_ + (level > 0.6f ? 1 : 0);
        const float a = static_cast<float>(sub) * 0.33f;
        if (sub % 2 == 0) ring(boss_, arms, 120.0f * speed, a, 4.0f, 0);
    } else if (phase_ == 3) {
        const int drops = 1 + (level > 0.5f ? 1 : 0) + (party_ ? 1 : 0);
        for (int i = 0; i < drops; ++i) {
            if (Bullet* b = spawn(Vec2{rnd() * kFieldW, -8.0f}, Vec2{(rnd() - 0.5f) * 30.0f, 40.0f * speed}, 3.5f, 2))
                b->accel = 60.0f;
        }
    }
}

void Barrage::hit_player() {
    popup(Popup::Kind::Hit, player_);
    for (Bullet& b : bullets_) b.alive = false;
    --lives_;
    hype_ = 0.0f;
    fever_ = 0.0f;
    if (lives_ <= 0) {
        mode_ = Mode::GameOver;
        hi_score_ = std::max(hi_score_, score_);
        return;
    }
    bombs_ = std::max(bombs_, 3);
    invul_ = 2.5f;
    player_ = Vec2{kFieldW * 0.5f, kFieldH - 48.0f};
}

// "Bass Drop": a ring from the player clears bullets. On the beat it is free and hurts the boss.
void Barrage::bomb(double beats) {
    const double off = beats - std::round(beats);
    const bool just = std::abs(off) <= kJustWindow;
    if (!just && bombs_ <= 0) return;
    if (just) {
        ++justs_;
        score_ += 5000;
        boss_hp_ -= 0.12f;
        popup(Popup::Kind::Just, player_);
    } else {
        --bombs_;
    }
    bomb_wave_ = 1.0f;
    invul_ = std::max(invul_, 1.0f);
}

void Barrage::next_phase() {
    for (Bullet& b : bullets_) {
        if (b.alive) score_ += 10;
        b.alive = false;
    }
    score_ += 10000 * static_cast<std::uint64_t>(loop_ + 1);
    phase_time_ = 0.0f;
    boss_hp_ = 1.0f;
    if (++phase_ >= kPhases) {
        phase_ = 0;
        ++loop_;
    }
    popup(Popup::Kind::Phase, boss_);
}

void Barrage::update(float dt, const Input& in, double beats, float level) {
    dt = std::clamp(dt, 0.0f, 0.1f); // a long stall does not teleport bullets
    if (!have_beats_ || beats < last_beats_ || beats - last_beats_ > 1.0) {
        last_beats_ = beats; // first frame, a resync or a jump: no burst of missed beats
        have_beats_ = true;
    }
    if (mode_ != Mode::Playing) {
        time_ += dt;
        boss_angle_ += dt * (party_ ? 4.0f : 0.6f);
        for (Popup& q : popups_)
            if (q.alive && (q.age += dt) > 1.5f) q.alive = false;
        last_beats_ = beats;
        return;
    }
    if (in.bomb) bomb(beats);
    acc_ += dt;
    const int steps = static_cast<int>(acc_ / kStep);
    acc_ -= static_cast<float>(steps) * kStep;
    const double from = last_beats_;
    for (int i = 0; i < steps && mode_ == Mode::Playing; ++i) {
        const double b = from + (beats - from) * static_cast<double>(i + 1) / static_cast<double>(steps);
        step(kStep, in, b, level);
    }
    if (steps == 0) last_beats_ = from;
}

void Barrage::step(float dt, const Input& in, double beats, float level) {
    time_ += dt;
    phase_time_ += dt;

    // beat clock -> waves
    if (static_cast<long long>(std::floor(beats)) != static_cast<long long>(std::floor(last_beats_)))
        fire_beat(static_cast<long long>(std::floor(beats)), level);
    if (static_cast<long long>(std::floor(beats * 4.0)) != static_cast<long long>(std::floor(last_beats_ * 4.0)))
        fire_sub(static_cast<long long>(std::floor(beats * 4.0)), level);
    last_beats_ = beats;

    // player
    focus_ = in.focus;
    const float sp = (in.focus ? kFocusSpeed : kSpeed) * dt;
    float dx = in.dx, dy = in.dy;
    if (dx != 0.0f && dy != 0.0f) {
        dx *= 0.7071f;
        dy *= 0.7071f;
    }
    player_.x = std::clamp(player_.x + dx * sp, 8.0f, kFieldW - 8.0f);
    player_.y = std::clamp(player_.y + dy * sp, 8.0f, kFieldH - 8.0f);
    invul_ = std::max(0.0f, invul_ - dt);

    // player shots
    shot_cool_ -= dt;
    if (in.shoot && shot_cool_ <= 0.0f) {
        shot_cool_ = 0.06f;
        const float spread = in.focus ? 5.0f : 11.0f;
        for (float off : {-spread, spread}) {
            for (Shot& s : shots_) {
                if (s.alive) continue;
                s = Shot{Vec2{player_.x + off, player_.y - 10.0f}, true};
                break;
            }
        }
    }
    const float damage = (fever_ > 0.0f ? 2.0f : 1.0f) / (150.0f + 50.0f * static_cast<float>(loop_));
    for (Shot& s : shots_) {
        if (!s.alive) continue;
        s.p.y -= 620.0f * dt;
        if (s.p.y < -10.0f) s.alive = false;
        else if (dist2(s.p, boss_) < kBossRadius * kBossRadius) {
            s.alive = false;
            boss_hp_ -= damage;
            boss_flash_ = 1.0f;
            score_ += party_ ? 20 : 10;
            hype_ = std::min(1.0f, hype_ + 0.0015f);
        }
    }

    // boss
    boss_.x += (boss_target_.x - boss_.x) * std::min(1.0f, dt * 2.0f);
    boss_.y += (boss_target_.y - boss_.y) * std::min(1.0f, dt * 2.0f);
    boss_angle_ += dt * (party_ ? 4.0f : 0.6f);
    boss_flash_ = std::max(0.0f, boss_flash_ - dt * 6.0f);
    if (boss_hp_ <= 0.0f || phase_time_ > kPhaseSeconds) next_phase();

    // bass drop ring
    if (bomb_wave_ > 0.0f) {
        bomb_wave_ += 900.0f * dt;
        if (bomb_wave_ > 700.0f) bomb_wave_ = 0.0f;
    }

    // bullets
    const float graze_r = kGrazeRadius;
    for (Bullet& b : bullets_) {
        if (!b.alive) continue;
        if (b.spin != 0.0f) {
            const float c = std::cos(b.spin * dt), s = std::sin(b.spin * dt);
            b.v = Vec2{b.v.x * c - b.v.y * s, b.v.x * s + b.v.y * c};
        }
        if (b.accel != 0.0f) {
            const float l = len(b.v);
            if (l > 1e-3f) {
                const float k = (l + b.accel * dt) / l;
                b.v = Vec2{b.v.x * k, b.v.y * k};
            }
        }
        b.p.x += b.v.x * dt;
        b.p.y += b.v.y * dt;
        if (b.p.x < -32.0f || b.p.x > kFieldW + 32.0f || b.p.y < -32.0f || b.p.y > kFieldH + 32.0f) {
            b.alive = false;
            continue;
        }
        if (bomb_wave_ > 0.0f && dist2(b.p, player_) < bomb_wave_ * bomb_wave_) {
            b.alive = false;
            score_ += 20;
            continue;
        }
        const float d2 = dist2(b.p, player_);
        if (!b.grazed && d2 < (graze_r + b.r) * (graze_r + b.r)) {
            b.grazed = true;
            ++graze_;
            score_ += party_ ? 40 : 20;
            if (fever_ > 0.0f) { // FEVER: grazed bullets turn into points
                b.alive = false;
                score_ += 100;
                popup(Popup::Kind::Spark, b.p);
                continue;
            }
            hype_ = std::min(1.0f, hype_ + 0.025f);
        }
        if (invul_ <= 0.0f && d2 < (kHitRadius + b.r * 0.8f) * (kHitRadius + b.r * 0.8f)) {
            hit_player();
            if (mode_ != Mode::Playing) return;
            break; // all bullets are gone
        }
    }

    // hype -> FEVER
    if (fever_ > 0.0f) fever_ = std::max(0.0f, fever_ - dt);
    else if (hype_ >= 1.0f) {
        hype_ = 0.0f;
        fever_ = 6.0f;
        popup(Popup::Kind::Fever, player_);
    }

    for (Popup& q : popups_)
        if (q.alive && (q.age += dt) > 1.5f) q.alive = false;
    hi_score_ = std::max(hi_score_, score_);
}

} // namespace vjjjj::shell::game
