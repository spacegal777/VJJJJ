#include "vjjjj/control/audio.hpp"

#include "vjjjj/core/log.hpp"

#include <windows.h>
#include <audioclient.h>
#include <mmdeviceapi.h>
#include <wrl/client.h>

#include <algorithm>
#include <format>
#include <cmath>
#include <numbers>

namespace vjjjj::control {

using Microsoft::WRL::ComPtr;

void fft(std::span<std::complex<float>> a) {
    const std::size_t n = a.size();
    for (std::size_t i = 1, j = 0; i < n; ++i) {
        std::size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(a[i], a[j]);
    }
    for (std::size_t len = 2; len <= n; len <<= 1) {
        const float ang = -2.0f * std::numbers::pi_v<float> / static_cast<float>(len);
        const std::complex<float> wl(std::cos(ang), std::sin(ang));
        for (std::size_t i = 0; i < n; i += len) {
            std::complex<float> w(1.0f, 0.0f);
            for (std::size_t k = 0; k < len / 2; ++k) {
                const std::complex<float> u = a[i + k];
                const std::complex<float> v = a[i + k + len / 2] * w;
                a[i + k] = u + v;
                a[i + k + len / 2] = u - v;
                w *= wl;
            }
        }
    }
}

AudioAnalysis::AudioAnalysis(float sample_rate)
    : sample_rate_(sample_rate), ring_(kFftSize, 0.0f), work_(kFftSize), window_(kFftSize) {
    for (std::size_t i = 0; i < kFftSize; ++i) {
        window_[i] = 0.5f - 0.5f * std::cos(2.0f * std::numbers::pi_v<float> * static_cast<float>(i) / (kFftSize - 1));
    }
}

bool AudioAnalysis::push(std::span<const float> mono) {
    bool produced = false;
    for (float s : mono) {
        ring_[filled_ % kFftSize] = s;
        ++filled_;
        if (++since_last_ >= kFftSize / 2) { // 50% overlap
            since_last_ = 0;
            analyze();
            produced = true;
        }
    }
    return produced;
}

void AudioAnalysis::analyze() {
    const std::size_t start = filled_ % kFftSize;
    for (std::size_t i = 0; i < kFftSize; ++i) {
        work_[i] = {ring_[(start + i) % kFftSize] * window_[i], 0.0f};
    }
    fft(work_);
    const float bin_hz = sample_rate_ / kFftSize;
    auto band = [&](float lo, float hi) {
        const auto b0 = static_cast<std::size_t>(std::max(1.0f, lo / bin_hz));
        const auto b1 = std::min(kFftSize / 2, static_cast<std::size_t>(hi / bin_hz) + 1);
        float sum = 0.0f;
        for (std::size_t b = b0; b < b1; ++b) sum += std::abs(work_[b]);
        return b1 > b0 ? sum / static_cast<float>(b1 - b0) / (kFftSize / 4.0f) : 0.0f;
    };
    // Envelope: fast attack, slower release.
    auto follow = [](float cur, float target) { return target > cur ? cur + (target - cur) * 0.6f : cur + (target - cur) * 0.15f; };
    const float low = std::clamp(band(20, 250) * gain_ * 2.0f, 0.0f, 1.5f);
    const float mid = std::clamp(band(250, 2000) * gain_ * 4.0f, 0.0f, 1.5f);
    const float high = std::clamp(band(2000, 16000) * gain_ * 8.0f, 0.0f, 1.5f);
    float rms = 0.0f;
    for (float s : ring_) rms += s * s;
    rms = std::sqrt(rms / kFftSize) * gain_;

    features_.low = follow(features_.low, low);
    features_.mid = follow(features_.mid, mid);
    features_.high = follow(features_.high, high);
    features_.level = follow(features_.level, std::clamp(rms, 0.0f, 1.5f));
    for (std::size_t i = 0; i < features_.spectrum.size(); ++i) {
        const float f0 = 30.0f * std::pow(16000.0f / 30.0f, static_cast<float>(i) / 32.0f);
        const float f1 = 30.0f * std::pow(16000.0f / 30.0f, static_cast<float>(i + 1) / 32.0f);
        features_.spectrum[i] = follow(features_.spectrum[i], std::clamp(band(f0, f1) * gain_ * 4.0f, 0.0f, 1.0f));
    }
    for (std::size_t k = 0; k < features_.bands.size(); ++k) {
        float sum = 0.0f;
        for (std::size_t i = 0; i < 4; ++i) sum += features_.spectrum[k * 4 + i];
        features_.bands[k] = sum * 0.25f;
    }

    // Onset: low band jumps clearly above its running average.
    low_avg_ = low_avg_ * 0.95f + low * 0.05f;
    beat_hold_ = std::max(0.0f, beat_hold_ - 1.0f);
    if (low > low_avg_ * 1.5f && low > 0.08f && beat_hold_ <= 0.0f) {
        features_.beat = 1.0f;
        ++features_.beats;
        beat_hold_ = 8.0f; // ~90 ms at 48 kHz with 512-sample hops
    } else {
        features_.beat *= 0.85f;
    }
    features_.active = true;
}

std::string AudioInput::status() const {
    switch (status_.load()) {
    case NoDevice: return "no audio output device";
    case NoLoopback: return "loopback capture unavailable";
    case Capturing: return std::format("loopback capture {} Hz, {} ch", rate_.load(), channels_.load());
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
    SetThreadDescription(GetCurrentThread(), L"vjjjj.audio");
    const HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    [&] {
        ComPtr<IMMDeviceEnumerator> en;
        ComPtr<IMMDevice> dev;
        ComPtr<IAudioClient> client;
        ComPtr<IAudioCaptureClient> capture;
        if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&en))) ||
            FAILED(en->GetDefaultAudioEndpoint(eRender, eConsole, &dev)) ||
            FAILED(dev->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(client.GetAddressOf())))) {
            status_ = NoDevice;
            return;
        }
        WAVEFORMATEX* wf = nullptr;
        client->GetMixFormat(&wf);
        const int channels = wf->nChannels;
        const float rate = static_cast<float>(wf->nSamplesPerSec);
        bool is_float = wf->wFormatTag == WAVE_FORMAT_IEEE_FLOAT;
        if (wf->wFormatTag == WAVE_FORMAT_EXTENSIBLE) {
            is_float = reinterpret_cast<WAVEFORMATEXTENSIBLE*>(wf)->SubFormat == KSDATAFORMAT_SUBTYPE_IEEE_FLOAT;
        }
        const int bits = wf->wBitsPerSample;
        const HRESULT hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK, 200000, 0, wf, nullptr);
        CoTaskMemFree(wf);
        if (FAILED(hr) || FAILED(client->GetService(IID_PPV_ARGS(&capture)))) {
            status_ = NoLoopback;
            return;
        }
        client->Start();
        rate_ = static_cast<int>(rate);
        channels_ = channels;
        status_ = Capturing;
        VJ_LOG_INFO("audio: {}", status());

        AudioAnalysis analysis(rate);
        std::vector<float> mono;
        mono.reserve(48000);
        while (running_.load(std::memory_order_acquire)) {
            Sleep(5); // loopback has no event mode for silence; polling at 5 ms is cheap
            UINT32 packet = 0;
            while (SUCCEEDED(capture->GetNextPacketSize(&packet)) && packet > 0) {
                BYTE* data = nullptr;
                UINT32 frames = 0;
                DWORD flags = 0;
                if (FAILED(capture->GetBuffer(&data, &frames, &flags, nullptr, nullptr))) break;
                mono.resize(frames);
                if (flags & AUDCLNT_BUFFERFLAGS_SILENT) {
                    std::fill(mono.begin(), mono.end(), 0.0f);
                } else if (is_float && bits == 32) {
                    const float* s = reinterpret_cast<const float*>(data);
                    for (UINT32 f = 0; f < frames; ++f) {
                        float sum = 0;
                        for (int c = 0; c < channels; ++c) sum += s[f * channels + c];
                        mono[f] = sum / channels;
                    }
                } else if (bits == 16) {
                    const std::int16_t* s = reinterpret_cast<const std::int16_t*>(data);
                    for (UINT32 f = 0; f < frames; ++f) {
                        float sum = 0;
                        for (int c = 0; c < channels; ++c) sum += s[f * channels + c] / 32768.0f;
                        mono[f] = sum / channels;
                    }
                } else {
                    std::fill(mono.begin(), mono.end(), 0.0f);
                }
                capture->ReleaseBuffer(frames);
                analysis.set_gain(gain.load(std::memory_order_relaxed));
                if (analysis.push(mono)) {
                    features_.write_buffer() = analysis.features();
                    features_.publish();
                }
            }
        }
        client->Stop();
        status_ = Stopped;
    }();
    if (SUCCEEDED(co)) CoUninitialize();
}

} // namespace vjjjj::control
