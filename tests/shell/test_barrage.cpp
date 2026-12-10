#include "game/barrage.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <string>

using namespace vjjjj::shell::game;

namespace {
constexpr float kDt = 1.0f / 60.0f;
// Runs `frames` frames while the beat clock goes from `b0` by `per_frame` beats each frame.
double run(Barrage& g, int frames, double b0, double per_frame, Input in = {}, float level = 0.0f) {
    double b = b0;
    for (int i = 0; i < frames; ++i) {
        b += per_frame;
        g.update(kDt, in, b, level);
    }
    return b;
}
} // namespace

TEST_CASE("Beat Barrage fires on the project's beats, not on its own clock", "[shell][game]") {
    Barrage g(7);
    g.start(7);
    g.set_player({192, 400});
    run(g, 120, 0.2, 0.0); // two seconds, beat clock stopped mid-beat
    REQUIRE(g.bullet_count() == 0);
    run(g, 60, 0.2, 0.9 / 60.0); // crosses beat 1 (not a downbeat): one ring
    const int one = g.bullet_count();
    REQUIRE(one >= 14);
    REQUIRE(one < 30);
    // A jump of the clock (resync) does not fire a burst of missed beats.
    g.update(kDt, {}, 50.0, 0.0f);
    REQUIRE(g.bullet_count() <= one);
    // Louder audio = denser rings.
    Barrage quiet(3), loud(3);
    quiet.start(3);
    loud.start(3);
    run(quiet, 30, 0.5, 1.0 / 30.0, {}, 0.0f);
    run(loud, 30, 0.5, 1.0 / 30.0, {}, 1.0f);
    REQUIRE(loud.bullet_count() > quiet.bullet_count());
}

TEST_CASE("Beat Barrage moves the player inside the field, slower when focused", "[shell][game]") {
    Barrage g;
    g.start(1);
    const Vec2 p0 = g.player();
    run(g, 30, 0.5, 0.0, Input{1, 0, false, false, false});
    const float fast = g.player().x - p0.x;
    g.set_player(p0);
    run(g, 30, 0.5, 0.0, Input{1, 0, true, false, false});
    const float slow = g.player().x - p0.x;
    REQUIRE(fast > 2.0f * slow);
    REQUIRE(slow > 0.0f);
    run(g, 600, 0.5, 0.0, Input{-1, -1, false, false, false});
    REQUIRE(g.player().x >= 8.0f);
    REQUIRE(g.player().y >= 8.0f);
}

TEST_CASE("Beat Barrage: graze, hits, game over and the high score", "[shell][game]") {
    Barrage g;
    g.start(1);
    g.set_player({100, 300});
    g.spawn({100 + 12, 300}, {0, -60}, 4.0f); // passes close by: graze, no hit
    run(g, 2, 0.5, 0.0);
    REQUIRE(g.graze() == 1);
    REQUIRE(g.lives() == 3);
    REQUIRE(g.hype() > 0.0f);

    g.spawn({100, 300}, {0, 0}, 4.0f); // right on the hitbox
    run(g, 1, 0.5, 0.0);
    REQUIRE(g.lives() == 2);
    REQUIRE(g.bullet_count() == 0);
    REQUIRE(g.invulnerable() > 0.0f);
    g.spawn(g.player(), {0, 0}, 4.0f);
    run(g, 1, 0.5, 0.0);
    REQUIRE(g.lives() == 2); // invulnerable right after a hit

    for (int i = 0; i < 2; ++i) {
        run(g, 200, 0.5, 0.0); // let the invulnerability run out
        g.spawn(g.player(), {0, 0}, 4.0f);
        run(g, 1, 0.5, 0.0);
    }
    REQUIRE(g.mode() == Mode::GameOver);
    REQUIRE(g.hi_score() == g.score());
    REQUIRE(g.hi_score() > 0);
    const auto hi = g.hi_score();
    g.start(2);
    REQUIRE(g.score() == 0);
    REQUIRE(g.hi_score() == hi); // kept across games
}

TEST_CASE("Beat Barrage: a Bass Drop on the beat is free and hurts the boss", "[shell][game]") {
    Barrage g;
    g.start(1);
    for (int i = 0; i < 10; ++i) g.spawn({192, 300}, {0, 0});
    const float hp = g.boss_hp();
    g.update(kDt, Input{0, 0, false, false, true}, 4.04, 0.0f); // on beat 4
    REQUIRE(g.justs() == 1);
    REQUIRE(g.bombs() == 3);
    REQUIRE(g.boss_hp() < hp);
    run(g, 40, 4.04, 0.0);
    REQUIRE(g.bullet_count() == 0); // the ring cleared them

    g.update(kDt, Input{0, 0, false, false, true}, 4.5, 0.0f); // off beat: costs a bomb
    REQUIRE(g.justs() == 1);
    REQUIRE(g.bombs() == 2);
}

TEST_CASE("Beat Barrage: phases advance and loop, the secret code toggles party mode", "[shell][game]") {
    Barrage g;
    g.start(1);
    REQUIRE(g.phase() == 0);
    for (int i = 1; i <= Barrage::kPhases; ++i) {
        g.set_boss_hp(0.0f);
        run(g, 1, 0.5, 0.0);
        REQUIRE(g.phase() == i % Barrage::kPhases);
    }
    REQUIRE(g.loop() == 1);
    REQUIRE(g.score() >= 4 * 10000);

    REQUIRE_FALSE(g.party());
    for (char c : std::string("xvjjj")) REQUIRE_FALSE(g.type(c));
    REQUIRE(g.type('J'));
    REQUIRE(g.party());
    for (char c : std::string("vjjj")) g.type(c);
    REQUIRE(g.type('j'));
    REQUIRE_FALSE(g.party());
}

TEST_CASE("Beat Barrage is deterministic for a seed", "[shell][game]") {
    Barrage a, b;
    a.start(99);
    b.start(99);
    const Input in{0.3f, -0.2f, false, true, false};
    run(a, 600, 0.0, 2.0 / 60.0, in, 0.4f);
    run(b, 600, 0.0, 2.0 / 60.0, in, 0.4f);
    REQUIRE(a.score() == b.score());
    REQUIRE(a.bullet_count() == b.bullet_count());
    REQUIRE(a.boss().x == Catch::Approx(b.boss().x));
    REQUIRE(a.bullet_count() > 0);
}
