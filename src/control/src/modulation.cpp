#include "vjjjj/control/modulation.hpp"

#include "vjjjj/control/audio.hpp"
#include "vjjjj/control/keys.hpp"
#include "vjjjj/control/midi.hpp"
#include "vjjjj/control/osc.hpp"
#include "vjjjj/control/sequencer.hpp"
#include "vjjjj/control/timeline.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace vjjjj::control {
namespace {

float param(const doc::ParamMap& p, const char* key, float def) {
    auto it = p.find(key);
    return it == p.end() || it->second.is_string ? def : it->second.v[0];
}

float hash01(std::uint64_t x) {
    x ^= x >> 33;
    x *= 0xff51afd7ed558ccdULL;
    x ^= x >> 33;
    x *= 0xc4ceb9fe1a85ec53ULL;
    x ^= x >> 33;
    return static_cast<float>(x >> 40) / static_cast<float>(1ULL << 24);
}

} // namespace

float lfo_value(int shape, double cycles, std::uint64_t seed) {
    const double ph = cycles - std::floor(cycles);
    switch (shape) {
    case 0: return static_cast<float>(0.5 - 0.5 * std::cos(ph * 2.0 * std::numbers::pi));
    case 1: return static_cast<float>(ph < 0.5 ? ph * 2.0 : 2.0 - ph * 2.0);
    case 2: return static_cast<float>(ph);
    case 3: return ph < 0.5 ? 1.0f : 0.0f;
    default: return hash01(seed ^ static_cast<std::uint64_t>(std::floor(cycles)));
    }
}

float map_curve(int curve, float x) {
    x = std::clamp(x, 0.0f, 1.0f);
    switch (curve) {
    case 1: return x * x * x; // exponential-like: slow start
    case 2: {                 // logarithmic-like: fast start
        const float y = 1.0f - x;
        return 1.0f - y * y * y;
    }
    case 3: return x * x * x * (x * (x * 6.0f - 15.0f) + 10.0f); // S-curve (smootherstep)
    default: return x;
    }
}

float map_quantise(int steps, float x) {
    if (steps <= 1) return x;
    const float n = static_cast<float>(steps - 1);
    return std::round(std::clamp(x, 0.0f, 1.0f) * n) / n;
}

float audio_band_edge(int k) {
    return 30.0f * std::pow(16000.0f / 30.0f, static_cast<float>(std::clamp(k, 0, 8)) / 8.0f);
}

