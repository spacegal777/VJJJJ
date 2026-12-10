#include "maze.hpp"

#include <algorithm>
#include <cmath>

namespace vjjjj::shell::game {

namespace {
constexpr float kStep = 1.0f / 120.0f;
constexpr float kMoveSpeed = 2.8f; // cells per second
constexpr float kTurnSpeed = 2.6f; // radians per second
constexpr float kPi = 3.14159265f;
constexpr float kEnemyRadius = 0.32f;
constexpr double kPulseBeats = 16.0; // shock pulse recharge
constexpr int kDx[4] = {1, -1, 0, 0};
constexpr int kDy[4] = {0, 0, 1, -1};
} // namespace

Maze::Maze(std::uint32_t seed) {
    seed_ = seed;
    rng_ = seed | 1u;
    generate();
    mode_ = MazeMode::Title;
}

std::uint32_t Maze::rnd() {
    // xorshift32
    rng_ ^= rng_ << 13;
    rng_ ^= rng_ >> 17;
    rng_ ^= rng_ << 5;
    return rng_;
}

Tile Maze::tile(int x, int y) const {
    if (x < 0 || y < 0 || x >= size_ || y >= size_) return Tile::Wall;
    return map_[static_cast<std::size_t>(y * kMazeMax + x)];
}

void Maze::set_tile(int x, int y, Tile t) {
    if (x < 0 || y < 0 || x >= size_ || y >= size_) return;
    map_[static_cast<std::size_t>(y * kMazeMax + x)] = t;
}

bool Maze::solid(float x, float y) const {
    const Tile t = tile(static_cast<int>(std::floor(x)), static_cast<int>(std::floor(y)));
    if (t == Tile::Empty) return false;
    if (t == Tile::Exit) return !exit_open();
    return true;
}

int Maze::tapes_taken() const {
    int n = 0;
    for (const Tape& t : tape_list_) n += t.alive && t.taken ? 1 : 0;
    return n;
}

float Maze::pulse_ready() const {
    return static_cast<float>(std::clamp((beats_ - pulse_beat_) / kPulseBeats, 0.0, 1.0));
}

bool Maze::on_beat() const {
    const double f = beats_ - std::floor(beats_);
    return std::min(f, 1.0 - f) < kMazeJustWindow;
}

void Maze::start(std::uint32_t seed) {
    seed_ = seed;
    level_ = 1;
    score_ = 0;
    hp_ = 5;
    generate();
    mode_ = MazeMode::Playing;
}

void Maze::next_level() {
    ++level_;
    hp_ = std::min(hp_ + 1, 5);
    generate();
    mode_ = MazeMode::Playing;
}

void Maze::generate() {
    rng_ = (seed_ ^ (static_cast<std::uint32_t>(level_) * 0x9E3779B9u)) | 1u;
    for (int k = 0; k < 8; ++k) (void)rnd();
    size_ = std::min(kMazeMax, 13 + (level_ - 1) * 4);
    if (size_ % 2 == 0) --size_;
    map_.fill(Tile::Wall);
    // carve a perfect maze with an iterative backtracker over the odd cells
    int top = 0;
    queue_[static_cast<std::size_t>(top++)] = 1 * kMazeMax + 1;
    set_tile(1, 1, Tile::Empty);
    while (top > 0) {
        const int c = queue_[static_cast<std::size_t>(top - 1)];
        const int cx = c % kMazeMax, cy = c / kMazeMax;
        int options[4];
        int n = 0;
        for (int d = 0; d < 4; ++d) {
            const int nx = cx + kDx[d] * 2, ny = cy + kDy[d] * 2;
            if (nx > 0 && ny > 0 && nx < size_ - 1 && ny < size_ - 1 && tile(nx, ny) == Tile::Wall) options[n++] = d;
        }
        if (n == 0) {
            --top;
            continue;
        }
        const int d = options[rnd() % static_cast<std::uint32_t>(n)];
        set_tile(cx + kDx[d], cy + kDy[d], Tile::Empty);
        set_tile(cx + kDx[d] * 2, cy + kDy[d] * 2, Tile::Empty);
        queue_[static_cast<std::size_t>(top++)] = (cy + kDy[d] * 2) * kMazeMax + cx + kDx[d] * 2;
    }
    // a few extra openings so there are loops to run around
    const int extra = size_ * size_ / 28;
    for (int k = 0; k < extra * 4; ++k) {
        const int x = 1 + static_cast<int>(rnd() % static_cast<std::uint32_t>(size_ - 2));
        const int y = 1 + static_cast<int>(rnd() % static_cast<std::uint32_t>(size_ - 2));
        if (tile(x, y) != Tile::Wall) continue;
        const bool horiz = tile(x - 1, y) == Tile::Empty && tile(x + 1, y) == Tile::Empty && tile(x, y - 1) == Tile::Wall && tile(x, y + 1) == Tile::Wall;
        const bool vert = tile(x, y - 1) == Tile::Empty && tile(x, y + 1) == Tile::Empty && tile(x - 1, y) == Tile::Wall && tile(x + 1, y) == Tile::Wall;
        if (horiz || vert) set_tile(x, y, Tile::Empty);
        if (k > extra * 2 && (horiz || vert)) break;
    }
    // accent walls: some panels show the program in another colour
    for (int y = 0; y < size_; ++y)
        for (int x = 0; x < size_; ++x)
            if (tile(x, y) == Tile::Wall && rnd() % 7 == 0) set_tile(x, y, Tile::Accent);

    // distances from the start (BFS) to place the exit, the tapes and the enemies
    px_ = 1.5f;
    py_ = 1.5f;
    angle_ = tile(2, 1) == Tile::Empty ? 0.0f : kPi * 0.5f;
    dist_.fill(255);
    int head = 0, tail = 0;
    queue_[static_cast<std::size_t>(tail++)] = 1 * kMazeMax + 1;
    dist_[static_cast<std::size_t>(1 * kMazeMax + 1)] = 0;
    while (head < tail) {
        const int c = queue_[static_cast<std::size_t>(head++)];
        const int cx = c % kMazeMax, cy = c / kMazeMax;
        for (int d = 0; d < 4; ++d) {
            const int nx = cx + kDx[d], ny = cy + kDy[d];
            const auto ni = static_cast<std::size_t>(ny * kMazeMax + nx);
            if (tile(nx, ny) != Tile::Empty || dist_[ni] != 255) continue;
            dist_[ni] = static_cast<std::uint8_t>(std::min(254, dist_[static_cast<std::size_t>(c)] + 1));
            queue_[static_cast<std::size_t>(tail++)] = static_cast<int>(ni);
        }
    }
    const auto open_neighbours = [&](int x, int y) {
        int n = 0;
        for (int d = 0; d < 4; ++d) n += tile(x + kDx[d], y + kDy[d]) == Tile::Empty ? 1 : 0;
        return n;
    };
    // exit: the farthest dead end (so closing it never cuts the maze in two)
    int ex = 1, ey = 1, best = -1;
    for (int y = 1; y < size_ - 1; ++y)
        for (int x = 1; x < size_ - 1; ++x) {
            const int dd = dist_[static_cast<std::size_t>(y * kMazeMax + x)];
            if (tile(x, y) == Tile::Empty && dd != 255 && open_neighbours(x, y) == 1 && dd > best) {
                best = dd;
                ex = x;
                ey = y;
            }
        }
    set_tile(ex, ey, Tile::Exit);
    // tapes in other dead ends, as far apart from the start as possible
    tapes_ = std::min(kMaxTapes, 2 + level_);
    tape_list_ = {};
    int placed = 0;
    for (int tries = 0; tries < 4000 && placed < tapes_; ++tries) {
        const int x = 1 + static_cast<int>(rnd() % static_cast<std::uint32_t>(size_ - 2));
        const int y = 1 + static_cast<int>(rnd() % static_cast<std::uint32_t>(size_ - 2));
        const int dd = dist_[static_cast<std::size_t>(y * kMazeMax + x)];
        if (tile(x, y) != Tile::Empty || dd == 255 || dd < 4) continue;
        if (tries < 3000 && open_neighbours(x, y) != 1) continue; // prefer dead ends
        bool used = false;
        for (const Tape& t : tape_list_) used |= t.alive && t.cx == x && t.cy == y;
        if (used) continue;
        tape_list_[static_cast<std::size_t>(placed++)] = {x, y, false, true};
    }
    tapes_ = placed;
    // enemies away from the start
    enemies_ = {};
    const int count = std::min(kMaxEnemies, 3 + level_ * 2);
    int made = 0;
    for (int tries = 0; tries < 4000 && made < count; ++tries) {
        const int x = 1 + static_cast<int>(rnd() % static_cast<std::uint32_t>(size_ - 2));
        const int y = 1 + static_cast<int>(rnd() % static_cast<std::uint32_t>(size_ - 2));
        const int dd = dist_[static_cast<std::size_t>(y * kMazeMax + x)];
        if (tile(x, y) != Tile::Empty || dd == 255 || dd < 12) continue; // at least ~6 cells of corridor: a few beats to get going
        const auto kind = static_cast<std::uint8_t>(level_ >= 3 ? rnd() % 3 : rnd() % 2);
        (void)spawn_enemy(x, y, kind);
        ++made;
    }
    popups_ = {};
    cooldown_ = muzzle_ = hurt_ = invul_ = wave_ = 0;
    acc_ = 0;
    opened_ = false;
    last_hop_ = -1;
    pulse_beat_ = -1e9;
}

void Maze::set_player(float x, float y, float angle) {
    px_ = x;
    py_ = y;
    angle_ = angle;
}

void Maze::clear_enemies() { enemies_ = {}; }

Enemy* Maze::spawn_enemy(int cx, int cy, std::uint8_t kind) {
    for (Enemy& e : enemies_) {
        if (e.alive) continue;
        e = {};
        e.alive = true;
        e.kind = static_cast<std::uint8_t>(std::min<int>(kind, 2));
        e.hp = e.kind == 0 ? 2.0f : e.kind == 1 ? 3.0f : 5.0f;
        e.cx = cx;
        e.cy = cy;
        e.x = e.fx = static_cast<float>(cx) + 0.5f;
        e.y = e.fy = static_cast<float>(cy) + 0.5f;
        return &e;
    }
    return nullptr;
}

RayHit Maze::cast(float angle) const { return cast_from(px_, py_, angle); }

RayHit Maze::cast_from(float x, float y, float angle) const {
    const float dx = std::cos(angle), dy = std::sin(angle);
    int mx = static_cast<int>(std::floor(x)), my = static_cast<int>(std::floor(y));
    const float ddx = std::abs(dx) < 1e-6f ? 1e30f : std::abs(1.0f / dx);
    const float ddy = std::abs(dy) < 1e-6f ? 1e30f : std::abs(1.0f / dy);
    const int sx = dx < 0 ? -1 : 1, sy = dy < 0 ? -1 : 1;
    float side_x = dx < 0 ? (x - static_cast<float>(mx)) * ddx : (static_cast<float>(mx) + 1.0f - x) * ddx;
    float side_y = dy < 0 ? (y - static_cast<float>(my)) * ddy : (static_cast<float>(my) + 1.0f - y) * ddy;
    RayHit h;
    for (int k = 0; k < 128; ++k) {
        if (side_x < side_y) {
            side_x += ddx;
            mx += sx;
            h.side = false;
        } else {
            side_y += ddy;
            my += sy;
            h.side = true;
        }
        const Tile t = tile(mx, my);
        if (t == Tile::Empty) continue;
        h.tile = t;
        h.cx = mx;
        h.cy = my;
        h.dist = h.side ? side_y - ddy : side_x - ddx;
        const float w = h.side ? x + h.dist * dx : y + h.dist * dy;
        h.u = w - std::floor(w);
        if ((!h.side && dx < 0) || (h.side && dy > 0)) h.u = 1.0f - h.u; // the same way round on every face
        return h;
    }
    h.dist = 64.0f;
    return h;
}

void Maze::popup(MazePopup::Kind k) {
    MazePopup* slot = &popups_[0];
    for (MazePopup& p : popups_) {
        if (!p.alive) {
            slot = &p;
            break;
        }
        if (p.age > slot->age) slot = &p;
    }
    *slot = {k, 0.0f, true};
}

void Maze::update(float dt, const MazeInput& in, double beats) {
    beats_ = beats;
    for (MazePopup& p : popups_) {
        if (!p.alive) continue;
        p.age += dt;
        if (p.age > 1.2f) p.alive = false;
    }
    if (mode_ != MazeMode::Playing) return;
    // enemies hop once per beat; the chase map is refreshed at each hop
    const double beat_index = std::floor(beats);
    if (beat_index != last_hop_) {
        last_hop_ = beat_index;
        hop_enemies();
    }
    if (in.pulse && pulse_ready() >= 1.0f) {
        pulse_beat_ = beats;
        wave_ = 1.0f;
        for (Enemy& e : enemies_) {
            if (!e.alive) continue;
            const float d = std::hypot(e.x - px_, e.y - py_);
            if (d > 3.5f) continue;
            e.hp -= 1.0f;
            e.hit = 1.0f;
            if (e.hp <= 0) {
                e.alive = false;
                score_ += 50;
                continue;
            }
            // knocked back: hop to the neighbour farthest from the player
            int bx = e.cx, by = e.cy;
            float bd = -1;
            for (int d4 = 0; d4 < 4; ++d4) {
                const int nx = e.cx + kDx[d4], ny = e.cy + kDy[d4];
                if (tile(nx, ny) != Tile::Empty) continue;
                const float dd = std::hypot(static_cast<float>(nx) + 0.5f - px_, static_cast<float>(ny) + 0.5f - py_);
                if (dd > bd) {
                    bd = dd;
                    bx = nx;
                    by = ny;
                }
            }
            e.fx = e.x;
            e.fy = e.y;
            e.cx = bx;
            e.cy = by;
        }
    }
    acc_ = std::min(acc_ + dt, 0.25f);
    while (acc_ >= kStep && mode_ == MazeMode::Playing) {
        acc_ -= kStep;
        step(kStep, in);
    }
}

void Maze::hop_enemies() {
    // BFS distances from the player's cell
    dist_.fill(255);
    const int pcx = static_cast<int>(std::floor(px_)), pcy = static_cast<int>(std::floor(py_));
    int head = 0, tail = 0;
    const auto start = static_cast<std::size_t>(pcy * kMazeMax + pcx);
    if (pcx >= 0 && pcy >= 0 && pcx < size_ && pcy < size_) {
        dist_[start] = 0;
        queue_[static_cast<std::size_t>(tail++)] = static_cast<int>(start);
    }
    while (head < tail) {
        const int c = queue_[static_cast<std::size_t>(head++)];
        const int cx = c % kMazeMax, cy = c / kMazeMax;
        for (int d = 0; d < 4; ++d) {
            const int nx = cx + kDx[d], ny = cy + kDy[d];
            const auto ni = static_cast<std::size_t>(ny * kMazeMax + nx);
            if (tile(nx, ny) != Tile::Empty || dist_[ni] != 255) continue;
            dist_[ni] = static_cast<std::uint8_t>(std::min(254, dist_[static_cast<std::size_t>(c)] + 1));
            queue_[static_cast<std::size_t>(tail++)] = static_cast<int>(ni);
        }
    }
    for (Enemy& e : enemies_) {
        if (!e.alive) continue;
        e.fx = static_cast<float>(e.cx) + 0.5f;
        e.fy = static_cast<float>(e.cy) + 0.5f;
        const int here = dist_[static_cast<std::size_t>(e.cy * kMazeMax + e.cx)];
        int bx = e.cx, by = e.cy;
        if (here <= 14) { // close enough to hear the player: chase
            int bd = here;
            for (int d = 0; d < 4; ++d) {
                const int nx = e.cx + kDx[d], ny = e.cy + kDy[d];
                if (tile(nx, ny) != Tile::Empty) continue;
                const int dd = dist_[static_cast<std::size_t>(ny * kMazeMax + nx)];
                if (dd < bd) {
                    bd = dd;
                    bx = nx;
                    by = ny;
                }
            }
        } else if (rnd() % 2 == 0) { // otherwise wander
            const int d = static_cast<int>(rnd() % 4u);
            if (tile(e.cx + kDx[d], e.cy + kDy[d]) == Tile::Empty) {
                bx = e.cx + kDx[d];
                by = e.cy + kDy[d];
            }
        }
        // the big ones are slow: they hop every other beat
        if (e.kind == 2 && (static_cast<long long>(last_hop_) & 1)) {
            bx = e.cx;
            by = e.cy;
        }
        e.cx = bx;
        e.cy = by;
    }
}

void Maze::fire() {
    cooldown_ = 0.28f;
    muzzle_ = 1.0f;
    const RayHit wall = cast(angle_);
    const float dx = std::cos(angle_), dy = std::sin(angle_);
    const bool just = on_beat();
    Enemy* target = nullptr;
    float best = wall.dist;
    for (Enemy& e : enemies_) {
        if (!e.alive) continue;
        const float ex = e.x - px_, ey = e.y - py_;
        const float along = ex * dx + ey * dy;
        const float across = std::abs(ex * dy - ey * dx);
        if (along <= 0.0f || along >= best || across > kEnemyRadius + 0.06f) continue;
        best = along;
        target = &e;
    }
    if (just) popup(MazePopup::Kind::Just);
    if (!target) return;
    target->hp -= just ? 2.0f : 1.0f;
    target->hit = 1.0f;
    if (target->hp <= 0.0f) {
        target->alive = false;
        score_ += 100 * (target->kind + 1) * (just ? 2 : 1);
    }
}

void Maze::step(float dt, const MazeInput& in) {
    time_ += dt;
    cooldown_ = std::max(0.0f, cooldown_ - dt);
    muzzle_ = std::max(0.0f, muzzle_ - dt * 6.0f);
    hurt_ = std::max(0.0f, hurt_ - dt * 2.0f);
    invul_ = std::max(0.0f, invul_ - dt);
    wave_ = std::max(0.0f, wave_ - dt * 2.0f);
    // turn and move, sliding along walls (x and y resolved separately)
    angle_ += std::clamp(in.turn, -1.0f, 1.0f) * kTurnSpeed * dt;
    const float c = std::cos(angle_), s = std::sin(angle_);
    const float f = std::clamp(in.forward, -1.0f, 1.0f), st = std::clamp(in.strafe, -1.0f, 1.0f);
    float mx = (c * f - s * st) * kMoveSpeed * dt, my = (s * f + c * st) * kMoveSpeed * dt;
    const float len = std::hypot(mx, my), maxlen = kMoveSpeed * dt;
    if (len > maxlen) {
        mx *= maxlen / len;
        my *= maxlen / len;
    }
    const auto blocked = [&](float x, float y) {
        return solid(x - kRadius, y - kRadius) || solid(x + kRadius, y - kRadius) || solid(x - kRadius, y + kRadius) || solid(x + kRadius, y + kRadius);
    };
    if (!blocked(px_ + mx, py_)) px_ += mx;
    if (!blocked(px_, py_ + my)) py_ += my;
    if (in.shoot && cooldown_ <= 0.0f) fire();
    // enemies glide to their hop target over the first quarter of the beat
    const float fb = static_cast<float>(beats_ - std::floor(beats_));
    const float k = std::clamp(fb * 4.0f, 0.0f, 1.0f);
    const float ease = k * k * (3.0f - 2.0f * k);
    for (Enemy& e : enemies_) {
        if (!e.alive) continue;
        e.hit = std::max(0.0f, e.hit - dt * 4.0f);
        const float tx = static_cast<float>(e.cx) + 0.5f, ty = static_cast<float>(e.cy) + 0.5f;
        e.x = e.fx + (tx - e.fx) * ease;
        e.y = e.fy + (ty - e.fy) * ease;
        if (invul_ <= 0.0f && std::hypot(e.x - px_, e.y - py_) < kEnemyRadius + kRadius) {
            --hp_;
            hurt_ = 1.0f;
            invul_ = 1.2f;
            popup(MazePopup::Kind::Hurt);
            if (hp_ <= 0) {
                mode_ = MazeMode::GameOver;
                return;
            }
        }
    }
    // tapes and the exit
    for (Tape& t : tape_list_) {
        if (!t.alive || t.taken) continue;
        if (std::hypot(static_cast<float>(t.cx) + 0.5f - px_, static_cast<float>(t.cy) + 0.5f - py_) < 0.45f) {
            t.taken = true;
            score_ += 250;
            popup(MazePopup::Kind::Tape);
        }
    }
    if (exit_open() && !opened_) {
        opened_ = true;
        popup(MazePopup::Kind::Open);
    }
    if (exit_open() && tile(static_cast<int>(std::floor(px_)), static_cast<int>(std::floor(py_))) == Tile::Exit) {
        score_ += 1000 * level_ + hp_ * 100;
        mode_ = MazeMode::Cleared;
        popup(MazePopup::Kind::Clear);
    }
}

} // namespace vjjjj::shell::game
