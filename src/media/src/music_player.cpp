#include "vjjjj/media/music_player.hpp"

#include "vjjjj/core/log.hpp"

#include <windows.h>
#include <audioclient.h>
#include <mmdeviceapi.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>

namespace vjjjj::media {

using Microsoft::WRL::ComPtr;

namespace {
constexpr std::uint64_t pack(std::uint64_t serial, MusicPlayer::State s) { return (serial << 8) | static_cast<std::uint64_t>(s); }
} // namespace

MusicPlayer::MusicPlayer() {
    wake_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    thread_ = std::thread([this] { thread_main(); });
}

MusicPlayer::~MusicPlayer() {
    Command q;
    q.op = Op::Quit;
    while (!commands_.try_push(q)) {
        SetEvent(wake_);
        Sleep(1);
    }
    SetEvent(wake_);
    if (thread_.joinable()) thread_.join();
    CloseHandle(wake_);
}

void MusicPlayer::post(Command c) {
    if (!commands_.try_push(std::move(c))) VJ_LOG_WARN("music: command queue full, command dropped");
    SetEvent(wake_);
}

MusicPlayer::State MusicPlayer::state() const {
    const std::uint64_t v = state_.load(std::memory_order_acquire);
    // A state that belongs to an earlier open() (the thread has not reached the new one yet).
    if ((v >> 8) != serial_.load(std::memory_order_acquire)) return State::Loading;
    return static_cast<State>(v & 0xff);
}

void MusicPlayer::open(std::string path, bool play, double start) {
    Command c;
    c.op = Op::Open;
    c.path = std::move(path);
    c.value = start;
    c.play = play;
    c.serial = serial_.fetch_add(1, std::memory_order_acq_rel) + 1;
    position_.store(start, std::memory_order_relaxed);
    post(std::move(c));
}
void MusicPlayer::play() { post({Op::Play}); }
void MusicPlayer::pause() { post({Op::Pause}); }
void MusicPlayer::seek(double seconds) {
    Command c;
    c.op = Op::Seek;
    c.value = seconds;
    position_.store(seconds, std::memory_order_relaxed); // the GUI shows the target at once
    post(std::move(c));
}
void MusicPlayer::close() {
    Command c;
    c.op = Op::Close;
    c.serial = serial_.fetch_add(1, std::memory_order_acq_rel) + 1;
    post(std::move(c));
}

bool MusicPlayer::poll_track(std::uint64_t have, Track& out) {
    std::unique_lock lock(track_mutex_, std::try_to_lock);
    if (!lock.owns_lock() || track_.version == have) return false;
    out = track_;
    return true;
}

void MusicPlayer::thread_main() {
    SetThreadDescription(GetCurrentThread(), L"vjjjj.music");
    const HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    HANDLE audio_ev = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    {
        std::unique_ptr<AudioFile> file;
        ComPtr<IAudioClient> client;
        ComPtr<IAudioRenderClient> render;
        ComPtr<IAudioClock> clock;
        UINT32 buffer_frames = 0;
        int rate = 0;
        bool playing = false, draining = false;
        double base = 0.0, duration = 0.0;
        float gain = -1.0f;
        std::uint64_t serial = 0;
        State st = State::Empty;
        std::vector<float> scratch;
        scratch.reserve(48000 * 2);

        auto set_state = [&](State s) {
            st = s;
            state_.store(pack(serial, s), std::memory_order_release);
        };
        std::uint64_t version = 0;
        auto publish = [&](Track t) {
            std::lock_guard lock(track_mutex_);
            t.version = ++version;
            track_ = std::move(t);
        };
        auto release_device = [&] {
            if (client) client->Stop();
            clock.Reset();
            render.Reset();
            client.Reset();
            playing = false;
        };
        auto open_device = [&]() -> bool {
            release_device();
            ComPtr<IMMDeviceEnumerator> en;
            ComPtr<IMMDevice> dev;
            if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&en))) ||
                FAILED(en->GetDefaultAudioEndpoint(eRender, eConsole, &dev)) ||
                FAILED(dev->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(client.GetAddressOf())))) {
                client.Reset();
                return false;
            }
            WAVEFORMATEX wf{};
            wf.wFormatTag = WAVE_FORMAT_IEEE_FLOAT;
            wf.nChannels = 2;
            wf.nSamplesPerSec = static_cast<DWORD>(rate);
            wf.wBitsPerSample = 32;
            wf.nBlockAlign = 8;
            wf.nAvgBytesPerSec = wf.nSamplesPerSec * wf.nBlockAlign;
            // The audio engine converts the file's rate to the device mix format.
            const DWORD flags = AUDCLNT_STREAMFLAGS_EVENTCALLBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
            if (FAILED(client->Initialize(AUDCLNT_SHAREMODE_SHARED, flags, 1000000 /* 100 ms */, 0, &wf, nullptr)) ||
                FAILED(client->SetEventHandle(audio_ev)) || FAILED(client->GetBufferSize(&buffer_frames)) ||
                FAILED(client->GetService(IID_PPV_ARGS(&render))) || FAILED(client->GetService(IID_PPV_ARGS(&clock)))) {
                release_device();
                return false;
            }
            return true;
        };
        auto update_position = [&] {
            if (!clock) return;
            UINT64 f = 0, p = 0;
            if (SUCCEEDED(clock->GetFrequency(&f)) && f && SUCCEEDED(clock->GetPosition(&p, nullptr))) {
                double t = base + static_cast<double>(p) / static_cast<double>(f);
                if (duration > 0) t = std::min(t, duration);
                position_.store(t, std::memory_order_relaxed);
            }
        };
        auto fill = [&]() -> HRESULT {
            UINT32 pad = 0;
            if (const HRESULT hr = client->GetCurrentPadding(&pad); FAILED(hr)) return hr;
            if (draining) {
                if (pad == 0) {
                    update_position();
                    client->Stop();
                    playing = false;
                    if (duration > 0) position_.store(duration, std::memory_order_relaxed);
                    set_state(State::Ended);
                }
                return S_OK;
            }
            const UINT32 room = buffer_frames - pad;
            if (room == 0) return S_OK;
            scratch.clear();
            const std::size_t got = file->read(scratch, room);
            if (got < room) draining = true; // the file ended inside this block
            if (got == 0) return S_OK;
            BYTE* data = nullptr;
            if (const HRESULT hr = render->GetBuffer(static_cast<UINT32>(got), &data); FAILED(hr)) return hr;
            const float v = std::clamp(volume.load(std::memory_order_relaxed), 0.0f, 1.0f);
            const float target = v * v; // closer to how loud it sounds
            if (gain < 0.0f) gain = target;
            const float k = 1.0f - std::exp(-1.0f / (static_cast<float>(rate) * 0.02f)); // ~20 ms ramp
            float* out = reinterpret_cast<float*>(data);
            for (std::size_t i = 0; i < got; ++i) {
                gain += (target - gain) * k;
                out[i * 2] = scratch[i * 2] * gain;
                out[i * 2 + 1] = scratch[i * 2 + 1] * gain;
            }
            return render->ReleaseBuffer(static_cast<UINT32>(got), 0);
        };
        auto start = [&] {
            draining = false;
            if (FAILED(fill()) || FAILED(client->Start())) {
                set_state(State::Failed);
                return;
            }
            playing = true;
            set_state(State::Playing);
        };
        auto do_seek = [&](double t, bool resume) {
            if (!file || !client) return;
            client->Stop();
            client->Reset(); // drops queued audio; the clock starts again at 0
            playing = false;
            if (!file->seek(t)) t = file->position();
            base = std::max(0.0, duration > 0 ? std::min(t, duration) : t);
            position_.store(base, std::memory_order_relaxed);
            draining = false;
            if (resume) start();
            else set_state(State::Paused);
        };

        for (;;) {
            HANDLE hs[2] = {wake_, audio_ev};
            WaitForMultipleObjects(playing ? 2u : 1u, hs, FALSE, playing ? 50 : INFINITE);
            bool quit = false;
            while (auto c = commands_.try_pop()) {
                switch (c->op) {
                case Op::Quit: quit = true; break;
                case Op::Close:
                    release_device();
                    file.reset();
                    serial = c->serial;
                    publish(Track{serial, 0, {}, {}, {}});
                    position_.store(0.0, std::memory_order_relaxed);
                    set_state(State::Empty);
                    break;
                case Op::Open: {
                    release_device();
                    file.reset();
                    serial = c->serial;
                    set_state(State::Loading);
                    Track t{serial, 0, c->path, {}, {}};
                    auto f = AudioFile::open(c->path);
                    if (!f) {
                        t.error = f.error();
                        VJ_LOG_WARN("music: {}", t.error);
                        publish(std::move(t));
                        set_state(State::Failed);
                        break;
                    }
                    file = std::move(*f);
                    t.info = file->info();
                    rate = t.info.sample_rate;
                    duration = t.info.duration;
                    if (!open_device()) {
                        t.error = "no audio output device";
                        file.reset();
                        publish(std::move(t));
                        set_state(State::Failed);
                        break;
                    }
                    publish(std::move(t));
                    gain = -1.0f;
                    do_seek(c->value, c->play);
                    break;
                }
                case Op::Play:
                    if (!file || !client || playing) break;
                    if (st == State::Ended) do_seek(0.0, true);
                    else start();
                    break;
                case Op::Pause:
                    if (!playing) break;
                    client->Stop(); // keeps the queued audio and the clock
                    playing = false;
                    update_position();
                    set_state(State::Paused);
                    break;
                case Op::Seek: do_seek(c->value, playing); break;
                }
                if (quit) break;
            }
            if (quit) break;
            if (playing) {
                if (const HRESULT hr = fill(); FAILED(hr)) {
                    // Usually the output device changed or went away: reopen the default one there.
                    update_position();
                    const double at = position_.load(std::memory_order_relaxed);
                    VJ_LOG_WARN("music: output lost (0x{:08x}), reopening", static_cast<unsigned>(hr));
                    if (open_device()) {
                        do_seek(at, true);
                    } else {
                        set_state(State::Failed);
                        std::lock_guard lock(track_mutex_);
                        track_.error = "audio output lost";
                        track_.version = ++version;
                    }
                }
                update_position();
            }
        }
        release_device();
    }
    CloseHandle(audio_ev);
    if (SUCCEEDED(co)) CoUninitialize();
}

} // namespace vjjjj::media
