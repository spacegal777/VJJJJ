// Signal Maze (ADR-047): maze generation, raycasting, collisions, shooting on the beat, tapes and
// the exit.
#include "game/maze.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cmath>
#include <vector>

using namespace vjjjj::shell::game;
using Catch::Approx;

namespace {
constexpr float kDt = 1.0f / 60.0f;

// Every open cell (and every tape) can be reached from the start; the exit is next to an open cell.
bool all_reachable(const Maze& m) {
    const int n = m.size();
    std::vector<int> seen(static_cast<std::size_t>(n * n), 0), q;
    q.push_back(1 * n + 1);
    seen[static_cast<std::size_t>(n + 1)] = 1;
    for (std::size_t h = 0; h < q.size(); ++h) {
        const int x = q[h] % n, y = q[h] / n;
        const int dx[4] = {1, -1, 0, 0}, dy[4] = {0, 0, 1, -1};
        for (int d = 0; d < 4; ++d) {
            const int nx = x + dx[d], ny = y + dy[d];
            if (m.tile(nx, ny) == Tile::Wall || m.tile(nx, ny) == Tile::Accent) continue;
            if (seen[static_cast<std::size_t>(ny * n + nx)]) continue;
            seen[static_cast<std::size_t>(ny * n + nx)] = 1;
            q.push_back(ny * n + nx);
        }
    }
    for (int y = 0; y < n; ++y)
        for (int x = 0; x < n; ++x)
            if ((m.tile(x, y) == Tile::Empty || m.tile(x, y) == Tile::Exit) && !seen[static_cast<std::size_t>(y * n + x)]) return false;
    return true;
}
// Walking distance in tiles from the start cell (1, 1) to (tx, ty); -1 when unreachable.
int path_from_start(const Maze& m, int tx, int ty) {
    const int n = m.size();
    std::vector<int> dist(static_cast<std::size_t>(n * n), -1), q;
    q.push_back(n + 1);
    dist[static_cast<std::size_t>(n + 1)] = 0;
    for (std::size_t h = 0; h < q.size(); ++h) {
        const int x = q[h] % n, y = q[h] / n;
        if (x == tx && y == ty) return dist[static_cast<std::size_t>(q[h])];
        const int dx[4] = {1, -1, 0, 0}, dy[4] = {0, 0, 1, -1};
        for (int d = 0; d < 4; ++d) {
            const int nx = x + dx[d], ny = y + dy[d];
            if (m.tile(nx, ny) != Tile::Empty) continue;
            if (dist[static_cast<std::size_t>(ny * n + nx)] >= 0) continue;
            dist[static_cast<std::size_t>(ny * n + nx)] = dist[static_cast<std::size_t>(q[h])] + 1;
            q.push_back(ny * n + nx);
        }
    }
    return -1;
}
} // namespace

TEST_CASE("Signal Maze generates connected mazes with an exit, tapes and enemies, the same for the same seed", "[shell][game][maze]") {
    for (std::uint32_t seed : {1u, 2u, 99u, 12345u}) {
        Maze m;
        m.start(seed);
        INFO("seed " << seed);
        REQUIRE(m.mode() == MazeMode::Playing);
        REQUIRE(m.size() % 2 == 1);
        REQUIRE(all_reachable(m));
        int exits = 0;
        for (int y = 0; y < m.size(); ++y)
            for (int x = 0; x < m.size(); ++x) exits += m.tile(x, y) == Tile::Exit ? 1 : 0;
        REQUIRE(exits == 1);
        REQUIRE(m.tapes_needed() >= 2);
        int enemies = 0;
        for (const Enemy& e : m.enemies()) {
            if (!e.alive) continue;
            ++enemies;
            // far enough down the corridors that the player has a few beats before the first contact
            REQUIRE(path_from_start(m, e.cx, e.cy) >= 12);
        }
        REQUIRE(enemies >= 3);
        REQUIRE_FALSE(m.solid(m.px(), m.py()));
        Maze same;
        same.start(seed);
        for (int y = 0; y < m.size(); ++y)
            for (int x = 0; x < m.size(); ++x) REQUIRE(same.tile(x, y) == m.tile(x, y));
    }
    Maze big;
    big.start(5);
    for (int k = 0; k < 5; ++k) big.next_level();
    REQUIRE(big.size() == kMazeMax);
    REQUIRE(all_reachable(big));
}

