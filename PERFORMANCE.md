# Performance

Status: **Proposed targets.** All numbers are targets to be validated by measurement on the
reference machine (i7-13700KF, RTX 4070 Ti 12 GB, 32 GB). They are not promises.

## 1. Primary targets (prototype acceptance, reference machine)

| Metric | Target | How measured |
|---|---|---|
| Output cadence | 1080p60 stable; 4K60 for a "typical" patch (see §3) | PresentMon + internal frame stats |
| Frame-time jitter | 99.9% of present intervals within ±0.5 ms of the vsync interval over a 10-min run | PresentMon CSV analysis script |
| Missed frames during edits | 0 missed frames when adding/removing/connecting nodes and editing shaders, in a 10-min scripted edit run | internal missed-vsync counter |
| Control latency | MIDI/OSC receipt → used in GPU submission ≤ 1 frame | timestamps in trace |
| Audio→visual latency (M6) | ≤ audio buffer + 1 frame (target < 30 ms excluding display) | loopback test |
| Video playback | 2 × 1080p60 HAP + 1 × 4K30 H.264 (hardware) simultaneously without decode misses | decode-miss counter |
| Recording overhead | ≤ 1 ms render-thread cost per frame for 1080p60 NVENC recording | GPU/CPU timers |
| Project load | < 2 s for a project with 200 nodes (excluding media first-decode) | timer |
| Startup to first frame | < 3 s with warm PSO cache | timer |

## 2. Budgets (per 60 Hz frame = 16.67 ms)

| Item | Budget |
|---|---|
| Render thread CPU (frame prep + recording + submit) | ≤ 3 ms |
| Output GPU work | ≤ 11 ms (leaves headroom for previews, recording, OS compositor) |
| Previews / editor viewports | ≤ 2 ms GPU, dropped first under load |
| Audio callback | ≤ 25% of buffer duration |

## 2a. FX budgets (Proposed, 1080p, reference GPU; to be measured in `bench/`)

| Item | Budget |
|---|---|
| Class P effect (single pass) | ≤ 0.15 ms |
| Class M / R effect (multi-pass, raymarched) | ≤ 0.6 ms |
| Class G effect (mesh, ≤ 1M vertices) | ≤ 1.0 ms |
| Class C effect (compute, e.g. pixel sort) | ≤ 1.5 ms |
| A layer FX chain of 6 typical effects | ≤ 1.5 ms |
| Idle effect (bypassed or at identity) | 0 GPU, ≤ 2 µs CPU |
| History ring (class T) memory | ≤ 256 MB total by default (rgba8 half-res: 2 MB per frame) |
| Workspace switch | ≤ 1 ms GUI CPU; no change in `slow_intervals` |
| Flash-guard analysis | ≤ 0.05 ms GPU per output |

New benchmark projects: `fx_chain_6` (6 typical effects on 4 layers) and `fx_library_all` (every
effect once, cycled, to catch outliers); also a sequencer stress test (4 lanes at 1/32, 180 BPM).

## 3. Reference benchmark projects (to be created in `bench/`)

1. `bench_idle` — solid colour to output (baseline overhead)
2. `bench_effects_chain` — 1080p video + 10 full-screen effects + feedback
3. `bench_layers` — 8 layers × (video or generator + 2 effects), blended
4. `bench_4k` — bench_effects_chain at 3840×2160
5. `bench_edit_storm` — scripted: one structural edit every 100 ms, shader recompiles every 2 s
6. `bench_decode` — many simultaneous video sources of mixed codecs
7. (later) `bench_particles`, `bench_3d`

Each benchmark runs headless-capable via a command-line runner and writes a JSON report
(frame-time percentiles: p50, p95, p99, p99.9, max; missed vsyncs; GPU time per pass; memory).

## 4. Tools

- PresentMon (presentation timing — the ground truth for frame pacing)
- PIX for Windows, Nsight Graphics (GPU captures and timing)
- Tracy (optional; CPU/GPU zone profiling, lock contention)
- Internal: GPU timestamp queries per pass, frame stats ring buffer, overlay in the dev GUI

## 5. Rules

- Measure before optimising; every optimisation PR states before/after numbers from a benchmark.
- Performance regressions > 5% in any benchmark percentile need explicit justification.
- The release build (RelWithDebInfo for profiling) is the reference, never Debug.
- Laptop/hybrid GPU, AMD and Intel GPUs: test matrix to be defined (Open O-PERF-1).

## 6. Memory

- VRAM budget: query `IDXGIAdapter3::QueryVideoMemoryInfo`; stay under the OS-provided budget and
  react to budget-change notifications (evict media caches first).
- System RAM: decode caches bounded per source and globally.
