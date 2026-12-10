#pragma once

#include "vjjjj/doc/document.hpp"

#include <cstdint>
#include <vector>

namespace vjjjj::control {

struct MidiState;
class OscState;

// Plays cue launches (ROADMAP M11) on the render thread. A launch waits for the next quantise
// boundary, then fades each stored parameter from its value at that moment to the stored value.
// When the fade ends the owner commits the values to the document (doc::recall_cue) and the player
// keeps holding them until the new document snapshot contains them, so the output never jumps.
//
// Value order per node: base value -> cue fade -> timeline -> mappings (MODULATION_SYSTEM.md §2).
class CuePlayer {
public:
    enum class Phase { Idle, Waiting, Fading, Holding };

    // Starts `cue` at the next multiple of cue.quantize beats after `beats` (now if quantize == 0).
    // Replaces a running launch; parameters it was fading continue from their current value.
    void launch(const doc::Cue& cue, double beats);
    void stop(); // drop the launch; parameters return to their document values

    // Once per frame, before apply(). Returns true exactly once when the fade completes: the
    // owner should then submit doc::recall_cue(cue()).
    bool update(const doc::Document& d, double beats, double time);

    // Overrides `params` (base values, defaults filled in) of `node` with the fading values.
    void apply(doc::ObjectId node, doc::ParamMap& params);

    [[nodiscard]] Phase phase() const { return phase_; }
    [[nodiscard]] doc::ObjectId cue() const { return cue_; }
    [[nodiscard]] double start_beat() const { return start_; }
    // 0..1 progress of the fade (1 while holding).
    [[nodiscard]] double progress(double beats) const;

    static constexpr double kHoldTimeout = 2.0; // seconds before giving up waiting for the snapshot

private:
    struct Entry {
        doc::ObjectId node;
        std::string param;
        doc::Value from;
        doc::Value to;
        bool has_from = false;
        bool snap = false;
    };
    [[nodiscard]] doc::Value current(const Entry& e) const;

    Phase phase_ = Phase::Idle;
    doc::ObjectId cue_;
    double start_ = 0.0;
    double fade_ = 0.0;
    double t_ = 0.0;          // eased progress of the current frame
    double hold_since_ = 0.0; // engine time when Holding began
    std::vector<Entry> entries_;
};

// Momentary cues (ADR-044). While the trigger is held the cue's look fades in over cue.fade beats on
// top of what the cue player shows; on release it fades out again. Nothing is written to the
// document. Several can be held at once; later presses are applied on top.
class CueFlash {
public:
    void press(const doc::Cue& cue, double beats);
    void release(doc::ObjectId cue);
    void update(double beats); // once per frame, before apply()
    void apply(doc::ObjectId node, doc::ParamMap& params) const;
    void clear() { flashes_.clear(); }
    [[nodiscard]] float level(doc::ObjectId cue) const; // 0..1, 0 when not held
    [[nodiscard]] bool empty() const { return flashes_.empty(); }

private:
    struct Flash {
        doc::ObjectId cue;
        std::vector<doc::CueValue> values;
        double fade = 0.0;
        double last = 0.0; // beats at the previous update
        float level = 0.0f;
        bool down = true;
    };
    std::vector<Flash> flashes_;
};

// Rising-edge detection for cue triggers (MIDI notes, OSC values > 0.5). Returns cues to launch.
class CueTriggers {
public:
    // `released` (optional) receives cues whose trigger went up again (momentary cues).
    void poll(const doc::Document& d, const MidiState* midi, const OscState* osc, std::vector<doc::ObjectId>& fired,
              std::vector<doc::ObjectId>* released = nullptr);

private:
    struct State {
        doc::ObjectId cue;
        std::uint64_t config = 0; // trigger settings; a change re-adopts the state without firing
        bool down = false;
    };
    std::vector<State> state_;
};

// Rising-edge detection for media bin slot triggers (MIDI notes, OSC values > 0.5).
class BinTriggers {
public:
    struct Fired {
        doc::ObjectId bin;
        int slot = -1;
    };
    void poll(const doc::Document& d, const MidiState* midi, const OscState* osc, std::vector<Fired>& fired);

private:
    struct State {
        doc::ObjectId bin;
        int slot = -1;
        std::uint64_t config = 0;
        bool down = false;
        bool seen = false;
    };
    std::vector<State> state_;
};

// Rising-edge detection for glitch sequencer patterns bound to MIDI notes (pattern switching).
class PatternTriggers {
public:
    struct Fired {
        doc::ObjectId sequencer;
        int pattern = -1;
    };
    void poll(const doc::Document& d, const MidiState* midi, std::vector<Fired>& fired);

private:
    struct State {
        doc::ObjectId sequencer;
        int pattern = -1;
        std::uint64_t config = 0;
        bool down = false;
        bool seen = false;
    };
    std::vector<State> state_;
};

} // namespace vjjjj::control
