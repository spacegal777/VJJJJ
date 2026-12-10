#pragma once
// Beat Barrage (ADR-040): a small vertical bullet-pattern shooter in its own GUI tab. The boss
// fires on the project's beat clock, so the patterns move with the music. Pure CPU: no ImGui, no
// Win32, no allocation after construction, seeded randomness only (unit-tested in tests/shell).

#include <array>
#include <cstdint>

namespace vjjjj::shell::game {

struct Vec2 {
    float x = 0, y = 0;
};

inline constexpr float kFieldW = 384.0f; // playfield in game units (y grows downwards)
inline constexpr float kFieldH = 448.0f;
inline constexpr float kHitRadius = 2.5f;   // the player's real hitbox
inline constexpr float kGrazeRadius = 18.0f;
inline constexpr float kJustWindow = 0.1f;  // beats either side of a beat that count as "on beat"

struct Input {
    float dx = 0, dy = 0; // -1..1 (arrow keys)
    bool focus = false;   // slow movement, hitbox shown
    bool shoot = false;
    bool bomb = false;    // edge: true on the frame the key went down
};

struct Bullet {
    Vec2 p, v;
    float r = 4.0f;
    float spin = 0.0f;  // radians per second the velocity turns
    float accel = 0.0f; // units per second^2 along the velocity
    std::uint8_t colour = 0; // 0..3 pattern colour index
    bool alive = false;
    bool grazed = false;
};

struct Shot {
    Vec2 p;
    bool alive = false;
};

// Short-lived labels and bursts for the GUI ("JUST!", "GRAZE", hit sparks).
struct Popup {
    enum class Kind : std::uint8_t { Just, Phase, Hit, Fever, Party, Spark } kind = Kind::Spark;
    Vec2 p;
    float age = 0.0f; // seconds
    bool alive = false;
};

enum class Mode { Title, Playing, GameOver };

class Barrage {
public:
    static constexpr int kMaxBullets = 2048;
    static constexpr int kMaxShots = 96;
    static constexpr int kMaxPopups = 48;
    static constexpr int kPhases = 4;

    explicit Barrage(std::uint32_t seed = 0x5EED1234u);

    void start(std::uint32_t seed); // new game
    // Advances the game by `dt` seconds (internally in fixed 1/120 s steps). `beats` is the
    // project's beat clock; `level` the audio level 0..1 (louder = denser waves).
    void update(float dt, const Input& in, double beats, float level);
    // Typed characters, for the secret code. Returns true when it switched party mode.
    bool type(char c);

    // --- state for drawing and tests ---
    [[nodiscard]] Mode mode() const { return mode_; }
    [[nodiscard]] Vec2 player() const { return player_; }
    [[nodiscard]] bool focused() const { return focus_; }
    [[nodiscard]] float invulnerable() const { return invul_; }
    [[nodiscard]] Vec2 boss() const { return boss_; }
    [[nodiscard]] float boss_hp() const { return boss_hp_; }      // 0..1 of this phase
    [[nodiscard]] float boss_angle() const { return boss_angle_; } // radians, for the logo sprite
    [[nodiscard]] float boss_flash() const { return boss_flash_; } // 0..1 after a hit
    [[nodiscard]] int phase() const { return phase_; }             // 0..kPhases-1
    [[nodiscard]] int loop() const { return loop_; }               // completed cycles (harder each)
    [[nodiscard]] const char* phase_name() const;
    [[nodiscard]] int lives() const { return lives_; }
    [[nodiscard]] int bombs() const { return bombs_; }
    [[nodiscard]] std::uint64_t score() const { return score_; }
    [[nodiscard]] std::uint64_t hi_score() const { return hi_score_; }
    [[nodiscard]] int graze() const { return graze_; }
    [[nodiscard]] float hype() const { return hype_; }      // 0..1; full = FEVER
    [[nodiscard]] float fever() const { return fever_; }    // seconds of FEVER left
    [[nodiscard]] float bomb_wave() const { return bomb_wave_; } // radius of the clearing ring (0 = none)
    [[nodiscard]] bool party() const { return party_; }
    [[nodiscard]] int justs() const { return justs_; }
    [[nodiscard]] float time() const { return time_; }
    [[nodiscard]] const std::array<Bullet, kMaxBullets>& bullets() const { return bullets_; }
    [[nodiscard]] const std::array<Shot, kMaxShots>& shots() const { return shots_; }
    [[nodiscard]] const std::array<Popup, kMaxPopups>& popups() const { return popups_; }
    [[nodiscard]] int bullet_count() const;

    // Test hooks.
    Bullet* spawn(Vec2 p, Vec2 v, float r = 4.0f, std::uint8_t colour = 0);
    void set_player(Vec2 p) { player_ = p; }
    void set_boss_hp(float hp) { boss_hp_ = hp; }

private:
    void step(float dt, const Input& in, double beats, float level);
    void fire_beat(long long beat, float level);
    void fire_sub(long long sub, float level); // eighth-beat streams
    void ring(Vec2 at, int n, float speed, float offset, float r, std::uint8_t colour, float spin = 0.0f, float accel = 0.0f);
    void aimed(Vec2 at, int n, float spread, float speed, float r, std::uint8_t colour);
    void popup(Popup::Kind k, Vec2 p);
    void hit_player();
    void bomb(double beats);
    void next_phase();
    float rnd(); // 0..1, xorshift

    Mode mode_ = Mode::Title;
    std::uint32_t rng_ = 1;
    Vec2 player_{kFieldW * 0.5f, kFieldH - 48.0f};
    bool focus_ = false;
    float invul_ = 0.0f, shot_cool_ = 0.0f;
    Vec2 boss_{kFieldW * 0.5f, 96.0f}, boss_target_{kFieldW * 0.5f, 96.0f};
    float boss_hp_ = 1.0f, boss_angle_ = 0.0f, boss_flash_ = 0.0f;
    int phase_ = 0, loop_ = 0;
    int lives_ = 3, bombs_ = 3, graze_ = 0, justs_ = 0;
    std::uint64_t score_ = 0, hi_score_ = 0;
    float hype_ = 0.0f, fever_ = 0.0f, bomb_wave_ = 0.0f;
    float time_ = 0.0f, acc_ = 0.0f, phase_time_ = 0.0f;
    double last_beats_ = 0.0;
    bool have_beats_ = false;
    bool party_ = false;
    std::array<char, 5> typed_{};
    std::array<Bullet, kMaxBullets> bullets_{};
    std::array<Shot, kMaxShots> shots_{};
    std::array<Popup, kMaxPopups> popups_{};
};

} // namespace vjjjj::shell::game
