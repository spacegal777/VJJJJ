#include "vjjjj/control/sections.hpp"

#include <algorithm>

namespace vjjjj::control {
namespace {

int index_of(const doc::Document& d, doc::ObjectId id) {
    if (!id.valid()) return -1;
    for (std::size_t i = 0; i < d.sections.list.size(); ++i)
        if (d.sections.list[i].id == id) return static_cast<int>(i);
    return -1;
}

} // namespace

bool SectionPlayer::launch(const doc::Document& d, int index, double beats, CuePlayer& cues, bool at_exact_beat) {
    if (index < 0 || index >= static_cast<int>(d.sections.list.size())) return false;
    const doc::Section& s = d.sections.list[static_cast<std::size_t>(index)];
    const doc::Cue* c = d.find_cue(s.cue);
    if (!c) return false;
    doc::Cue launch = *c;
    launch.quantize = at_exact_beat ? 0.0 : s.launch;
    if (s.fade >= 0.0) launch.fade = s.fade;
    cues.launch(launch, beats); // with quantize 0 the launch starts exactly at `beats`
    pending_ = s.id;
    pending_cue_ = c->id;
    return true;
}

bool SectionPlayer::go(const doc::Document& d, int index, double beats, CuePlayer& cues) {
    return launch(d, index, beats, cues, false);
}

bool SectionPlayer::next(const doc::Document& d, double beats, CuePlayer& cues) {
    const int n = static_cast<int>(d.sections.list.size());
    if (n == 0) return false;
    int from = pending(d);
    if (from < 0) from = current(d);
    int to = from + 1;
    if (to >= n) {
        if (!d.sections.loop && from >= 0) return false;
        to = 0;
    }
    return go(d, to, beats, cues);
}

bool SectionPlayer::prev(const doc::Document& d, double beats, CuePlayer& cues) {
    if (d.sections.list.empty()) return false;
    int from = pending(d);
    if (from < 0) from = current(d);
    return go(d, std::max(0, from - 1), beats, cues);
}

void SectionPlayer::update(const doc::Document& d, double beats, CuePlayer& cues) {
    if (pending_.valid()) {
        if (cues.cue() != pending_cue_ || cues.phase() == CuePlayer::Phase::Idle) {
            pending_ = {}; // another cue took over (or it was stopped) before the section began
        } else if (cues.phase() == CuePlayer::Phase::Fading || cues.phase() == CuePlayer::Phase::Holding) {
            current_ = pending_;
            started_ = cues.start_beat();
            pending_ = {};
        }
    }
    if (pending_.valid() || !d.sections.auto_advance) return;
    const int i = current(d);
    if (i < 0) return;
    const int bars = d.sections.list[static_cast<std::size_t>(i)].bars;
    if (bars <= 0) return;
    const double end = started_ + bars * kBeatsPerBar;
    if (beats < end) return;
    int to = i + 1;
    if (to >= static_cast<int>(d.sections.list.size())) {
        if (!d.sections.loop) return;
        to = 0;
    }
    if (launch(d, to, end, cues, true)) return;
    started_ = end; // the next section cannot launch (no cue): try again after another `bars`
}

void SectionPlayer::stop() {
    current_ = {};
    pending_ = {};
    pending_cue_ = {};
}

int SectionPlayer::current(const doc::Document& d) const { return index_of(d, current_); }
int SectionPlayer::pending(const doc::Document& d) const { return index_of(d, pending_); }

} // namespace vjjjj::control
