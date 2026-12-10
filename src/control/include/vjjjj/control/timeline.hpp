#pragma once

#include "vjjjj/doc/document.hpp"

#include <vector>

namespace vjjjj::control {

// Value of a track at time `t` (beats). Before the first key: first value; after the last: last.
[[nodiscard]] float evaluate_track(const doc::Track& track, double t);

// What the timeline does this frame. `timeline == nullptr` means stopped (tracks have no effect).
struct TimelinePlayback {
    const doc::Timeline* timeline = nullptr;
    double position = 0.0;                                  // beats
    const std::vector<doc::ParamTarget>* recording = nullptr; // punched-in targets: not played back
    [[nodiscard]] bool overrides(doc::ObjectId node, const std::string& param, int component) const;
};

// Replaces base values of `node`'s parameters with enabled tracks (MODULATION_SYSTEM.md §2).
void apply_timeline(const TimelinePlayback& pb, doc::ObjectId node, doc::ParamMap& params);

} // namespace vjjjj::control
