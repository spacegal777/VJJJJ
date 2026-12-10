#pragma once

#include "vjjjj/core/triple_buffer.hpp"

#include <array>
#include <atomic>
#include <complex>
#include <cstdint>
#include <span>
#include <string>
#include <thread>
#include <vector>

namespace vjjjj::control {

struct AudioFeatures {
    float low = 0, mid = 0, high = 0, level = 0; // smoothed, roughly 0..1 after gain
    float beat = 0;                              // 1 on an onset in the low band, decays to 0
    std::uint64_t beats = 0;                     // onset counter
    std::array<float, 32> spectrum{};            // log-spaced bands, 0..1
    std::array<float, 8> bands{};                // 8 log bands (each the mean of 4 spectrum bands), 0..1
    bool active = false;
};

// Radix-2 FFT, in place. n must be a power of two.
void fft(std::span<std::complex<float>> data);

// Turns blocks of mono samples into features. Pure computation, testable without a device.
class AudioAnalysis {
public:
    static constexpr std::size_t kFftSize = 1024;
    explicit AudioAnalysis(float sample_rate);
    // Feed samples; returns true when at least one new analysis frame was produced.
    bool push(std::span<const float> mono);
    [[nodiscard]] const AudioFeatures& features() const { return features_; }
    void set_gain(float g) { gain_ = g; }

private:
    void analyze();
    float sample_rate_;
    float gain_ = 4.0f;
    std::vector<float> ring_;
    std::size_t filled_ = 0;
    std::size_t since_last_ = 0;
    std::vector<std::complex<float>> work_;
    std::vector<float> window_;
    AudioFeatures features_;
    float low_avg_ = 0.0f;
    float beat_hold_ = 0.0f;
};

// Captures the default output device in loopback (whatever the PC is playing) with WASAPI and
// publishes features through a triple buffer. Capture and analysis share one thread: this is a
// capture client, not a hard real-time render callback, so a late wake-up only buffers more.
class AudioInput {
public:
    AudioInput() = default;
    ~AudioInput();
    AudioInput(const AudioInput&) = delete;
    AudioInput& operator=(const AudioInput&) = delete;

    void start();
    void stop();
    [[nodiscard]] bool running() const { return running_.load(); }
    [[nodiscard]] std::string status() const;

    // Render thread: latest features (single reader).
    const AudioFeatures& read() {
        features_.update();
        return features_.read_buffer();
    }
    std::atomic<float> gain{4.0f};

private:
    void thread_main();
    std::atomic<bool> running_{false};
    std::thread thread_;
    enum Status : int { Stopped, NoDevice, NoLoopback, Capturing };
    std::atomic<int> status_{Stopped};
    std::atomic<int> rate_{0};
    std::atomic<int> channels_{0};
    core::TripleBuffer<AudioFeatures> features_;
};

} // namespace vjjjj::control
