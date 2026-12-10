# VJJJJ Architecture

Status: **Proposed** (Mission 001 blueprint). Open questions are collected at the end.

## 1. Core idea

There is exactly one representation of visual content: the **Document**. The editor UI, the live
performance surface, the timeline, MIDI/OSC mappings and the recorder all read from and write to
the same Document. Nothing is "baked" into a separate performance format.

The render engine never reads the Document directly. Instead the Document is **compiled** into an
immutable **Runtime Snapshot** that the render thread executes. Edits produce a new snapshot; the
render thread swaps snapshots only at frame boundaries and only when everything the new snapshot
needs is ready. This is the single mechanism that makes "edit while performing" safe.

```
 UI shell (dev GUI now, user-designed later)
      |  commands (intent)          ^ state notifications (read-only views)
      v                             |
 +------------------- Control thread ------------------------+
 | Document (authoritative)  Undo/Redo  Validation           |
 | Compiler: Document -> Runtime Snapshot (+ resource reqs)  |
 +-----------------------------------------------------------+
      | snapshot handoff (atomic, frame boundary)
      | parameter fast path (lock-free value table)
      v
 +------------------- Render thread -------------------------+
 | Frame prep: time, modulation eval, param resolve          |
 | Render graph execute (D3D12) -> output targets            |
 | Present / Spout / NDI / Recorder tap                      |
 +-----------------------------------------------------------+
      ^ decoded frames        ^ compiled PSOs     ^ analysis snapshots
 Media decode workers   Shader compile workers   Audio thread(s)
```

## 2. Layering

Dependencies point downward only. Lower layers never include headers from higher layers.

| Layer | Contents | May depend on |
|---|---|---|
| L0 `core` | IDs, logging, assertions, containers, lock-free queues, clocks, math, job system | std only |
| L1 `rhi` | Thin D3D12 wrapper: device, queues, heaps, descriptors, textures, PSO cache, fences | core |
| L1 `doc` | Document model, commands, undo, serialization, migration | core |
| L2 `engine` modules | graph runtime, media, audio, modulation, recorder, 2D, 3D, generative, effects | core, rhi, doc (read-only types) |
| L3 `app` | Session: wires modules, owns threads, compiles Document -> Snapshot | all engine modules |
| L4 `shell` | Dev GUI, later the real UI; talks to `app` through an API only | app API |

Key boundary: **the shell never touches engine objects.** It issues commands (`AddNode`,
`SetParam`, `Connect`, ...) and subscribes to read-only views. This keeps the engine independent of
Qt or any other UI toolkit and lets the user replace the UI completely later.

## 3. Unified data model

All persistent objects live in the Document and have a stable 64-bit `ObjectId` (random, generated
at creation, never reused). References are by ID, never by pointer or index.

```
Project
 ├─ Assets            (media files, shader sources, fonts, meshes; path + metadata + content hash)
 ├─ Graphs            (node graphs; the only way visuals are described)
 │    ├─ Nodes        (type id + version, parameters, ports)
 │    ├─ Links        (output port -> input port, typed: texture | signal | geometry | ...)
 │    └─ Exposed params (graph-level parameters, so a graph can act as a reusable component)
 ├─ Parameters        (owned by nodes/graphs/objects; see MODULATION_SYSTEM.md)
 ├─ Modulators        (LFO, envelope, audio band, random, MIDI CC, OSC address, ...)
 ├─ Mappings          (modulator -> parameter, with range/curve/blend mode)
 ├─ Timelines         (tracks of keyframes and events targeting parameters and triggers)
 ├─ Scenes            (3D scene hierarchies; rendered by a SceneRender node inside a graph)
 └─ Performance       (decks/layers/clips/cues: *references* to graphs plus launch/blend state)
```

Unification rules:

1. **A clip is a graph reference, not a file.** A "video clip" is a tiny graph (`VideoFile ->
   Output`). A generative clip is a larger graph. They are the same kind of thing.
2. **A layer is a node in the master composition graph.** The performance view is a specialised
   editor on top of the master graph, not a separate mixer engine.
3. **3D scenes and 2D compositions are content referenced from graph nodes**, so a 3D scene can be
   fed into any effect chain, and any texture can be used as a material input.
4. **Every editable value is a Parameter** with one type system, one modulation path and one
   serialization path. MIDI learn, timeline animation and audio reactivity all work on every
   parameter without per-feature code.
5. **Performance state is document state.** Which clip is active on which layer, crossfader
   positions, and so on are parameters/fields in the Document, so they are undoable, recordable
   into a timeline, and saved with the project. Purely transient UI state (scroll position, panel
   layout) is stored separately in a workspace file.

