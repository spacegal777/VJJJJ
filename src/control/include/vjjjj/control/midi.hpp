#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

namespace vjjjj::control {

// Latest MIDI controller values, written by the MIDI callback thread, read by the render thread
// at frame prep (MODULATION_SYSTEM.md §5). Lock-free; one atomic float per (channel, controller).
struct MidiState {
    std::array<std::atomic<float>, 16 * 128> cc{};      // 0..1
    std::array<std::atomic<float>, 16 * 128> note{};    // velocity 0..1, 0 = off
    std::atomic<std::uint32_t> last_event{0};           // (kind << 16) | (channel << 8) | number
    std::atomic<std::uint32_t> event_count{0};

    [[nodiscard]] float get_cc(int channel, int number) const; // channel 0 = any (latest)
    [[nodiscard]] float get_note(int channel, int number) const;
    std::array<std::atomic<float>, 128> any_cc{};
    std::array<std::atomic<float>, 128> any_note{};

    void on_message(std::uint32_t msg); // raw short message from midiInProc
};

enum : std::uint32_t { kMidiKindCC = 1, kMidiKindNote = 2 };

// Opens every MIDI input device (WinMM). Rescan to pick up newly connected devices.
class MidiInput {
public:
    explicit MidiInput(MidiState& state) : state_(state) {}
    ~MidiInput();
    MidiInput(const MidiInput&) = delete;
    MidiInput& operator=(const MidiInput&) = delete;

    void open_all();
    void close_all();
    [[nodiscard]] const std::vector<std::string>& device_names() const { return names_; }

private:
    MidiState& state_;
    std::vector<void*> handles_; // HMIDIIN per device (Windows); CoreMIDI client and port (macOS)
    std::vector<std::string> names_;
};

} // namespace vjjjj::control
