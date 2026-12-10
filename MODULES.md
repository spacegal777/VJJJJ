# VJJJJ Modules

Status: **Proposed**. Each module is a separate CMake static library with its own tests.
"Prototype" marks what is needed for the first prototype (see ROADMAP.md); everything else is later.

Dependency summary (arrow = "depends on"):

```
core <- rhi <- {graph, media, effects, gen2d, scene3d, generative, recorder}
core <- doc <- app
core <- audio <- modulation <- app
graph -> effects, media, gen2d, scene3d, generative (node types are registered by modules)
app -> everything ; shell -> app API only
```

---

## 01 Realtime Engine (`engine/realtime`, plus `core`, `rhi`)  — Prototype

Responsibility: frame loop, frame pacing, snapshot swapping, job system, GPU device and resource
lifetime, deferred deletion, performance counters (CPU and GPU timestamps).
Boundary: knows nothing about specific node types. Executes whatever compiled graph it is given.
Details: [REALTIME_ENGINE.md](REALTIME_ENGINE.md).

## 02 Visual Graph Engine (`engine/graph`)  — Prototype

Responsibility: node type registry, graph document types, validation, compilation of graphs into
an executable render plan (topological order, resource allocation, transient texture aliasing),
error reporting per node.
Boundary: node *implementations* live in other modules and register through a node-type interface.
Details: [VISUAL_GRAPH.md](VISUAL_GRAPH.md).

## 03 2D Creation Engine (`engine/gen2d`)  — partial in Prototype

Prototype: shader-based generators (solid, gradient, shapes via SDF, noise) and a 2D transform node.
Later: text (FreeType + HarfBuzz, GPU glyph atlas or SDF text), vector paths (GPU tessellation or
SDF), masks, image nodes, motion-graphics helpers (stagger, repeat, path animation).
Open: vector rendering approach (tessellation vs. compute-based path rendering).

## 04 3D Creation Engine (`engine/scene3d`)  — Later (M7+)

Scene hierarchy, meshes, cameras, lights, PBR materials, instancing, a forward+ or clustered renderer
producing textures for the graph. Mesh import (glTF 2.0 first, via cgltf or fastgltf).
Boundary: a 3D scene is Document data; a `SceneRender` graph node renders it to a texture. The 3D
engine does not own the output or compositing.
Risk: easily the largest module. Must stay scoped to "real-time motion design 3D", not a game engine.

## 05 Shader & Effects Engine (`engine/effects`)  — Prototype

Shader source management, DXC compilation on worker threads, PSO cache (memory + disk), hot reload,
shader parameter reflection (to auto-create Parameters), a standard effect library (color
correction, blur, distortion, feedback, glitch, keying, blend modes).
Prototype: shader file node with hot reload, blend/composite node, blur, color correct, feedback.
Details of the shader language decision: TECHNICAL_DECISIONS.md (ADR-004).

## 06 Generative Engine (`engine/generative`)  — Later (M8+)

GPU particle systems (compute), procedural geometry, noise library (shared HLSL include), fractals,
instancing, simple physics (forces, collisions with SDFs). Must be deterministic under offline
render time stepping (seeded RNG, fixed timestep).

## 07 Live Performance Engine (`engine/performance` + `app`)  — minimal in Prototype

Decks / layers / clips / cues as Document structures referencing graphs; launch, stop, crossfade,
transition graphs, quantised launching (to beat). This module is mostly *document logic and
commands*; rendering is just the master composition graph.
Prototype: a fixed master graph with 2 layers and a crossfade parameter is enough.

## 08 Audio & Modulation Engine (`engine/audio`, `engine/modulation`)  — Prototype (MIDI + LFO); audio analysis M6

Audio: device input (WASAPI shared/exclusive first), lock-free capture ring buffer, FFT, bands,
onset/beat detection, BPM estimation, envelope followers.
Modulation: modulator types, mapping evaluation, MIDI input, OSC input, learn mode.
Details: [MODULATION_SYSTEM.md](MODULATION_SYSTEM.md).

## 09 Timeline & Sequencer (`engine/timeline`)  — Later (M9)

Keyframe tracks on parameters, curves (bezier/TCB), event tracks (clip launch, cue), loops, sync to
engine/musical time. A timeline is a *modulation source* in the parameter system — it does not
own playback of the whole application.

## 10 Media Engine (`engine/media`)  — Prototype

FFmpeg demux/decode, hardware decode (D3D12VA / D3D11VA), HAP/DXV GPU-compressed formats, image
loading (WIC first, stb_image as fallback), camera capture (Media Foundation), decode-ahead caches,
asset metadata and thumbnails.
Prototype: one video file node with CPU decode + upload, then hardware decode.

## 11 Recording & Export (`engine/recorder`)  — Prototype

Live output recording (GPU readback-free path to NVENC where possible), audio capture muxing,
A/V sync via shared clock, offline render (deterministic stepping), image sequence export, render queue.
Prototype: record the main output to H.264/HEVC (NVENC) MP4/MKV, video only, then with audio.

## 12 Project & Plugin Engine (`doc`, `engine/plugin`)  — Prototype (save/load only)

Project serialization, migrations, presets (subgraphs/parameter sets), plugin discovery and loading.
Details: [PROJECT_FORMAT.md](PROJECT_FORMAT.md), [PLUGIN_SYSTEM.md](PLUGIN_SYSTEM.md).

---

## Cross-cutting

- **Spout2 / NDI / external I/O** live in `engine/io`, added after the prototype (M6). They appear
  in the graph as source nodes and as output sinks.
- **Shell** (`shell/dev`): development GUI only. It must be replaceable without engine changes.

## UX & Visual FX supplement (2026-11-23, Proposed)

- **05 Shader & Effects Engine** grows into the FX library:
  - effect metadata
  - `shaders/lib` includes
  - identity skipping, history rings and the compute2d pipeline
  - a disk shader cache

  See FX_LIBRARY.md and FX_PROCESSING_PIPELINE.md.
- **07 Live Performance Engine** gains the glitch sequencer: a `control` model plus `seq`
  modulators (GLITCH_SEQUENCER.md).
- **08 Audio & Modulation** gains mapping curves, smoothing and quantisation, 8 FFT bands, onset
  detection and the macro modulator.
- **Shell (L4)** is split into panels plus a theme module, with docking workspaces
  (UI_ARCHITECTURE.md, WORKSPACE_SYSTEM.md).
- **Flash guard:** output analysis lives in `engine` (a GPU reduction plus delayed readback); the
  indicator and settings live in `shell` (FX_LIBRARY.md §6).
