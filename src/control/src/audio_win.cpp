// System-audio loopback capture with WASAPI (Windows backend of AudioInput).
#include "vjjjj/control/audio.hpp"

#include "vjjjj/core/log.hpp"
#include "vjjjj/core/platform.hpp"

#include <windows.h>
#include <audioclient.h>
#include <mmdeviceapi.h>
#include <wrl/client.h>

#include <algorithm>
#include <format>
#include <cmath>

namespace vjjjj::control {

using Microsoft::WRL::ComPtr;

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
    core::platform::set_thread_name("vjjjj.audio");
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
