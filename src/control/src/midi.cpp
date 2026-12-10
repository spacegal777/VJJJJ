#include "vjjjj/control/midi.hpp"

namespace vjjjj::control {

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

} // namespace vjjjj::control
