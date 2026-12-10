#pragma once

#include "vjjjj/control/cues.hpp"
#include "vjjjj/doc/document.hpp"

namespace vjjjj::control {

// Moves through the document's sections (ADR-044) on the render thread. A section is launched as
// its cue on the cue player, with the section's launch grid and fade; it becomes current when its
// fade starts. With auto-advance on, a section with `bars` > 0 launches the next one exactly
// `bars` bars (4 beats each) after it started.
class SectionPlayer {
public:
    static constexpr double kBeatsPerBar = 4.0;

    // Launches section `index`. False when there is no such section or its cue is missing.
    bool go(const doc::Document& d, int index, double beats, CuePlayer& cues);
    bool next(const doc::Document& d, double beats, CuePlayer& cues); // after the last: first if looping
    bool prev(const doc::Document& d, double beats, CuePlayer& cues);
    // Once per frame after CuePlayer::update.
    void update(const doc::Document& d, double beats, CuePlayer& cues);
    void stop();

    [[nodiscard]] int current(const doc::Document& d) const; // index, -1 = none
    [[nodiscard]] int pending(const doc::Document& d) const; // launched, waiting for its grid
    [[nodiscard]] double started() const { return started_; } // beat the current section began
    [[nodiscard]] doc::ObjectId current_id() const { return current_; }

private:
    bool launch(const doc::Document& d, int index, double beats, CuePlayer& cues, bool at_exact_beat);
    doc::ObjectId current_;
    doc::ObjectId pending_;
    doc::ObjectId pending_cue_;
    double started_ = 0.0;
};

} // namespace vjjjj::control
