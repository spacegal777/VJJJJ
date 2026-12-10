// MIDI input through CoreMIDI (macOS backend of MidiInput). Every source is connected to one input
// port; MIDI 1.0 channel-voice messages are handed to MidiState in the same packed form as WinMM
// (status | data1 << 8 | data2 << 16).
#include "vjjjj/control/midi.hpp"

#include "vjjjj/core/log.hpp"

#include <CoreFoundation/CoreFoundation.h>
#include <CoreMIDI/CoreMIDI.h>

namespace vjjjj::control {
namespace {

std::string name_of(MIDIObjectRef obj) {
    CFStringRef name = nullptr;
    if (MIDIObjectGetStringProperty(obj, kMIDIPropertyDisplayName, &name) != noErr || !name) return "MIDI source";
    char buf[256] = {};
    CFStringGetCString(name, buf, sizeof(buf), kCFStringEncodingUTF8);
    CFRelease(name);
    return buf;
}

// handles_ holds the client and the port (CoreMIDI object refs are 32-bit ids).
void* pack(MIDIObjectRef r) {
    return reinterpret_cast<void*>(static_cast<std::uintptr_t>(r));
}
MIDIObjectRef unpack(void* p) {
    return static_cast<MIDIObjectRef>(reinterpret_cast<std::uintptr_t>(p));
}

} // namespace

MidiInput::~MidiInput() {
    close_all();
}

void MidiInput::open_all() {
    close_all();
    MIDIClientRef client = 0;
    if (MIDIClientCreate(CFSTR("VJJJJ"), nullptr, nullptr, &client) != noErr) {
        VJ_LOG_WARN("MIDI: CoreMIDI is not available");
        return;
    }
    MidiState* state = &state_;
    MIDIPortRef port = 0;
    const OSStatus st = MIDIInputPortCreateWithProtocol(
        client, CFSTR("VJJJJ input"), kMIDIProtocol_1_0, &port, ^(const MIDIEventList* list, void*) {
            const MIDIEventPacket* p = &list->packet[0];
            for (UInt32 i = 0; i < list->numPackets; ++i) {
                for (UInt32 w = 0; w < p->wordCount; ++w) {
                    const UInt32 word = p->words[w];
                    if ((word >> 28) != 0x2) continue; // MIDI 1.0 channel voice message (UMP type 2)
                    const std::uint32_t status = (word >> 16) & 0xff, d1 = (word >> 8) & 0x7f, d2 = word & 0x7f;
                    state->on_message(status | (d1 << 8) | (d2 << 16));
                }
                p = MIDIEventPacketNext(p);
            }
        });
    if (st != noErr) {
        VJ_LOG_WARN("MIDI: cannot create an input port ({})", static_cast<int>(st));
        MIDIClientDispose(client);
        return;
    }
    handles_ = {pack(client), pack(port)};
    const ItemCount n = MIDIGetNumberOfSources();
    for (ItemCount i = 0; i < n; ++i) {
        const MIDIEndpointRef src = MIDIGetSource(i);
        if (!src) continue;
        const std::string name = name_of(src);
        if (MIDIPortConnectSource(port, src, nullptr) != noErr) {
            VJ_LOG_WARN("MIDI: cannot open '{}'", name);
            continue;
        }
        names_.push_back(name);
        VJ_LOG_INFO("MIDI: opened '{}'", name);
    }
}

void MidiInput::close_all() {
    if (handles_.size() == 2) {
        MIDIPortDispose(unpack(handles_[1])); // disconnects every source
        MIDIClientDispose(unpack(handles_[0]));
    }
    handles_.clear();
    names_.clear();
}

} // namespace vjjjj::control
