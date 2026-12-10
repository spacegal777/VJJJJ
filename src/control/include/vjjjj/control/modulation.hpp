#pragma once

#include "vjjjj/doc/document.hpp"

#include <cstdint>
#include <unordered_map>
#include <vector>

namespace vjjjj::control {

struct MidiState;
class OscState;
struct AudioFeatures;
struct KeyState;

// The mouse over the program output (ADR-046), written by the shell once per frame. x, y are canvas
// coordinates 0..1 (y down, like shader uv); they keep their last value while the pointer is away.
struct PointerState {
    float x = 0.5f;
    float y = 0.5f;
    bool inside = false; // over the program picture
    bool down = false;   // left button held over the picture
};

struct ModSources {
    const MidiState* midi = nullptr;
    const OscState* osc = nullptr;
    const AudioFeatures* audio = nullptr;
    const KeyState* keys = nullptr; // computer keyboard (ADR-044)
    const PointerState* pointer = nullptr; // mouse over the program output (ADR-046)
};

struct ModClock {
    double time = 0.0;  // engine time in seconds
    double beats = 0.0; // musical time
};

// Modulator types (MODULATION_SYSTEM.md §3) and their parameters:
//   lfo     shape(0 sine,1 triangle,2 saw,3 square,4 sample&hold) rate(Hz or beats) sync(bool) phase
//   random  rate(Hz) smooth(bool)
//   midi_cc channel(0 = any) number kind(0 CC, 1 note velocity)
//   osc     address(string)
//   audio   band(0 low,1 mid,2 high,3 level,4 beat/onset,5..12 log band 1..8)
//   macro   value: a manual knob (FX Chain header) mapped to any number of parameters
//   seq     sequencer, lane (hex ids), slot: a glitch sequencer lane (GLITCH_SEQUENCER.md)
//   key     key(name) mode(0 hold, 1 toggle, 2 one-shot) attack release (seconds): a computer key
//           (ADR-044); the toggle state is runtime only
//   pointer output(0 x, 1 y, 2 pressed, 3 speed): the mouse over the program output (ADR-046);
//           speed 1 = crossing the whole canvas in one second
// Every modulator outputs 0..1.
[[nodiscard]] float lfo_value(int shape, double cycles, std::uint64_t seed);

// Mapping shaping (MOD-2). x and the result are 0..1.
[[nodiscard]] float map_curve(int curve, float x);
[[nodiscard]] float map_quantise(int steps, float x);

// Edge k (0..8) of the 8 log audio bands in Hz: band k spans edge(k)..edge(k+1).
[[nodiscard]] float audio_band_edge(int k);

// Evaluated once per frame on the render thread. Containers keep their capacity between frames.
class Modulation {
public:
    void evaluate(const doc::Document& d, const ModClock& clock, const ModSources& src);
    [[nodiscard]] float value(doc::ObjectId modulator) const;

    // `params` holds the node's base values (with defaults filled in); mappings targeting the node
    // are applied in document order.
    // Mappings whose target is driven by a playing timeline track are skipped (automation wins).
    void apply(const doc::Document& d, doc::ObjectId node, doc::ParamMap& params,
               const struct TimelinePlayback* timeline = nullptr) const;

    // Shaped value of a mapping (after smoothing, curve and steps) as evaluated this frame.
    [[nodiscard]] float mapping_value(doc::ObjectId mapping) const;

    // Lane value for the GUI (pattern plus live hits), as evaluated this frame.
    [[nodiscard]] float lane_value(doc::ObjectId lane) const;

private:
    std::unordered_map<doc::ObjectId, float> values_;
    struct LiveLane {
        bool down = false;
        double hit = -1e9; // beats of the last live hit (MIDI note / audio onset)
    };
    std::unordered_map<doc::ObjectId, LiveLane> live_;   // by lane id
    std::unordered_map<doc::ObjectId, float> lane_values_;
    std::unordered_map<doc::ObjectId, float> map_values_; // shaped, by mapping id
    std::unordered_map<doc::ObjectId, float> smoothed_;   // one-pole state, by mapping id
    struct KeyMod {
        bool down = false;
        bool on = false;   // toggle mode
        bool shot = false; // one-shot: rising towards 1
        float level = 0.0f;
    };
    std::unordered_map<doc::ObjectId, KeyMod> keys_; // by modulator id
    struct PointerMod {
        float x = 0.5f, y = 0.5f, speed = 0.0f;
        bool seen = false;
    };
    std::unordered_map<doc::ObjectId, PointerMod> pointers_; // by modulator id
    double last_time_ = 0.0;
};

} // namespace vjjjj::control
