#include "vjjjj/control/cues.hpp"

#include "vjjjj/control/midi.hpp"
#include "vjjjj/control/osc.hpp"

#include <algorithm>
#include <cmath>

namespace vjjjj::control {

void CuePlayer::launch(const doc::Cue& cue, double beats) {
    std::vector<Entry> next;
    next.reserve(cue.values.size());
    for (const doc::CueValue& v : cue.values) {
        Entry e;
        e.node = v.node;
        e.param = v.param;
        e.to = v.value;
        e.snap = v.snap || v.value.is_string;
        // A parameter the previous launch is still moving continues from where it is now.
        if (phase_ == Phase::Fading || phase_ == Phase::Holding) {
            for (const Entry& old : entries_) {
                if (old.has_from && old.node == e.node && old.param == e.param) {
                    e.from = current(old);
                    e.has_from = true;
                    break;
                }
            }
        }
        next.push_back(std::move(e));
    }
    entries_ = std::move(next);
    cue_ = cue.id;
    fade_ = std::max(0.0, cue.fade);
    start_ = cue.quantize > 0.0 ? std::ceil(beats / cue.quantize - 1e-9) * cue.quantize : beats;
    t_ = 0.0;
    phase_ = Phase::Waiting;
}

void CuePlayer::stop() {
    phase_ = Phase::Idle;
    entries_.clear();
    cue_ = {};
}

double CuePlayer::progress(double beats) const {
    switch (phase_) {
    case Phase::Idle:
    case Phase::Waiting: return 0.0;
    case Phase::Holding: return 1.0;
    case Phase::Fading: return fade_ > 0.0 ? std::clamp((beats - start_) / fade_, 0.0, 1.0) : 1.0;
    }
    return 0.0;
}

bool CuePlayer::update(const doc::Document& d, double beats, double time) {
    if (phase_ == Phase::Waiting && beats >= start_) phase_ = Phase::Fading;
    if (phase_ == Phase::Fading) {
        const double raw = fade_ > 0.0 ? (beats - start_) / fade_ : 1.0;
        if (raw >= 1.0) {
            t_ = 1.0;
            phase_ = Phase::Holding;
            hold_since_ = time;
            return true;
        }
        const double x = std::clamp(raw, 0.0, 1.0);
        t_ = x * x * (3.0 - 2.0 * x); // smoothstep
        return false;
    }
    if (phase_ == Phase::Holding) {
        // Release once the document holds the values (the recall command has been applied).
        bool settled = true;
        for (const Entry& e : entries_) {
            const doc::Node* n = d.find_node(e.node);
            if (!n) continue;
            auto it = n->params.find(e.param);
            if (it == n->params.end() || !(it->second == e.to)) {
                settled = false;
                break;
            }
        }
        if (settled || time - hold_since_ > kHoldTimeout) stop();
    }
    return false;
}

doc::Value CuePlayer::current(const Entry& e) const {
    if (e.snap || e.to.is_string || e.from.is_string) return t_ >= 0.5 ? e.to : e.from;
    doc::Value v = e.to;
    for (std::size_t i = 0; i < 4; ++i) {
        v.v[i] = static_cast<float>(e.from.v[i] + (e.to.v[i] - e.from.v[i]) * t_);
    }
    return v;
}

void CuePlayer::apply(doc::ObjectId node, doc::ParamMap& params) {
    if (phase_ != Phase::Fading && phase_ != Phase::Holding) return;
    for (Entry& e : entries_) {
        if (e.node != node) continue;
        auto it = params.find(e.param);
        if (it == params.end()) continue; // parameter no longer exists on this node type
        if (!e.has_from) {
            e.from = it->second;
            e.has_from = true;
        }
        it->second = current(e);
    }
}

void CueFlash::press(const doc::Cue& cue, double beats) {
    for (Flash& f : flashes_) {
        if (f.cue == cue.id) {
            f.down = true;
            f.last = beats;
            return;
        }
    }
    Flash f;
    f.cue = cue.id;
    f.values = cue.values;
    f.fade = std::max(0.0, cue.fade);
    f.last = beats;
    f.level = f.fade > 0.0 ? 0.0f : 1.0f;
    flashes_.push_back(std::move(f));
}

void CueFlash::release(doc::ObjectId cue) {
    for (Flash& f : flashes_)
        if (f.cue == cue) f.down = false;
}

void CueFlash::update(double beats) {
    for (Flash& f : flashes_) {
        const double step = f.fade > 0.0 ? std::max(0.0, beats - f.last) / f.fade : 1.0;
        f.last = beats;
        f.level = static_cast<float>(std::clamp(f.level + (f.down ? step : -step), 0.0, 1.0));
    }
    std::erase_if(flashes_, [](const Flash& f) { return !f.down && f.level <= 0.0f; });
}

float CueFlash::level(doc::ObjectId cue) const {
    for (const Flash& f : flashes_)
        if (f.cue == cue) return f.level;
    return 0.0f;
}

void CueFlash::apply(doc::ObjectId node, doc::ParamMap& params) const {
    for (const Flash& f : flashes_) {
        const double t = f.level * f.level * (3.0 - 2.0 * f.level); // smoothstep
        for (const doc::CueValue& v : f.values) {
            if (v.node != node) continue;
            auto it = params.find(v.param);
            if (it == params.end()) continue;
            if (v.snap || v.value.is_string || it->second.is_string) {
                if (t >= 0.5) it->second = v.value;
                continue;
            }
            for (std::size_t i = 0; i < 4; ++i)
                it->second.v[i] = static_cast<float>(it->second.v[i] + (v.value.v[i] - it->second.v[i]) * t);
        }
    }
}

void CueTriggers::poll(const doc::Document& d, const MidiState* midi, const OscState* osc, std::vector<doc::ObjectId>& fired,
                       std::vector<doc::ObjectId>* released) {
    if (state_.size() != d.cues.size()) state_.resize(d.cues.size());
    for (std::size_t i = 0; i < d.cues.size(); ++i) {
        const doc::Cue& c = d.cues[i];
        bool down = false;
        if (midi && c.midi_note >= 0 && midi->get_note(c.midi_channel, c.midi_note) > 0.0f) down = true;
        if (osc && !c.osc_address.empty() && osc->get(c.osc_address) > 0.5f) down = true;
        std::uint64_t config = 1469598103934665603ULL ^ static_cast<std::uint64_t>(c.midi_note + 2) ^ (static_cast<std::uint64_t>(c.midi_channel) << 8);
        for (unsigned char ch : c.osc_address) config = (config ^ ch) * 1099511628211ULL;
        State& s = state_[i];
        if (s.cue != c.id || s.config != config) { // new, reordered or re-learned: adopt without firing
            s.cue = c.id;
            s.config = config;
            s.down = down;
            continue;
        }
        if (down && !s.down) fired.push_back(c.id);
        if (!down && s.down && released) released->push_back(c.id);
        s.down = down;
    }
}

void BinTriggers::poll(const doc::Document& d, const MidiState* midi, const OscState* osc, std::vector<Fired>& fired) {
    for (State& s : state_) s.seen = false;
    for (const doc::MediaBin& b : d.bins) {
        for (std::size_t i = 0; i < b.slots.size(); ++i) {
            const doc::BinSlot& sl = b.slots[i];
            if (sl.midi_note < 0 && sl.osc_address.empty()) continue;
            bool down = false;
            if (midi && sl.midi_note >= 0 && midi->get_note(sl.midi_channel, sl.midi_note) > 0.0f) down = true;
            if (osc && !sl.osc_address.empty() && osc->get(sl.osc_address) > 0.5f) down = true;
            std::uint64_t config = 1469598103934665603ULL ^ static_cast<std::uint64_t>(sl.midi_note + 2) ^ (static_cast<std::uint64_t>(sl.midi_channel) << 8);
            for (unsigned char ch : sl.osc_address) config = (config ^ ch) * 1099511628211ULL;
            const int slot = static_cast<int>(i);
            auto it = std::find_if(state_.begin(), state_.end(), [&](const State& s) { return s.bin == b.id && s.slot == slot; });
            if (it == state_.end() || it->config != config) { // new or re-learned: adopt without firing
                if (it == state_.end()) it = state_.insert(state_.end(), State{b.id, slot});
                it->config = config;
                it->down = down;
                it->seen = true;
                continue;
            }
            if (down && !it->down) fired.push_back({b.id, slot});
            it->down = down;
            it->seen = true;
        }
    }
    std::erase_if(state_, [](const State& s) { return !s.seen; });
}

void PatternTriggers::poll(const doc::Document& d, const MidiState* midi, std::vector<Fired>& fired) {
    for (State& s : state_) s.seen = false;
    for (const doc::Sequencer& q : d.sequencers) {
        for (std::size_t i = 0; i < q.patterns.size(); ++i) {
            const doc::SeqPattern& p = q.patterns[i];
            if (p.midi_note < 0) continue;
            const bool down = midi && midi->get_note(p.midi_channel, p.midi_note) > 0.0f;
            const std::uint64_t config = static_cast<std::uint64_t>(p.midi_note + 2) | (static_cast<std::uint64_t>(p.midi_channel) << 8);
            const int pattern = static_cast<int>(i);
            auto it = std::find_if(state_.begin(), state_.end(), [&](const State& s) { return s.sequencer == q.id && s.pattern == pattern; });
            if (it == state_.end() || it->config != config) { // new or re-learned: adopt without firing
                if (it == state_.end()) it = state_.insert(state_.end(), State{q.id, pattern});
                it->config = config;
                it->down = down;
                it->seen = true;
                continue;
            }
            if (down && !it->down) fired.push_back({q.id, pattern});
            it->down = down;
            it->seen = true;
        }
    }
    std::erase_if(state_, [](const State& s) { return !s.seen; });
}

} // namespace vjjjj::control