void Modulation::evaluate(const doc::Document& d, const ModClock& clock, const ModSources& src) {
    values_.clear();
    lane_values_.clear();
    const float key_dt = static_cast<float>(std::max(clock.time - last_time_, 0.0));
    // Glitch sequencer lanes: live hits (MIDI note / audio onset rising edges), then lane values.
    for (const doc::Sequencer& s : d.sequencers) {
        for (std::size_t i = 0; i < s.lanes.size(); ++i) {
            const doc::SeqLane& l = s.lanes[i];
            float live = 0.0f;
            if (l.input != 0) {
                bool down = false;
                if (l.input == 1 && src.midi && l.midi_note >= 0) down = src.midi->get_note(l.midi_channel, l.midi_note) > 0.0f;
                if (l.input == 2 && src.audio) down = src.audio->beat > 0.5f;
                if (l.input == 3 && src.keys) down = src.keys->held(l.key);
                LiveLane& st = live_[l.id];
                if (down && !st.down) st.hit = clock.beats;
                st.down = down;
                live = seq_envelope(l, (clock.beats - st.hit) * s.division);
            }
            lane_values_[l.id] = std::max(live, seq_pattern_value(s, i, 0, clock.beats));
        }
    }
    for (const doc::Modulator& m : d.modulators) {
        float v = 0.0f;
        const auto& p = m.params;
        if (m.type == "lfo") {
            const bool sync = param(p, "sync", 0) > 0.5f;
            const float rate = param(p, "rate", 0.5f);
            const double cycles = sync ? clock.beats / std::max(rate, 1e-3f) : clock.time * rate;
            v = lfo_value(static_cast<int>(param(p, "shape", 0)), cycles + param(p, "phase", 0), m.id.value);
        } else if (m.type == "random") {
            const double t = clock.time * std::max(param(p, "rate", 1.0f), 1e-3f);
            const auto i = static_cast<std::uint64_t>(std::floor(t));
            const float a = hash01(m.id.value ^ i);
            if (param(p, "smooth", 1) > 0.5f) {
                const float b = hash01(m.id.value ^ (i + 1));
                const float f = static_cast<float>(t - std::floor(t));
                v = a + (b - a) * (f * f * (3.0f - 2.0f * f));
            } else {
                v = a;
            }
        } else if (m.type == "midi_cc" && src.midi) {
            const int ch = static_cast<int>(param(p, "channel", 0));
            const int num = static_cast<int>(param(p, "number", 1));
            v = param(p, "kind", 0) > 0.5f ? src.midi->get_note(ch, num) : src.midi->get_cc(ch, num);
        } else if (m.type == "osc" && src.osc) {
            auto it = p.find("address");
            if (it != p.end() && it->second.is_string) v = src.osc->get(it->second.s);
        } else if (m.type == "seq") {
            auto sit = p.find("sequencer");
            auto lit = p.find("lane");
            if (sit != p.end() && lit != p.end() && sit->second.is_string && lit->second.is_string) {
                const auto sid = doc::ObjectId::from_hex(sit->second.s);
                const auto lid = doc::ObjectId::from_hex(lit->second.s);
                const doc::Sequencer* s = sid ? d.find_sequencer(*sid) : nullptr;
                if (s && lid) {
                    for (std::size_t i = 0; i < s->lanes.size(); ++i) {
                        if (s->lanes[i].id != *lid) continue;
                        const int slot = static_cast<int>(param(p, "slot", 0));
                        float live = 0.0f;
                        if (auto lv = live_.find(*lid); lv != live_.end() && s->lanes[i].kind != 1)
                            live = seq_envelope(s->lanes[i], (clock.beats - lv->second.hit) * s->division);
                        v = std::max(live, seq_pattern_value(*s, i, slot, clock.beats));
                        break;
                    }
                }
            }
        } else if (m.type == "audio" && src.audio) {
            const int band = static_cast<int>(param(p, "band", 0));
            switch (band) {
            case 0: v = src.audio->low; break;
            case 1: v = src.audio->mid; break;
            case 2: v = src.audio->high; break;
            case 3: v = src.audio->level; break;
            case 4: v = src.audio->beat; break;
            default: v = src.audio->bands[static_cast<std::size_t>(std::clamp(band - 5, 0, 7))]; break;
            }
        } else if (m.type == "macro") {
            v = param(p, "value", 0.0f);
        } else if (m.type == "key") {
            bool down = false;
            if (auto it = p.find("key"); it != p.end() && it->second.is_string && src.keys) down = src.keys->held(it->second.s);
            KeyMod& k = keys_[m.id];
            const int mode = static_cast<int>(param(p, "mode", 0));
            const bool rise = down && !k.down;
            k.down = down;
            if (rise && mode == 1) k.on = !k.on;
            if (rise && mode == 2) k.shot = true;
            const bool up = mode == 1 ? k.on : mode == 2 ? k.shot : down;
            const float attack = param(p, "attack", 0.0f);
            const float release = param(p, "release", 0.0f);
            if (up) k.level = attack > 0.0f ? std::min(1.0f, k.level + key_dt / attack) : 1.0f;
            else k.level = release > 0.0f ? std::max(0.0f, k.level - key_dt / release) : 0.0f;
            if (k.shot && k.level >= 1.0f) k.shot = false;
            v = k.level;
        } else if (m.type == "pointer") {
            PointerMod& pm = pointers_[m.id];
            const PointerState ps = src.pointer ? *src.pointer : PointerState{};
            if (src.pointer) {
                // speed: distance per second of engine time, eased so a single jittery frame does not spike
                float inst = 0.0f;
                if (pm.seen && ps.inside && key_dt > 0.0f) inst = std::hypot(ps.x - pm.x, ps.y - pm.y) / key_dt;
                pm.speed += (inst - pm.speed) * std::min(1.0f, key_dt * 12.0f);
                if (ps.inside) {
                    pm.x = ps.x;
                    pm.y = ps.y;
                    pm.seen = true;
                }
            }
            switch (static_cast<int>(param(p, "output", 0))) {
            case 0: v = pm.x; break;
            case 1: v = pm.y; break;
            case 2: v = ps.down && ps.inside ? 1.0f : 0.0f; break;
            default: v = pm.speed; break;
            }
        }
        values_[m.id] = std::clamp(v, 0.0f, 1.0f);
    }

    // Mapping shaping. Smoothing runs on engine time, so offline renders stay deterministic; a jump
    // in time (seek, reset, first frame) snaps the filter to its input.
    const double dt = clock.time - last_time_;
    last_time_ = clock.time;
    const bool snap = dt <= 0.0 || dt > 1.0;
    map_values_.clear();
    for (const doc::Mapping& m : d.mappings) {
        auto vit = values_.find(m.source);
        if (vit == values_.end()) continue;
        float x = vit->second;
        if (m.smooth > 0.0f) {
            auto [it, fresh] = smoothed_.try_emplace(m.id, x);
            if (!fresh && !snap) x = it->second + (x - it->second) * static_cast<float>(1.0 - std::exp(-dt / m.smooth));
            it->second = x;
        } else {
            smoothed_.erase(m.id);
        }
        map_values_[m.id] = map_quantise(m.steps, map_curve(m.curve, x));
    }
    if (smoothed_.size() > d.mappings.size()) { // drop the state of removed mappings
        std::erase_if(smoothed_, [&](const auto& kv) {
            return std::none_of(d.mappings.begin(), d.mappings.end(), [&](const doc::Mapping& m) { return m.id == kv.first; });
        });
    }
}

float Modulation::mapping_value(doc::ObjectId mapping) const {
    auto it = map_values_.find(mapping);
    return it == map_values_.end() ? 0.0f : it->second;
}

float Modulation::lane_value(doc::ObjectId lane) const {
    auto it = lane_values_.find(lane);
    return it == lane_values_.end() ? 0.0f : it->second;
}

float Modulation::value(doc::ObjectId modulator) const {
    auto it = values_.find(modulator);
    return it == values_.end() ? 0.0f : it->second;
}

void Modulation::apply(const doc::Document& d, doc::ObjectId node, doc::ParamMap& params, const TimelinePlayback* timeline) const {
    for (const doc::Mapping& m : d.mappings) {
        if (m.node != node) continue;
        if (timeline && timeline->overrides(node, m.param, m.component)) continue;
        auto vit = map_values_.find(m.id);
        auto pit = params.find(m.param);
        if (vit == map_values_.end() || pit == params.end() || pit->second.is_string) continue;
        const float target = m.min + (m.max - m.min) * vit->second;
        float& c = pit->second.v[static_cast<std::size_t>(std::clamp(m.component, 0, 3))];
        switch (m.mode) {
        case doc::MapMode::Replace: c = target; break;
        case doc::MapMode::Add: c += target; break;
        case doc::MapMode::Multiply: c *= target; break;
        }
    }
}

} // namespace vjjjj::control