TEST_CASE("Signal Maze rays measure the distance to walls, and the player cannot walk through them", "[shell][game][maze]") {
    Maze m;
    m.start(3);
    m.clear_enemies();
    // a hand-made corridor: open from x = 1 to x = 5 on row 1, wall at x = 6
    for (int y = 0; y < m.size(); ++y)
        for (int x = 0; x < m.size(); ++x) m.set_tile(x, y, Tile::Wall);
    for (int x = 1; x <= 5; ++x) m.set_tile(x, 1, Tile::Empty);
    m.set_player(1.5f, 1.5f, 0.0f);
    const RayHit h = m.cast(0.0f);
    REQUIRE(h.dist == Approx(4.5f));
    REQUIRE(h.cx == 6);
    REQUIRE_FALSE(h.side);
    const RayHit up = m.cast(-1.5707963f);
    REQUIRE(up.dist == Approx(0.5f).margin(1e-3));
    REQUIRE(up.side);
    // walk into the wall for two seconds: stop in front of it
    MazeInput fwd;
    fwd.forward = 1.0f;
    for (int k = 0; k < 120; ++k) m.update(kDt, fwd, 0.5);
    REQUIRE(m.px() < 6.0f - Maze::kRadius + 1e-3f);
    REQUIRE(m.px() > 5.0f);
    REQUIRE(m.py() == Approx(1.5f));
}

TEST_CASE("Signal Maze: a shot on the beat does double damage; enemies hop on the beat", "[shell][game][maze]") {
    Maze m;
    m.start(4);
    m.clear_enemies();
    for (int y = 0; y < m.size(); ++y)
        for (int x = 0; x < m.size(); ++x) m.set_tile(x, y, Tile::Wall);
    for (int x = 1; x <= 9; ++x) m.set_tile(x, 1, Tile::Empty);
    m.set_player(1.5f, 1.5f, 0.0f);
    Enemy* e = m.spawn_enemy(8, 1, 1); // 3 hit points
    REQUIRE(e);
    MazeInput fire;
    fire.shoot = true;
    // off the beat (beat phase 0.5): one point
    m.update(kDt, fire, 10.5);
    REQUIRE(e->hp == Approx(2.0f));
    // wait out the cooldown, then on the beat: two points, and it is gone
    MazeInput idle;
    for (int k = 0; k < 30; ++k) m.update(kDt, idle, 10.5);
    m.update(kDt, fire, 11.02);
    REQUIRE_FALSE(e->alive);
    REQUIRE(m.score() >= 400);
    bool just = false;
    for (const MazePopup& p : m.popups()) just |= p.alive && p.kind == MazePopup::Kind::Just;
    REQUIRE(just);

    // a new enemy chases: one cell per beat, not per frame
    Enemy* c = m.spawn_enemy(8, 1, 0);
    REQUIRE(c);
    for (int k = 0; k < 60; ++k) m.update(kDt, idle, 11.5); // same beat: no hop
    REQUIRE(c->cx == 8);
    m.update(kDt, idle, 12.01); // next beat: one hop towards the player
    REQUIRE(c->cx == 7);
    for (int k = 0; k < 30; ++k) m.update(kDt, idle, 12.3);
    REQUIRE(c->x == Approx(7.5f));
}

TEST_CASE("Signal Maze: tapes open the exit, the exit clears the level, enemies hurt", "[shell][game][maze]") {
    Maze m;
    m.start(8);
    m.clear_enemies();
    // walk onto every tape by teleporting the player there
    MazeInput idle;
    REQUIRE_FALSE(m.exit_open());
    for (const Tape& t : m.tapes()) {
        if (!t.alive) continue;
        m.set_player(static_cast<float>(t.cx) + 0.5f, static_cast<float>(t.cy) + 0.5f, 0.0f);
        m.update(kDt, idle, 0.5);
    }
    REQUIRE(m.tapes_taken() == m.tapes_needed());
    REQUIRE(m.exit_open());
    int ex = -1, ey = -1;
    for (int y = 0; y < m.size(); ++y)
        for (int x = 0; x < m.size(); ++x)
            if (m.tile(x, y) == Tile::Exit) {
                ex = x;
                ey = y;
            }
    REQUIRE(ex >= 0);
    m.set_player(static_cast<float>(ex) + 0.5f, static_cast<float>(ey) + 0.5f, 0.0f);
    m.update(kDt, idle, 0.5);
    REQUIRE(m.mode() == MazeMode::Cleared);
    const int level = m.level();
    m.next_level();
    REQUIRE(m.level() == level + 1);
    REQUIRE(m.mode() == MazeMode::Playing);

    // an enemy touching the player takes one hit point, then the player is briefly safe
    m.clear_enemies();
    const int hp = m.hp();
    REQUIRE(m.spawn_enemy(static_cast<int>(m.px()), static_cast<int>(m.py()), 0));
    for (int k = 0; k < 30; ++k) m.update(kDt, idle, 0.6);
    REQUIRE(m.hp() == hp - 1);
}