## 4. Edit propagation (how changes reach the running output)

Edits are classified by cost. Each class has its own path, so cheap edits are never delayed by
expensive ones.

| Class | Examples | Path | Latency target |
|---|---|---|---|
| A. Value | slider move, MIDI CC, OSC float | Write to lock-free parameter value table; render thread reads at frame prep | next frame |
| B. Structural | add/remove node, connect/disconnect, reorder layer | Recompile snapshot on control thread (incremental), swap at frame boundary | 1-3 frames |
| C. Resource | new shader code, load video, change render target size, new mesh | Async job (compile/decode/upload); snapshot swap waits for readiness; old content keeps rendering | as long as needed, never blocks output |

Rules:

- The render thread **never waits** on compilation, file IO, decoding or the control thread.
- A snapshot whose resources are not ready is held back; the previous snapshot keeps running.
  Optionally a node whose resource is pending can render a defined fallback (pass-through or
  last good output) so that unrelated edits are not held back by one slow shader.
- Failed compiles (shader syntax error, missing file) do not replace the running version. The error
  is reported to the UI and attached to the node.
- Snapshots are reference counted; GPU resources from retired snapshots are released only after
  the GPU fence for the last frame that used them has passed.

## 5. Threads (summary; details in REALTIME_ENGINE.md)

| Thread | Owns | Must never |
|---|---|---|
| UI | widgets/windows, input | touch GPU resources or Document internals directly |
| Control | Document, undo, compiler, mapping of MIDI/OSC to commands | block on GPU |
| Render | Runtime Snapshot, D3D12 command recording, present | allocate on the hot path, wait on IO/compile |
| Audio callback | device buffers | lock, allocate, log, call OS APIs other than the audio API |
| Audio analysis | FFT, beat detection | block the callback |
| Decode workers (N) | demux/decode, upload staging | hold locks shared with render thread |
| Compile workers (N) | DXC compile, PSO creation | touch the live snapshot |
| Encode | recorder encoding/muxing | stall the render thread (it drops frames instead and reports it) |
| IO | file load/save, thumbnails | — |

## 6. Time

The engine distinguishes:

- **Wall clock**: QueryPerformanceCounter; used for scheduling and A/V sync.
- **Engine time**: the time value that graphs and timelines see. In live mode it follows the wall
  clock (optionally tempo-synced). In offline render it advances by exactly 1/fps per frame and
  every producer (video decode, audio analysis, particles) must honour it deterministically.
- **Musical time**: beats/bars derived from BPM (detected, tapped, or external MIDI clock/Ableton
  Link later).

Nodes must never read the wall clock directly. This is what makes offline rendering reproduce a
live set.

## 7. Prototype implementation notes (2026-11-19)

Implemented as described above, with these measured deviations (KNOWN_LIMITATIONS.md):
- Snapshot planning and render-target allocation run on the render thread (targets are pooled).
- Mappings address parameters by `(node, key)` (ADR-019).
- Source modules: `core`, `rhi`, `realtime`, `doc`, `graph`, `media`, `control`, `engine`, `app`,
  `shell/dev`. Layering follows §2; `engine` uses `media` and `control` privately, `app` wires them.

## 7a. UX & Visual FX supplement (2026-11-23, Proposed)

The supplement adds:
- dockable workspaces (UI_ARCHITECTURE.md, WORKSPACE_SYSTEM.md)
- a large FX library with a browser (FX_LIBRARY.md)
- FX processing stages (FX_PROCESSING_PIPELINE.md)
- a glitch sequencer (GLITCH_SEQUENCER.md)

All of these keep the core idea of §1:
- Effects are graph nodes.
- FX chains are computed paths in the one graph.
- The sequencer is a modulation source.
- Workspaces change only the GUI.

This also settles O-ARCH-3 in the direction proposed there: a single graph, with layer stacks
(Layer Mix) and FX chains shown as stack views.

## 8. Open questions

- **O-ARCH-1** Should snapshot compilation be incremental from day one, or full recompile until
  graph sizes make it necessary? (Proposed: full recompile in prototype, measure, then optimise.)
- **O-ARCH-2** Exact granularity of "partial readiness": per node fallback vs whole-snapshot hold.
- **O-ARCH-3** (leaning: single graph, see §7a) Whether the master composition is a single graph or a fixed layer stack with graphs
  inside each layer. (Proposed: single graph with a layer-stack node, editable as a stack in the UI.)
- **O-ARCH-4** Multi-output (several projectors/windows with different content) — confirmed as a
  requirement? It affects the Output node model.
- **O-ARCH-5** Collaboration / multi-user editing is assumed out of scope.
