# Realtime Engine

Status: **Proposed**.

## 1. Goals

1. Output frames at a steady cadence locked to the display (or to a configured output rate).
2. Never stall output because of editing, loading, compiling, decoding or encoding.
3. Degrade gracefully under GPU overload instead of stuttering unpredictably.
4. Make timing observable: every frame's CPU and GPU cost is measured.

## 2. Frame loop (render thread)

```
loop:
  wait on swapchain frame-latency waitable object (DXGI, max latency 1-2)
  t = frame clock sample (QPC)            -> engine time (live) / fixed step (offline)
  1. adopt pending snapshot if ready       (atomic exchange; old one goes to retire list)
  2. drain control->render queue           (bounded SPSC; small messages only)
  3. read input snapshots                  (audio analysis, MIDI/OSC values, decoded frames)
  4. evaluate modulation -> resolved parameter block (per frame, CPU, no allocation)
  5. record command lists for the render plan (optionally in parallel per branch)
  6. submit; signal frame fence
  7. present (+ Spout/NDI/recorder taps, async copies)
  8. retire: release resources whose last-use fence has completed
  9. publish frame stats (lock-free ring to UI)
```

- **Frames in flight:** 2 (configurable 1–3). Per-frame allocators, upload rings and descriptor
  ranges are triple-buffered by frame index; no locking between CPU and GPU frames.
- **No heap allocation on the render path** after warm-up. Per-frame scratch uses linear arena
  allocators reset each frame. Violations are caught by a debug allocation hook.
- **Presentation**: flip-model swapchain, waitable object, tearing support for variable refresh.
  Output to projectors typically uses borderless fullscreen windows on the target monitor.

## 3. Thread model

| Thread | Priority | Communication |
|---|---|---|
| UI | normal | sends commands to control (MPSC queue), reads published views |
| Control | above normal | owns Document; sends snapshots + value updates to render |
| Render | high (MMCSS "Games"/"Playback") | consumes snapshots; publishes stats |
| Audio callback | MMCSS "Pro Audio" | writes samples into SPSC ring; nothing else |
| Audio analysis | above normal | reads ring, writes analysis snapshot (triple buffer) |
| Decode workers | normal / below | produce frames into per-source bounded queues |
| Compile workers | below normal | DXC + PSO creation, results to control |
| Encode | above normal | consumes frames from recorder queue |
| IO | below normal | file reads/writes |

Communication primitives (in `core`, all unit-tested and stress-tested):

- SPSC ring buffers (audio, decode-to-render, render-to-encoder)
- MPSC command queue (UI/MIDI/OSC to control)
- Triple buffer ("latest value wins") for analysis results and parameter value blocks
- Atomic shared-pointer swap for snapshots (or an epoch-based handoff)

Job system: a small work-stealing pool for parallel CPU work (command list recording, particle
emission on CPU, graph compilation). Kept simple; no dependency on a third-party scheduler initially.

## 4. GPU resource management

- **Ownership:** resources belong to snapshots (persistent: shaders, PSOs, meshes, media
  textures) or to the frame (transient render targets).
- **Transient textures:** allocated from a pool keyed by (size, format, usage); the graph compiler
  computes lifetimes and aliases memory between non-overlapping transient targets.
- **Persistent node state** (feedback buffers, particle buffers) is owned by the node *instance*
  and survives snapshot swaps when the node's identity and resource description are unchanged.
  This is essential: feedback trails must not reset because the user added an unrelated node.
- **Deferred release:** every resource tracks the last fence value it was used in; release
  happens on the render thread when that fence completes.
- **Uploads:** dedicated copy queue for large uploads (video frames, textures) with fences;
  small per-frame constants through a ring-buffer upload heap.
- **Descriptors:** bindless (SM 6.6 `ResourceDescriptorHeap`) as the default model: a large
  shader-visible heap with stable indices for persistent resources and a per-frame range for
  transient ones. Simplifies shader-node authoring and parameter binding.

## 5. Shader compilation and PSOs

- Compile on worker threads; PSO creation also off-thread (D3D12 allows free-threaded creation).
- PSO cache keyed by (shader bytecode hashes, root signature, render target formats, blend state).
  Disk cache to avoid recompiling on startup.
- Because most effects are full-screen passes with a few target formats, the PSO permutation count
  stays small; standardise output formats (proposed internal format: `R16G16B16A16_FLOAT`, linear,
  premultiplied alpha) to keep it so.
- A node whose new shader is still compiling keeps its old PSO; failed compiles keep the old one.

## 6. Overload handling

Measure GPU time per pass using timestamp queries (results read 2 frames later).

Strategy ladder, applied automatically and reported in the UI:

1. **Warn** when GPU time > 85% of frame budget for N frames.
2. **Dynamic internal resolution**: nodes marked "scalable" (most generators/effects) render at a
   reduced scale (e.g. 0.75, 0.5) and are upscaled at composite. Output resolution stays constant.
3. **Skip optional work**: nodes flagged as optional (e.g. preview thumbnails, editor viewports,
   non-output previews) are throttled first — previews should *never* cost the live output.
4. **Hold last frame** of an individual expensive branch at reduced rate (e.g. 30 Hz update of a
   heavy generator while output stays at 60 Hz).

Missed vsync is logged with frame number and the slowest passes. The output never shows a
partially rendered frame; at worst a frame is repeated.

Editor previews and node thumbnails are rendered **after** the output passes in the same frame,
with a separate budget, so that they are the first thing dropped.

## 6a. FX additions (Proposed, FX_PROCESSING_PIPELINE.md)

- **Identity skipping:** after parameter resolution, an effect at its identity values passes its
  input through, so idle effects cost no GPU time. Step 2 of the ladder in §6 applies first to
  `scalable` effects.
- **History rings** (class T): per-node rings of past input frames, rgba8 half-res by default,
  counted in the memory budget.
- **Flash guard:** at the end of each output pass, a 1×1 reduction of mean luminance is read back
  2 frames later with no wait. Limit mode adds one pointwise pass on that output only.
- **Workspace changes** only alter GUI draw data. They are applied at the start of a GUI frame and
  never touch snapshots, decks or outputs.

## 7. Media in the frame loop

- Decoders run ahead to keep a target queue depth (e.g. 3–8 frames) per active source.
- The render thread picks the frame whose PTS is closest to the source's playback time; it never
  waits. If none is ready it re-uses the last frame and counts a "decode miss".
- Hardware-decoded surfaces are shared with the render device (D3D12VA on the same device, or
  D3D11 shared handles) to avoid CPU copies.
- HAP: CPU does Snappy decompression only; data uploaded as BC1/BC3/BC7 textures.

## 8. Offline rendering

Same engine, different clock: engine time advances by exactly 1/fps; decoders run in *blocking,
exact-frame* mode; audio analysis is computed from the audio file instead of a live device; the
present step is replaced by the encoder. Result must be deterministic for a given project and seed
(see TESTING.md, golden-image tests).

## 9. Open questions

- O-RT-1 1 vs 2 frames in flight default (latency vs. throughput). Proposed default 2, measure.
- O-RT-2 Multi-GPU or multi-adapter output: out of scope for now?
- O-RT-3 Genlock/external sync (e.g. to a LED processor or another machine): requirement level?
- O-RT-4 Output color pipeline: SDR sRGB only at first; HDR output later?
