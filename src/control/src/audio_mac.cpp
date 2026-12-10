// Audio analysis input on macOS (backend of AudioInput): the default input device through an
// AudioQueue. macOS has no system-audio loopback like WASAPI; to analyse what the Mac plays, route
// it through a loopback device (e.g. BlackHole) and make that the input (KNOWN_LIMITATIONS.md).
//
// The AudioQueue callback only copies samples into a lock-free ring; the analysis runs on this
// module's own thread, as on Windows.
#include "vjjjj/control/audio.hpp"

#include "vjjjj/core/log.hpp"
#include "vjjjj/core/platform.hpp"
#include "vjjjj/core/spsc_queue.hpp"

#include <AudioToolbox/AudioToolbox.h>

#include <chrono>
#include <format>
#include <memory>
#include <thread>
#include <vector>

namespace vjjjj::control {
namespace {

constexpr double kRate = 48000.0;
constexpr UInt32 kFramesPerBuffer = 512;
using Ring = core::SpscQueue<float, 1 << 16>;

void on_input(void* user, AudioQueueRef queue, AudioQueueBufferRef buffer, const AudioTimeStamp*, UInt32,
              const AudioStreamPacketDescription*) {
    auto* ring = static_cast<Ring*>(user);
    const auto* samples = static_cast<const float*>(buffer->mAudioData);
    const UInt32 n = buffer->mAudioDataByteSize / sizeof(float);
    for (UInt32 i = 0; i < n; ++i) (void)ring->try_push(samples[i]); // full: drop (analysis is behind)
    AudioQueueEnqueueBuffer(queue, buffer, 0, nullptr);
}

} // namespace

std::string AudioInput::status() const {
    switch (status_.load()) {
    case NoDevice: return "no audio input device";
    case NoLoopback: return "audio input could not start (microphone permission?)";
    case Capturing: return std::format("audio input {} Hz, {} ch (default input device)", rate_.load(), channels_.load());
    default: return "stopped";
    }
}

AudioInput::~AudioInput() {
    stop();
}

void AudioInput::start() {
    if (running_.exchange(true)) return;
    thread_ = std::thread([this] { thread_main(); });
}

void AudioInput::stop() {
    if (!running_.exchange(false)) return;
    if (thread_.joinable()) thread_.join();
}

void AudioInput::thread_main() {
    core::platform::set_thread_name("vjjjj.audio");
    // Mono 32-bit float; the queue converts from the device format.
    AudioStreamBasicDescription fmt{};
    fmt.mSampleRate = kRate;
    fmt.mFormatID = kAudioFormatLinearPCM;
    fmt.mFormatFlags = kAudioFormatFlagIsFloat | kAudioFormatFlagIsPacked;
    fmt.mBytesPerPacket = sizeof(float);
    fmt.mFramesPerPacket = 1;
    fmt.mBytesPerFrame = sizeof(float);
    fmt.mChannelsPerFrame = 1;
    fmt.mBitsPerChannel = 32;

    auto ring = std::make_unique<Ring>();
    AudioQueueRef queue = nullptr;
    if (AudioQueueNewInput(&fmt, on_input, ring.get(), nullptr, nullptr, 0, &queue) != noErr || !queue) {
        status_ = NoDevice;
        return;
    }
    for (int i = 0; i < 3; ++i) {
        AudioQueueBufferRef buf = nullptr;
        if (AudioQueueAllocateBuffer(queue, kFramesPerBuffer * sizeof(float), &buf) == noErr) AudioQueueEnqueueBuffer(queue, buf, 0, nullptr);
    }
    if (AudioQueueStart(queue, nullptr) != noErr) {
        AudioQueueDispose(queue, true);
        status_ = NoLoopback;
        return;
    }
    rate_ = static_cast<int>(kRate);
    channels_ = 1;
    status_ = Capturing;
    VJ_LOG_INFO("audio: {}", status());

    AudioAnalysis analysis(static_cast<float>(kRate));
    std::vector<float> mono;
    mono.reserve(1 << 16);
    while (running_.load(std::memory_order_acquire)) {
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
        mono.clear();
        while (auto s = ring->try_pop()) mono.push_back(*s);
        if (mono.empty()) continue;
        analysis.set_gain(gain.load(std::memory_order_relaxed));
        if (analysis.push(mono)) {
            features_.write_buffer() = analysis.features();
            features_.publish();
        }
    }
    AudioQueueStop(queue, true);
    AudioQueueDispose(queue, true); // after this no callback touches the ring
    status_ = Stopped;
}

} // namespace vjjjj::control
