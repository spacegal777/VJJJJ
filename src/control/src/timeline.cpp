#include "vjjjj/control/timeline.hpp"

#include <algorithm>

namespace vjjjj::control {

float evaluate_track(const doc::Track& track, double t) {
    const auto& k = track.keys;
    if (k.empty()) return 0.0f;
    if (t <= k.front().t) return k.front().v;
    if (t >= k.back().t) return k.back().v;
    auto hi = std::upper_bound(k.begin(), k.end(), t, [](double tt, const doc::Key& key) { return tt < key.t; });
    const doc::Key& b = *hi;
    const doc::Key& a = *(hi - 1);
    const double span = b.t - a.t;
    if (span <= 0.0) return b.v;
    double f = (t - a.t) / span;
    switch (a.interp) {
    case doc::Interp::Step: return a.v;
    case doc::Interp::Linear: break;
    case doc::Interp::Smooth: f = f * f * (3.0 - 2.0 * f); break;
    }
    return static_cast<float>(a.v + (b.v - a.v) * f);
}

bool TimelinePlayback::overrides(doc::ObjectId node, const std::string& param, int component) const {
    if (!timeline) return false;
    const doc::Track* t = timeline->find(node, param, component);
    if (!t || !t->enabled || t->keys.empty()) return false;
    if (recording) {
        for (const doc::ParamTarget& r : *recording) {
            if (r.node == node && r.param == param && r.component == component) return false;
        }
    }
    return true;
}

void apply_timeline(const TimelinePlayback& pb, doc::ObjectId node, doc::ParamMap& params) {
    if (!pb.timeline) return;
    for (const doc::Track& t : pb.timeline->tracks) {
        if (t.node != node || !pb.overrides(node, t.param, t.component)) continue;
        auto it = params.find(t.param);
        if (it == params.end() || it->second.is_string) continue;
        it->second.v[static_cast<std::size_t>(std::clamp(t.component, 0, 3))] = evaluate_track(t, pb.position);
    }
}

} // namespace vjjjj::control
