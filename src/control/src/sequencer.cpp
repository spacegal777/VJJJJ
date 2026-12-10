#include "vjjjj/control/sequencer.hpp"

#include <algorithm>
#include <cmath>

namespace vjjjj::control {

namespace {
std::uint64_t mix64(std::uint64_t x) {
    x ^= x >> 33;
    x *= 0xff51afd7ed558ccdULL;
    x ^= x >> 33;
    x *= 0xc4ceb9fe1a85ec53ULL;
    x ^= x >> 33;
    return x;
}
float hash01(std::uint64_t a, std::uint64_t b, std::uint64_t c) {
    return static_cast<float>(mix64(a * 0x9E3779B97F4A7C15ULL ^ mix64(b + 0x632BE59BD9B4E019ULL) ^ mix64(c * 0x94D049BB133111EBULL)) >> 40) /
           static_cast<float>(1ULL << 24);
}
long long floor_div(long long a, long long b) { return a >= 0 ? a / b : -((-a + b - 1) / b); }
} // namespace

double seq_step_start(long long n, float swing) { return static_cast<double>(n) + ((n & 1) ? swing : 0.0); }

long long seq_step_at(const doc::Sequencer& s, double beats) {
    const double total = beats * s.division;
    const long long pair = static_cast<long long>(std::floor(total / 2.0));
    const double u = total - 2.0 * static_cast<double>(pair);
    return pair * 2 + (u < 1.0 + s.swing ? 0 : 1);
}

float seq_envelope(const doc::SeqLane& l, double t) {
    if (t < 0.0) return 0.0f;
    float a = l.attack, h = l.hold, r = l.release;
    if (l.kind == 2) { // trigger: a short pulse
        a = 0.0f;
        h = 0.25f;
        r = 0.0f;
    }
    if (t < a) return static_cast<float>(t / a);
    if (t < a + h) return 1.0f;
    if (r <= 0.0f) return 0.0f;
    return static_cast<float>(std::max(0.0, 1.0 - (t - a - h) / r));
}

bool seq_fires(const doc::Sequencer& s, std::size_t lane, long long n) {
    if (s.patterns.empty() || s.steps <= 0) return false;
    const doc::SeqPattern& p = s.patterns[static_cast<std::size_t>(std::clamp(s.active, 0, static_cast<int>(s.patterns.size()) - 1))];
    if (lane >= p.cells.size()) return false;
    const long long step = n - floor_div(n, s.steps) * s.steps;
    if (step >= static_cast<long long>(p.cells[lane].size())) return false;
    const doc::SeqCell& c = p.cells[lane][static_cast<std::size_t>(step)];
    if (!c.on) return false;
    if (c.probability >= 1.0f) return true;
    return hash01(s.seed, lane + 1, static_cast<std::uint64_t>(n)) < c.probability;
}

int seq_pool_choice(const doc::Sequencer& s, std::size_t lane, long long n) {
    const int pool = lane < s.lanes.size() ? std::max(1, s.lanes[lane].pool) : 1;
    return std::min(pool - 1, static_cast<int>(hash01(s.seed + 7919u, lane + 101, static_cast<std::uint64_t>(n)) * static_cast<float>(pool)));
}

float seq_pattern_value(const doc::Sequencer& s, std::size_t lane, int slot, double beats) {
    if (!s.playing || lane >= s.lanes.size() || s.patterns.empty()) return 0.0f;
    const doc::SeqLane& l = s.lanes[lane];
    const doc::SeqPattern& p = s.patterns[static_cast<std::size_t>(std::clamp(s.active, 0, static_cast<int>(s.patterns.size()) - 1))];
    const double total = beats * s.division;
    const long long now = seq_step_at(s, beats);
    // the current step and the tails of up to 7 earlier ones (long releases)
    float v = 0.0f;
    for (long long k = 0; k < 8; ++k) {
        const long long n = now - k;
        if (!seq_fires(s, lane, n)) continue;
        if (l.kind == 1 && seq_pool_choice(s, lane, n) != slot) continue;
        const long long step = n - floor_div(n, s.steps) * s.steps;
        const doc::SeqCell& c = p.cells[lane][static_cast<std::size_t>(step)];
        const double start = seq_step_start(n, s.swing);
        const double len = seq_step_start(n + 1, s.swing) - start;
        const double since = total - start;
        const int r = std::clamp(c.ratchet, 1, 4);
        const double sub = len / r;
        const double j = std::min(static_cast<double>(r - 1), std::floor(since / sub));
        v = std::max(v, seq_envelope(l, since - j * sub) * c.velocity);
    }
    return std::clamp(v, 0.0f, 1.0f);
}

} // namespace vjjjj::control
