#include "vjjjj/control/midi.hpp"

#include "vjjjj/core/log.hpp"

#include <windows.h>
#include <mmsystem.h>

namespace vjjjj::control {
namespace {

void CALLBACK midi_proc(HMIDIIN, UINT msg, DWORD_PTR instance, DWORD_PTR param1, DWORD_PTR) {
    if (msg == MIM_DATA) {
        reinterpret_cast<MidiState*>(instance)->on_message(static_cast<std::uint32_t>(param1));
    }
}

std::string narrow(const wchar_t* w) {
    const int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
    std::string s(static_cast<std::size_t>(n > 0 ? n - 1 : 0), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w, -1, s.data(), n, nullptr, nullptr);
    return s;
}

} // namespace

float MidiState::get_cc(int channel, int number) const {
    if (number < 0 || number > 127) return 0.0f;
    if (channel <= 0 || channel > 16) return any_cc[static_cast<std::size_t>(number)].load(std::memory_order_relaxed);
    return cc[static_cast<std::size_t>((channel - 1) * 128 + number)].load(std::memory_order_relaxed);
}

float MidiState::get_note(int channel, int number) const {
    if (number < 0 || number > 127) return 0.0f;
    if (channel <= 0 || channel > 16) return any_note[static_cast<std::size_t>(number)].load(std::memory_order_relaxed);
    return note[static_cast<std::size_t>((channel - 1) * 128 + number)].load(std::memory_order_relaxed);
}

void MidiState::on_message(std::uint32_t msg) {
    const std::uint32_t status = msg & 0xF0;
    const std::uint32_t ch = msg & 0x0F;
    const std::uint32_t d1 = (msg >> 8) & 0x7F;
    const std::uint32_t d2 = (msg >> 16) & 0x7F;
    const float v = static_cast<float>(d2) / 127.0f;
    const std::size_t idx = ch * 128 + d1;
    switch (status) {
    case 0xB0:
        cc[idx].store(v, std::memory_order_relaxed);
        any_cc[d1].store(v, std::memory_order_relaxed);
        last_event.store((kMidiKindCC << 16) | ((ch + 1) << 8) | d1, std::memory_order_relaxed);
        event_count.fetch_add(1, std::memory_order_release);
        break;
    case 0x90:
    case 0x80: {
        const float vel = status == 0x90 ? v : 0.0f;
        note[idx].store(vel, std::memory_order_relaxed);
        any_note[d1].store(vel, std::memory_order_relaxed);
        if (vel > 0.0f) {
            last_event.store((kMidiKindNote << 16) | ((ch + 1) << 8) | d1, std::memory_order_relaxed);
            event_count.fetch_add(1, std::memory_order_release);
        }
        break;
    }
    default:
        break;
    }
}

MidiInput::~MidiInput() {
    close_all();
}

void MidiInput::open_all() {
    close_all();
    const UINT n = midiInGetNumDevs();
    for (UINT i = 0; i < n; ++i) {
        MIDIINCAPSW caps{};
        if (midiInGetDevCapsW(i, &caps, sizeof(caps)) != MMSYSERR_NOERROR) continue;
        HMIDIIN h = nullptr;
        if (midiInOpen(&h, i, reinterpret_cast<DWORD_PTR>(&midi_proc), reinterpret_cast<DWORD_PTR>(&state_), CALLBACK_FUNCTION) !=
            MMSYSERR_NOERROR) {
            VJ_LOG_WARN("MIDI: cannot open '{}' (in use by another application?)", narrow(caps.szPname));
            continue;
        }
        midiInStart(h);
        handles_.push_back(h);
        names_.push_back(narrow(caps.szPname));
        VJ_LOG_INFO("MIDI: opened '{}'", names_.back());
    }
}

void MidiInput::close_all() {
    for (void* h : handles_) {
        midiInStop(static_cast<HMIDIIN>(h));
        midiInClose(static_cast<HMIDIIN>(h));
    }
    handles_.clear();
    names_.clear();
}

} // namespace vjjjj::control
