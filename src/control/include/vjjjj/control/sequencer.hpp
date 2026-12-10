#pragma once

#include "vjjjj/doc/document.hpp"

#include <cstdint>

namespace vjjjj::control {

// Glitch sequencer timing (GLITCH_SEQUENCER.md §4). Pure functions of musical time: the same
// beats, pattern and seed always give the same values (offline render, ADR-032).

// Step start in step units for absolute step index n (odd steps are delayed by `swing`).
[[nodiscard]] double seq_step_start(long long n, float swing);
// Absolute step index playing at `beats`.
[[nodiscard]] long long seq_step_at(const doc::Sequencer& s, double beats);
// Envelope (attack / hold / release in steps) at `t` steps after a hit.
[[nodiscard]] float seq_envelope(const doc::SeqLane& l, double t);
// Whether absolute step n of `lane` fires (cell on and the seeded probability roll passes),
// and for pool lanes which target slot it picks.
[[nodiscard]] bool seq_fires(const doc::Sequencer& s, std::size_t lane, long long n);
[[nodiscard]] int seq_pool_choice(const doc::Sequencer& s, std::size_t lane, long long n);
// Lane value 0..1 at `beats` from the active pattern, for target `slot` (pool lanes: only the
// chosen slot is non-zero; other kinds ignore `slot`). 0 when the sequencer is stopped.
[[nodiscard]] float seq_pattern_value(const doc::Sequencer& s, std::size_t lane, int slot, double beats);

} // namespace vjjjj::control
