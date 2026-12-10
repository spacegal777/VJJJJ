// MIDI input through WinMM (Windows backend of MidiInput).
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
