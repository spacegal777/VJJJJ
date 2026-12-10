#pragma once

#include "vjjjj/engine/gpu_context.hpp"

#include <array>
#include <cstdint>
#include <filesystem>

namespace vjjjj::engine {

class ShaderLibrary;

// Counts luminance flashes (FX_LIBRARY.md §6, ADR-033): a transition is a change of the frame's
// mean relative luminance by at least `threshold` in the direction opposite to the previous one,
// measured from the last extreme. Two transitions make one flash. Pure CPU; deterministic.
class FlashCounter {
public:
    explicit FlashCounter(float threshold = 0.1f) : threshold_(threshold) {}
    void add(double time, float luma);
    // Flashes in the last second ending at `now`.
    [[nodiscard]] float flashes_per_second(double now) const;
    void reset();

private:
    float threshold_;
    float extreme_ = -1.0f; // < 0: no sample yet
    int dir_ = 0;           // +1 rising, -1 falling, 0 unknown
    std::array<double, 128> transitions_{};
    std::uint32_t count_ = 0; // total transitions recorded (ring index)
};

// Output analysis and the optional limiter, on the render thread. measure() reduces the program
// output to 8x8 averages on the GPU and reads them back several frames later (no stall).
// In Limit mode, limit() returns a copy of the output whose per-pixel change per frame is slew-
// limited while the measured flash rate is above the limit; otherwise it returns the input.
class FlashGuard {
public:
    enum class Mode { Off = 0, Warn = 1, Limit = 2 };
    struct State {
        float flashes_per_second = 0.0f;
        float luma = 0.0f;
        bool limiting = false;
        bool measured = false;
    };

    FlashGuard(GpuContext& gpu, ShaderLibrary& shaders, std::filesystem::path probe_shader, std::filesystem::path limit_shader);
    ~FlashGuard();

    void measure(ID3D12GraphicsCommandList* cmd, Texture& out, Mode mode, double time, std::uint64_t frame);
    Texture& limit(ID3D12GraphicsCommandList* cmd, Texture& out, Mode mode, float limit_hz, double delta);
    [[nodiscard]] const State& state() const { return state_; }

private:
    static constexpr int kProbe = 8;   // 8x8 averages
    static constexpr int kSlots = 8;   // readback ring; a slot is read kSlots - 1 frames later
    struct Slot {
        ComPtr<ID3D12Resource> buffer;
        std::uint64_t frame = 0;
        double time = 0.0;
        bool pending = false;
    };
    void read_back(std::uint64_t frame);

    GpuContext& gpu_;
    ShaderLibrary& shaders_;
    std::filesystem::path probe_shader_, limit_shader_;
    Texture probe_;
    std::array<Slot, kSlots> slots_{};
    std::uint32_t pitch_ = 0;
    std::array<Texture, 2> limited_{}; // ping-pong: previous limited frame / this frame
    int current_ = 0;
    bool history_valid_ = false;
    FlashCounter counter_;
    State state_;
    double clock_ = 0.0;      // seconds of Limit mode (frame deltas)
    double last_over_ = -1e9; // clock_ when the rate was last above the limit
};

} // namespace vjjjj::engine
