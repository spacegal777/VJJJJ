#pragma once
// Signal Maze (ADR-047): an original first-person maze game in its own GUI tab, drawn with a
// raycaster. The walls show the live program output; enemies hop on the project's beat, and a
// shot right on the beat does double damage. Pure CPU: no ImGui, no Win32, no allocation after
// construction, seeded randomness only (unit-tested in tests/shell).

#include <array>
#include <cstdint>

namespace vjjjj::shell::game {

inline constexpr int kMazeMax = 31;          // largest map side (odd: walls between cells)
inline constexpr float kMazeJustWindow = 0.12f; // beats either side of a beat that count as on beat

enum class Tile : std::uint8_t { Empty, Wall, Accent, Exit };

struct MazeInput {
    float forward = 0; // -1..1 (up / down, W / S)
    float turn = 0;    // -1..1 (left / right)
    float strafe = 0;  // -1..1 (A / D)
    bool shoot = false; // held
    bool pulse = false; // edge: the shock pulse key went down
};

struct RayHit {
    float dist = 0;  // perpendicular distance (no fish-eye)
    float u = 0;     // 0..1 across the wall face
    Tile tile = Tile::Wall;
    bool side = false; // true: a north / south face (drawn darker)
    int cx = 0, cy = 0;
};

struct Enemy {
    float x = 0, y = 0;         // drawn position (between hops)
    float fx = 0, fy = 0;       // hop start
    int cx = 0, cy = 0;         // target cell
    float hp = 0;
    float hit = 0;              // 0..1 flash after a hit
    std::uint8_t kind = 0;      // 0..2: look and hit points
    bool alive = false;
};

struct Tape {
    int cx = 0, cy = 0;
    bool taken = false;
    bool alive = false;
};

struct MazePopup {
    enum class Kind : std::uint8_t { Just, Tape, Open, Hurt, Clear } kind = Kind::Just;
    float age = 0;
    bool alive = false;
};

enum class MazeMode { Title, Playing, Cleared, GameOver };

class Maze {
public:
    static constexpr int kMaxEnemies = 24;
    static constexpr int kMaxTapes = 6;
    static constexpr int kMaxPopups = 8;
    static constexpr float kRadius = 0.22f; // the player's size in cells

    explicit Maze(std::uint32_t seed = 0x51617A1Eu);

    void start(std::uint32_t seed);      // new game at level 1
    void next_level();                   // after Cleared
    // Advances by `dt` seconds (internally fixed 1/120 s steps). `beats` is the beat clock.
    void update(float dt, const MazeInput& in, double beats);
    // DDA ray from the player at absolute angle `angle` (radians).
    [[nodiscard]] RayHit cast(float angle) const;
    [[nodiscard]] RayHit cast_from(float x, float y, float angle) const;

    // --- state for drawing and tests ---
    [[nodiscard]] MazeMode mode() const { return mode_; }
    [[nodiscard]] int size() const { return size_; }
    [[nodiscard]] Tile tile(int x, int y) const;
    [[nodiscard]] float px() const { return px_; }
    [[nodiscard]] float py() const { return py_; }
    [[nodiscard]] float angle() const { return angle_; }
    [[nodiscard]] int hp() const { return hp_; }
    [[nodiscard]] int level() const { return level_; }
    [[nodiscard]] int score() const { return score_; }
    [[nodiscard]] int tapes_needed() const { return tapes_; }
    [[nodiscard]] int tapes_taken() const;
    [[nodiscard]] bool exit_open() const { return tapes_taken() >= tapes_; }
    [[nodiscard]] float muzzle() const { return muzzle_; }    // 0..1 after a shot
    [[nodiscard]] float hurt() const { return hurt_; }        // 0..1 after taking damage
    [[nodiscard]] float pulse_ready() const;                  // 0..1 charge of the shock pulse
    [[nodiscard]] float pulse_wave() const { return wave_; }  // 0..1 expanding ring after a pulse
    [[nodiscard]] float time() const { return time_; }
    [[nodiscard]] const std::array<Enemy, kMaxEnemies>& enemies() const { return enemies_; }
    [[nodiscard]] const std::array<Tape, kMaxTapes>& tapes() const { return tape_list_; }
    [[nodiscard]] const std::array<MazePopup, kMaxPopups>& popups() const { return popups_; }

    // --- for tests ---
    void set_player(float x, float y, float angle);
    void clear_enemies();
    Enemy* spawn_enemy(int cx, int cy, std::uint8_t kind);
    void set_tile(int x, int y, Tile t);
    [[nodiscard]] bool solid(float x, float y) const;   // inside a wall (or a closed exit)

private:
    void generate();
    void step(float dt, const MazeInput& in);
    void fire();
    void hop_enemies();
    void popup(MazePopup::Kind k);
    std::uint32_t rnd();
    float rndf() { return static_cast<float>(rnd() >> 8) / 16777216.0f; }
    [[nodiscard]] bool on_beat() const;

    std::array<Tile, kMazeMax * kMazeMax> map_{};
    std::array<std::uint8_t, kMazeMax * kMazeMax> dist_{}; // BFS steps to the player (enemy chase)
    std::array<int, kMazeMax * kMazeMax> queue_{};
    std::array<Enemy, kMaxEnemies> enemies_{};
    std::array<Tape, kMaxTapes> tape_list_{};
    std::array<MazePopup, kMaxPopups> popups_{};
    MazeMode mode_ = MazeMode::Title;
    std::uint32_t seed_ = 1, rng_ = 1;
    int size_ = 15;
    int level_ = 1;
    int hp_ = 5;
    int score_ = 0;
    int tapes_ = 3;
    float px_ = 1.5f, py_ = 1.5f, angle_ = 0;
    float cooldown_ = 0, muzzle_ = 0, hurt_ = 0, invul_ = 0, wave_ = 0;
    double pulse_beat_ = -1e9; // beat of the last shock pulse
    float time_ = 0, acc_ = 0;
    double beats_ = 0;
    double last_hop_ = -1; // beat index of the last enemy hop
    bool opened_ = false;
};

} // namespace vjjjj::shell::game
