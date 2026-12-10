# Technical Decisions

Each entry is a decision record. Status values:

- **Proposed** — a recommendation that needs the project owner's approval
- **Accepted** — approved (none yet)
- **Open** — not yet decided; options listed
- **Rejected** — evaluated and not adopted (for now)

Licensing notes reflect the author's understanding as of 2026-11 and **must be checked against
current license texts before any distribution**. This is not legal advice.

---

## Environment found (2026-11-19)

| Item | Found | Note |
|---|---|---|
| OS | Windows 11 Home 10.0.26200 | |
| CPU / RAM | i7-13700KF / 32 GB | matches the brief |
| GPU | RTX 4070 Ti 12 GB, driver 596.36 | |
| Compiler | Visual Studio 2022 Community 17.14, MSVC 14.44 | also VS 2019 Build Tools 16.11 (not used) |
| Windows SDK | 10.0.26100.0 and 10.0.19041.0 | 26100 to be used |
| CMake | VS-bundled CMake + Ninja exist. **`cmake` on PATH is the devkitPro MSYS2 build (4.4.5)** | must not be used for VJJJJ builds (wrong environment); use VS-bundled or official CMake via presets |
| vcpkg | VS-bundled vcpkg present | |
| clang-cl | not installed | optional |
| Qt, Vulkan SDK, FFmpeg, DXC (standalone) | not installed | |
| Project dir `Z:\VJJJJ` | empty, not a git repository | drive type of Z: could not be determined; if it is a network drive, build directories should live on a local SSD |

---

## ADR-001 Language: C++23 (MSVC) — Proposed

- Suitable: zero-overhead control of memory and threads, native access to D3D12/WASAPI/Media
  Foundation, every relevant SDK (FFmpeg, NDI, Spout, ONNX Runtime) has a C/C++ API.
- Use C++23 features MSVC supports reliably (`std::expected`, `std::span`, `std::format`,
  deducing `this`, `std::mdspan` when stable). **Do not use C++20 modules** for now — tooling
  (CMake + MSVC + IntelliSense + third-party headers) is still a maintenance cost.
- Exceptions: allowed at load/IO boundaries; **forbidden on the render and audio hot paths**
  (use `std::expected`/error codes). RTTI allowed but not relied on.
- Risk: build times. Mitigate with module boundaries, PCH per library, unity builds optional.

## Approval log

- 2026-11-19: owner approved starting M0 with the proposed direction: ADR-002 (D3D12),
  ADR-005 step 1 (Dear ImGui dev GUI), ADR-006 (FFmpeg LGPL build). These are now **Accepted**.
  Other ADRs remain Proposed.
- 2026-11-19: the owner said phases may be ignored and everything may be built. M1–M5 were
  implemented with ADR-017..020 below (status: Proposed, implemented).

## ADR-002 GPU API: Direct3D 12 only, behind a thin internal RHI — Accepted (2026-11-19)

Evaluated: Direct3D 12, Vulkan, (D3D11 as baseline reference).

| Criterion | D3D12 | Vulkan |
|---|---|---|
| Windows frame pacing / presentation | DXGI flip model, waitable swapchains, PresentMon-native | good, but via WSI on top of DXGI; exclusive fullscreen and multi-monitor quirks vary by vendor |
| Spout2 (D3D11 shared textures) | D3D12 shared NT handles opened in D3D11 (or D3D11On12); well-trodden | needs external memory interop to D3D11; workable but more fragile |
| Video decode interop | D3D12 Video / D3D12VA in FFmpeg, D3D11VA; NVDEC via CUDA interop | Vulkan Video maturing; FFmpeg Vulkan decode exists but driver coverage varies |
| NVENC recording | NVENC accepts D3D12 (and D3D11) textures directly | via CUDA interop or Vulkan Video encode |
| Tooling | PIX, Nsight, RenderDoc | RenderDoc, Nsight |
| Shader language | HLSL native (DXC) | SPIR-V (from HLSL via DXC or GLSL via glslang) |
| Portability | Windows/Xbox only | Windows/Linux/Android (macOS via MoltenVK) |

Proposal: **Direct3D 12** as the only backend. The target is Windows 11, and nearly every
integration VJJJJ needs (Spout, NDI's D3D paths, NVENC, Media Foundation, DXGI output) is
D3D-native on Windows. Vulkan's main advantage, portability, is not a requirement.

- The `rhi` layer is a *thin* wrapper (resources, descriptors, barriers, PSO cache, deferred
  release), **not** a multi-backend abstraction. Writing a second backend now would be a
  speculative abstraction. Keeping HLSL as the shader language preserves a future route to
  Vulkan (DXC can emit SPIR-V) if portability ever becomes a requirement.
- Use the **D3D12 Agility SDK** (redistributable, MIT-style license) for consistent features
  (enhanced barriers, shader model 6.6+), and **D3D12 Memory Allocator** (MIT) for heap management.
- Risk: D3D12 is verbose and easy to get subtly wrong (barriers, lifetimes). Mitigation: debug layer +
  GPU-based validation in debug builds, render-graph-driven barriers, PIX captures in CI-like runs.
- Open: **O-GPU-1** minimum hardware tier (proposed: D3D12 Feature Level 12_1, Shader Model 6.6,
  Resource Binding Tier 3 → covers NVIDIA Turing+, AMD RDNA2+, Intel Arc).

## ADR-003 Shader compiler: DXC (shipped as library) — Proposed

- DXC (University of Illinois/NCSA license) compiles HLSL → DXIL at runtime on worker threads for
  hot reload and user-written shaders. Shipped with the app (dxcompiler.dll, dxil.dll).
- Disk PSO/bytecode cache keyed by source hash + defines + compiler version.

## ADR-004 Shader languages: HLSL native; GLSL import later — Proposed / Open

- **HLSL is the engine's only native shader language.** All built-in effects and the shader-node
  format are HLSL.
- **GLSL**: valuable because of the large ecosystem of GLSL fragment shaders (Shadertoy-style and
  ISF). Proposed later path: glslang (BSD-3-like) GLSL → SPIR-V → SPIRV-Cross (Apache-2.0) → HLSL →
  DXC. This adds a translation chain with real edge-case risk, so it is a post-prototype feature.
- Open: **O-SH-1** Should VJJJJ support ISF (Interactive Shader Format) metadata compatibility for
  imported GLSL? (Licensing of individual shaders is per-author, so no bundled third-party shaders.)

## ADR-005 UI toolkit — step 1 Accepted (2026-11-19), final toolkit Open

The brief asks to evaluate **Qt 6**. Findings:

- Qt 6 (LGPLv3 for most modules when dynamically linked; some modules GPL-only or commercial):
  mature widgets, docking via Qt Advanced Docking System (LGPL), good for complex editor UIs.
  Integration: engine renders into a native child HWND (`QWindow::fromWinId` / `winId()`); Qt does
  not own the D3D12 swapchain. Costs: large dependency, moc/build integration, LGPL obligations
  (relinkability, notices), Qt's own event loop on the UI thread.
- **Dear ImGui** (MIT, not in the original list): renders directly inside the engine's D3D12 window,
  trivial integration, ideal for debug/development GUIs, node editor extensions exist
  (imnodes MIT, imgui-node-editor MIT). Weak for a polished, fully customisable end-user UI.

Proposal:

1. **Prototype dev GUI: Dear ImGui** (+ a node-editor widget). Minimal dependency, fastest path,
   and because it talks to the engine only through the `app` command API it does not lock us in.
2. **Final shell toolkit: Open (O-UI-1).** Qt 6 is the leading candidate; the decision is deferred
   until the user's UI design exists. The engine/app API is designed so either choice works.

## ADR-006 Media: FFmpeg (LGPL build, dynamically linked) — Accepted (2026-11-19)

- Suitable: covers demuxing and decoding of essentially every format, including HAP (GPU-friendly VJ
  codec), ProRes, H.264/HEVC/AV1, and hardware decode (D3D11VA, D3D12VA, NVDEC/CUVID).
- **Licensing:** build with LGPL configuration only (no `--enable-gpl`, no `--enable-nonfree`),
  link dynamically, ship license notices. That excludes libx264/libx265 software encoders
  (GPL); use NVENC/AMF/QSV hardware encoders and FFmpeg's native encoders instead. vcpkg's
  ffmpeg port allows selecting features; the exact feature set must be audited.
- HEVC/H.264 patent licensing is a distribution concern separate from copyright licensing; hardware
  vendor encoders/decoders are the usual mitigation. To be reviewed before any public release.
- Performance: CPU decode of 4K H.264 per stream is expensive; prefer HAP (CPU work is only
  Snappy decompression, GPU does BCn) or hardware decode. Long-GOP codecs make scrubbing and
  reverse playback expensive — document this for users; recommend HAP / ProRes / intra codecs.
- Maintenance: FFmpeg API changes on major versions; isolate behind `engine/media` interfaces.

## ADR-007 OpenCV — Rejected for now

Large dependency (Apache-2.0), CPU-centric; most of its value for VJJJJ (optical flow, tracking,
blob detection) can either be done in compute shaders or deferred. Re-evaluate when computer vision
features are scheduled (e.g. camera tracking). If adopted, use only the needed modules.

## ADR-008 JUCE — Rejected

JUCE 8 is dual licensed AGPLv3 / commercial. It brings its own application framework, GUI and
threading model, which would overlap with our architecture. VJJJJ needs audio *input and analysis*,
not a DAW framework. Use WASAPI directly (or miniaudio, public domain/MIT-0, as a thin device layer —
**Open O-AU-1**) plus a small FFT library (pffft BSD-like, or KissFFT BSD-3).
ASIO support: Open (O-AU-2). ASIO needs the Steinberg SDK; its license terms must be checked
(the SDK's licensing has changed in recent years). WASAPI exclusive mode gives low latency without it.

## ADR-009 SQLite — Deferred (not for the project file)

Public domain, excellent quality. **Not proposed for the project format** (we want human-readable,
diffable, mergeable project files — see PROJECT_FORMAT.md). Plausible later uses: global media
library/asset index, thumbnail cache metadata, preset library search. Add when that feature exists.

## ADR-010 ONNX Runtime — Deferred

MIT licensed. DirectML execution provider fits D3D12 (shared device, zero-copy textures possible);
CUDA/TensorRT EPs are faster on NVIDIA but add large redistributables. Uses: background
segmentation, depth estimation, style transfer. Large binary size and GPU-time contention with
rendering are the main risks. Re-evaluate after M8; must run on its own queue/thread and never
block the render thread.

## ADR-011 Spout2 — Proposed for M6

BSD-2-Clause. De-facto standard for GPU texture sharing between Windows VJ/creative apps. Built on
D3D11 shared textures; from D3D12 use a shared resource opened by D3D11 or D3D11On12. Low maintenance,
small. Both sender (output) and receiver (input node).

## ADR-012 NDI — Proposed for M6 (optional component)

NDI SDK is proprietary, free to use under its license with attribution/branding requirements and
runtime redistribution conditions. Very useful for network video. Load the NDI runtime dynamically
at run time so VJJJJ works without it installed. License terms to be reviewed before release.

## ADR-013 Build: CMake presets + vcpkg manifest mode — Proposed (implemented in M0)

- `CMakePresets.json` uses the **Visual Studio 17 2022** generator (multi-config: Debug,
  RelWithDebInfo). Changed from the original Ninja proposal: Ninja + MSVC requires a Developer
  shell environment, the VS generator does not. A Ninja preset can be added later for faster builds.
- vcpkg manifest (`vcpkg.json`), baseline pinned to tag `2025.08.27`. Newer baselines failed
  because the vcpkg tool bundled with VS 17.14 (2025-09-03) lacks script functions newer ports use.
- `scripts/build.ps1` fixes the environment: VS-bundled CMake and Git for Windows first on PATH
  (the devkitPro MSYS2 `git`/`cmake` broke vcpkg), vcpkg caches under `build/vcpkg-cache`
  (renames in the per-user cache failed with "Improper link").
- Warnings: `/W4 /permissive- /utf-8 /WX` for first-party code; `/wd4324` (intentional cache-line padding).

## ADR-016 M0 dependencies — Proposed (implemented)

| Dependency | Version | License | Use |
|---|---|---|---|
| Dear ImGui (`dx12-binding`) | 1.91.9 | MIT | dev GUI overlay |
| Catch2 | 3.10.0 | BSL-1.0 | tests |

Own minimal logger instead of spdlog (one file, no dependency). D3D12MemoryAllocator and the
Agility SDK are not needed yet (M1). The ImGui Win32 backend is intentionally not used: the
ImGui context lives on the render thread and input is forwarded from the window thread.

## ADR-014 Smaller libraries — Proposed (each added only when its milestone needs it)

| Need | Candidate | License | Milestone |
|---|---|---|---|
| Tests | Catch2 v3 (or GoogleTest — Open O-TEST-1) | BSL-1.0 | M0 |
| Logging | spdlog / or minimal own logger | MIT | M0 |
| JSON | nlohmann/json (simple) or glaze (fast) | MIT | M5 |
| GPU memory | D3D12MemoryAllocator | MIT | M0 |
| MIDI | Windows MIDI Services / WinMM directly, or RtMidi | MIT | M3 |
| OSC | own minimal parser (spec is small) or oscpack | — / BSD-like | M3 |
| Image load | WIC (OS) | OS | M2 |
| Fonts/text | FreeType + HarfBuzz | FTL/MIT | M7 |
| glTF | cgltf / fastgltf | MIT | M7 |
| Profiling | Tracy | BSD-3 | M0 (optional) |

## ADR-015 Project format: JSON document + asset references — Proposed

See PROJECT_FORMAT.md.

---

## ADR-017 Prototype dependencies — Proposed (implemented)

| Dependency | Version | License | Use |
|---|---|---|---|
| FFmpeg (avcodec, avformat, swscale, nvcodec headers) | 7.1.1 | LGPL-2.1+ (no gpl/nonfree features) | decode, NVENC encode, muxing |
| DirectX Shader Compiler (directx-dxc) | 2025-05-30 | NCSA / LLVM | runtime HLSL → DXIL; dxcompiler.dll + dxil.dll ship with the app |
| imgui-node-editor | vcpkg 2025.08 | MIT | node graph editor in the dev GUI |
| nlohmann-json | 3.12.0 | MIT | project files and shader metadata |

## ADR-018 Shader node format (resolves O-VG-1) — Proposed (implemented)

JSON metadata in a leading `/*@vjjjj { ... } */` comment. Parameters become macros and inputs
become `Texture2D` declarations; the engine prepends a generated prelude (cbuffer `VJFrame`,
samplers, `vj_prev`, `vj_pass_in`). Built-in nodes use exactly the format of user shaders
(shaders/README.md). One root signature for all passes: root CBV b0, an 8-SRV table and 2 static
samplers. Bindless (SM 6.6) was not needed for the prototype.

## ADR-019 Edit propagation in the prototype — Proposed (implemented)

- The control thread applies commands to a copy of the Document and publishes an immutable
  snapshot (`std::atomic<std::shared_ptr<const Document>>`); undo/redo is a snapshot history.
- The render thread re-plans when `structure_version` changes; otherwise it only re-resolves
  parameters.
- Planning and render-target creation run on the render thread, with a render-target pool
  (measured in ROADMAP M1–M5). Shader compilation and PSO creation run on a worker thread.
- Mappings target `(node id, parameter key)` instead of a separate parameter ObjectId
  (MODULATION_SYSTEM.md §1). Keys are stable per node type, so this is just as robust and simpler.

## ADR-020 Project file — Proposed (implemented)

A project is a single `.vjjjj` JSON file instead of the folder first proposed in
PROJECT_FORMAT.md: simpler with standard file dialogs. Media paths are stored relative to the
project when on the same drive. A "collect project into a folder" export remains future work.

## ADR-021 Compute, particle and mesh pipelines — Proposed (implemented)

Shader metadata `"pipeline"`: `pixel` (default), `particles` (cs_main + vs_main/ps_main, additive,
StructuredBuffer at t6 / RWStructuredBuffer at u0), `mesh` (vs_main/ps_main with D32 depth,
geometry generated from SV_VertexID/SV_InstanceID, no vertex buffers). A second root signature
(b0 + t0..t7 + u0, all stages) serves these pipelines. Rationale: GPU-generated geometry avoids
CPU uploads on the render thread and keeps the "everything is a shader node" model.

## ADR-022 Text rendering via DirectWrite/Direct2D on a worker thread — Proposed (implemented)

OS components (no new dependency): Direct2D renders into a WIC bitmap on a worker thread; pixels go
straight into D3D12 upload memory (same slot protocol as video). D3D11On12 interop was rejected:
more coupling to the render device and the render thread for little gain at text update rates.

## ADR-023 Cues are parameter fades that end in a document edit — Proposed (implemented)

A cue stores values for (node, parameter) pairs. Launching one waits for the next quantise
boundary (beats), then the render thread fades from the current values to the stored ones
(`control::CuePlayer`, applied after base values and before timeline and mappings). When the fade
ends, the values are written into the document with one undoable command (`recall_cue`); the player
keeps holding them until that snapshot arrives so the output never steps back. Rationale: a recalled
scene must persist (saving after a cue keeps what is shown) without a second, performance-only
representation of parameter values (CLAUDE.md core principle). Mapped parameters (Replace mode)
keep following their source, as mappings are applied last. File paths are not stored in cues so a
launch never triggers media loading. Clip/deck launching (switching content, not values) remains
open (M11).

## ADR-024 Windows-subsystem executable, log file and Log panel — Proposed (implemented)

`vjjjj_dev.exe` is linked as a Windows (GUI) subsystem program so no console window appears. When it
is started from a terminal it attaches to the parent console; when stderr is redirected (pipe/file)
the CRT writes there. Logs also go to `%LOCALAPPDATA%\VJJJJ\vjjjj.log` (truncated per run, written
from non-real-time threads only) and to an in-memory history shown in View → Log; the render thread
copies it with `try_lock` and never waits. Start-up failures show a message box unless
`--run-seconds` is given. Consequence: PowerShell and cmd do not wait for a GUI program, so scripted
runs use `Start-Process -Wait` (or bash/Python, which wait).

## ADR-025 Blender-style node editing; clipboard owned by the window thread — Proposed (implemented)

The graph follows Blender / Node Wrangler conventions (Shift+A, middle-mouse pan, X, Ctrl+X
dissolve, M, Shift+D, F, Alt+right-drag connect, Ctrl+right-drag cut, drop-on-link insert), because
the owner asked for that feel. Every operation is one document command (`insert_fragment`,
`insert_on_link`, `dissolve_node`, `remove_links`, `set_bypass_many`), so each is one undo step.
Copied nodes go to the system clipboard as JSON (`"format": "vjjjj.nodes"`), which also lets nodes
move between projects. The clipboard is read and written by the window thread
(`WM_CLIPBOARDUPDATE` cache, UTF-16 <-> UTF-8); the GUI on the render thread only reads the cache
with `try_lock`, because `GetClipboardData` can block on another program's delayed rendering.
Rejected: ImGui's built-in Win32 clipboard functions (they would call OpenClipboard on the render
thread).

## ADR-026 Integrated speed parameters — Proposed (implemented)

`"integrate": true` on a float parameter makes the runtime accumulate it per node
(`NodeRuntime::phases`, double precision, kept across graph edits) over engine seconds and over
beats; the shader reads `<key>_phase` / `<key>_beat_phase` from the unused y/z lanes of the
parameter's slot (no extra constant space). Rationale: `time * speed` jumps whenever the speed
changes, which made speeds unusable as live controls (owner feedback: "kaleido speed should be
finely adjustable"). Plasma, Noise and Gradient speeds, and the new spin / zoom-flow / flow
parameters of Kaleidoscope, Transform, Shape, Marble and Marble Warp use it. Engine time keeps
offline rendering deterministic. Consequence: phases are float in the shader; after ~10 h at speed 4
their resolution is about 0.016 (same order as `vj_time`).

## ADR-027 Clip decks and Layer Mix as ordinary graph nodes — Proposed (implemented)

VJ-style clip launching (owner: "like Arena") is built from two graph nodes instead of a separate
performance engine (CLAUDE.md: one document, one graph). **Clip Deck** (`vjjjj.media.deck`, code
kind `Deck`) holds a clip list in `clip.N` string parameters and plays the clip chosen by its `active`
integer parameter, so MIDI/OSC mappings, cues and timeline step keys can all switch clips. Switching
opens the new file on a decoder thread; the old clip keeps playing until the new one has a frame,
then the deck transitions (cut / crossfade / through black / wipe) over `duration` beats, optionally
launched on the next beat or bar. **Layer Mix** (`vjjjj.mix.layers`) composites six layers with
opacity, eight blend modes and an A/B crossfader. The Clips panel is only a view of these nodes.
Clip triggers merge into one undo step per deck. Thumbnails are decoded by a worker
(`media::ThumbnailCache`, FFmpeg, 160x90) and shown from one GUI atlas texture (264 cells).
Rejected: preloading every clip's decoder (memory and threads grow with the clip count).

## ADR-028 VDMX-style media bin separate from the layers — Proposed (implemented)

The owner asked for clip selection "like VDMX". VDMX keeps media in a paged bin that is independent
of the layers and sends a clicked clip to a target layer; the sixth-pass Clips panel instead tied
each clip list to one deck. The document now has `bins`: pages (`MediaBin`) of slots (`BinSlot`:
path plus optional MIDI note / OSC trigger), a grid width and a target deck. Triggering a slot runs
`doc::load_clip(deck, path)`, which plays the file on the deck — re-triggering it if the deck's clip
list already contains it, appending it otherwise. The deck stays the single playback object
(ADR-027), so `active` mappings, cues and timeline keys still work on what the bin loaded; a deck's
clip list becomes the set of files played on that layer. Slot triggers fire on rising edges with the
same re-learn rule as cues (`control::BinTriggers`). Slot hotkeys (four rows of ten keys) are active
only while the Media Bin window has focus, so they do not clash with the graph and cue shortcuts.
The Layers window shows each deck's output live (one GUI descriptor per layer, up to 8).
Rejected: a separate "player" object per bin (a second playback path next to the deck, against the
one-engine rule); bin pages replacing deck clip lists (breaks sixth-pass projects).

## ADR-029 Binary-only distribution as a portable zip — Accepted (owner, 2026-11-20)

The owner chose to let anyone download VJJJJ as software only, without publishing the source.
`scripts/package.ps1` builds a portable zip: the application, shaders, the FFmpeg and DXC DLLs,
and the Visual C++ runtime deployed app-local, so no installer is needed.
- FFmpeg stays LGPL 2.1. It is built without GPL, non-free or version3 options, which the script
  checks, and it is dynamically linked. The exact compiled source tree and the configure command
  ship as a second zip next to the app.
- `dxil.dll` and the C++ runtime are Microsoft distributable code. Their terms require
  Microsoft-protective end-user terms, which `packaging/LICENSE.txt` contains. That file is a
  draft written by the assistant: free use, no redistribution or modification, no warranty. It is
  awaiting owner review.
- Release builds no longer enable the D3D12 debug layer by default; `--debug-layer` opts in.
Rejected:
- An MSI or MSIX installer: not needed for a portable tool, and it adds signing work.
- A static FFmpeg build: it would break the LGPL relinking right.
See DISTRIBUTION.md.

## ADR-030 Dockable workspaces with Dear ImGui docking — Accepted (owner, 2026-11-24; implemented)

The UX supplement and the owner's request ("overlapping tabs are a nuisance") call for panels
docked side by side, saved layouts, presets (LIVE, CREATION, FX LAB, NODE, 3D SPACE, custom) and
no tab stacking by default. Use the `docking-experimental` feature of the `imgui` vcpkg port
already in the manifest (1.91.9, MIT). This is a feature switch, not a new dependency.
- Layouts are per-user ImGui settings text in `%LOCALAPPDATA%\VJJJJ\workspaces`, written off the
  render thread; projects store no layout.
- First, `gui.cpp` is split into per-panel files and a theme module, so the owner can restyle the
  UI later in one place.
- Floating panels as separate OS windows (multi-viewports) are a later step (W-3).

Risks to check first: imgui-node-editor inside dock nodes, and our input forwarding.
Fallback: our own fixed splitter layout.

Outcome (W-1): both risks checked fine. The node editor works in a dock node, and dragging a tab
re-docks a panel with our posted input. Docking needed no fallback.

As implemented:
- Panels stay `Gui` member functions spread over `panels/*.cpp`, listed in one registry table
  (name and visibility flag) instead of a virtual `Panel` interface.
- Panel visibility is stored in the ImGui settings text through a custom settings handler, so a
  layout restores which panels are open.
- The `VJJJJ_WORKSPACE_DIR` environment variable redirects layouts for automated tests.
Rejected: Qt for this step (it would replace the whole shell; O-UI-1 stays open).
See UI_ARCHITECTURE.md and WORKSPACE_SYSTEM.md.

## ADR-031 Effects are graph nodes; FX chains are graph paths — Accepted (implemented 2026-11-24)

The supplement asks for Source, Layer, Group, Composition and Output FX, an FX browser and FX
chains. To keep one graph and one engine:
- An effect is a node type, usually a shader file with metadata: `category`, `tags`,
  `description`, `identity`, `scalable`, `flash`, `history`, and `random` per parameter.
- An FX chain is the computed linear run of single-input effect nodes after a host (a layer
  source, a Layer Mix, or the node feeding an Output). Chain edits are ordinary commands
  (insert on link, dissolve, a new `move_in_chain`).
- Chain presets and effect presets use the existing node-fragment format (ADR-025).
- Source FX (per clip) needs hidden sub-graphs inside the deck, so it comes later (FX-2).

Rejected: a separate per-layer effect stack object rendered outside the graph. That would be two
representations of the same content, which CLAUDE.md forbids.

Implementation notes for FX-2 (2026-11-24):
- History rings are one RGBA8 atlas per node (ceil(sqrt(N)) columns of tiles), written by an
  internal shader into one tile per tick. Atlas tiles need only the existing Texture2D binding.
  A texture array would need a new SRV kind.
- Recording runs at 60 per second of engine time, not every frame. At 240 Hz a per-frame ring of
  32 frames covered only 0.13 s, and the effects looked different at every refresh rate.
- `compute2d` reuses the particles root signature and structured buffer: the compute shader
  writes a per-pixel index buffer and a pixel shader resolves it. No UAV textures are needed.
  Pixel Sort is a groupshared bitonic sort of keys (run id, value, position) per line, with the
  run ids from a parallel prefix sum. Checked in the 1080p benchmark below.
See FX_LIBRARY.md and FX_PROCESSING_PIPELINE.md.

## ADR-032 Glitch sequencer as a modulation source — Accepted (implemented 2026-11-24)

Step lanes (gate, pool/random selection, trigger) with probability, ratchets, swing, patterns,
and MIDI or audio-onset input are evaluated from the beat clock on the render thread. Each lane
drives parameters through `seq` modulators and ordinary mappings, so the renderer has no second
control path.
- Randomness is hashed from (seed, lane, step, loop), so patterns are reproducible (offline
  render).
- Rejected: a sequencer that enables and disables nodes structurally. Structural changes are
  Class B edits (snapshot swaps), too slow and too heavy for 1/32 steps.

See GLITCH_SEQUENCER.md.

## ADR-033 Flash guard: measure the output, default Warn, Limit is opt-in — Accepted (implemented 2026-11-24)

Live performance needs strobes, but rapid flashing is a photosensitivity risk (ITU-R BT.1702,
WCAG 2.3.1).
- Each output is reduced on the GPU to its mean luminance (and red level), read back 2 frames
  late with no stall, and flash pairs are counted per second.
- **Warn** (the default) shows an indicator and never changes pixels.
- **Limit** (opt-in, per output) applies a temporal luminance limiter to that output only.
- The guard never edits document values.
- The Flash and Strobe nodes also expose a visible "max rate" parameter.

Rejected: silently clamping effect parameters (the supplement forbids silent changes).
See FX_LIBRARY.md §6.

## ADR-034 Skip idle effects; scalable effects degrade first — Accepted for skipping (implemented); degradation Proposed

An effect node whose `identity` parameters resolve, after modulation, to their identity values
passes its input through without GPU work, like bypass. Stateful nodes keep updating their state.
Under overload, `scalable` effects step down in internal resolution before previews are dropped.
This is shown in the UI and never written to the document.

Pass fusion of pointwise effects is adopted only if `bench/` shows a gain larger than 0.2 ms per
6-effect chain at 1080p.
See FX_PROCESSING_PIPELINE.md §5–6.

Implementation notes for ADR-031 to ADR-034 (2026-11-24):

**Effect files:**
- Effects live in `shaders/builtin/fx_*.hlsl`, not `shaders/builtin/fx/`, because the registry
  scans one folder.
- The shared HLSL library is `shaders/lib/vj.hlsli`. It is expanded by
  `graph::expand_includes`, which writes `#line` directives, and is hot-reload aware.

**FX chains:** chain edits are two new commands, `insert_chain` and `swap_adjacent`.

**Flash guard Limit mode:**
- The first idea, a per-pixel slew limit, was rejected. It shrinks the size of each swing but not
  the number of swings, so a strobe faster than the limit would still count as flashing.
- The limiter is a temporal average with tau = 3 / limit seconds, active while the measured
  source rate is above the limit (with 1 s of hysteresis). An engine test checks that a 10 Hz
  strobe is held under the 0.1 flash threshold.

**Sequencer timing:** lanes are pure functions of beats (`control::seq_pattern_value`). Live MIDI
and audio-onset hits are kept in `control::Modulation`.


## ADR-035 Clean up graph, layout undo and broken-layout guard — Accepted (implemented 2026-11-24)

Owner request: a DaVinci Resolve-style tidy-up for nodes, and no more overlapping panels.

- **Layout algorithm:** a layered layout in `graph` (pure CPU, no document types), described in
  VISUAL_GRAPH.md §7b. Rejected: a force-directed layout. It is not stable between runs, and it
  does not express the left-to-right flow that Resolve users expect.
- **Undo:** node moves stay out of undo (ADR on snapshot history). A clean-up is different: it
  moves everything at once, so it is one undo step that also moves the nodes back. Commands get a
  `layout_step` flag, and history entries remember it.
- **Workspaces:** a layout without dock nodes is never saved or loaded (WORKSPACE_SYSTEM.md §4).
  Panels opened outside the preset get their own pane, split off a related panel (§3).
- **Presets carry modulation:** node fragments include the mappings onto their nodes and the
  modulators they read. A preset insert gets fresh modulator ids; copy and paste keeps them, so the
  pasted copy shares the macro.

## ADR-036 Disk cache for compiled shaders — Accepted (implemented 2026-11-24)

DXC output is cached per user in `%LOCALAPPDATA%\VJJJJ\shader-cache` (FX_LIBRARY.md).
- **Key:** FNV-1a 64 of the expanded source, compiler arguments, and the size and time of
  dxcompiler.dll. Source text is hashed after includes and prelude, so editing a library include
  misses correctly.
- **Writes:** the shader worker writes to a temporary file, then renames it. A file without a
  `DXBC` header is treated as a miss. Errors are not cached. IO never runs on the render thread.
- **Rejected:**
  - Keying by file path and modification time. That misses include and prelude changes.
  - Caching inside the project. The cache depends on the machine's compiler, not on the set.
- **Measured:** Release start-up shader building fell from 536 ms to 21 ms (ROADMAP verification).

## ADR-037 Theme packs — Accepted (implemented 2026-11-24)

The owner wants to restyle the GUI freely, "like Minecraft texture packs". The design is in
`docs/superpowers/specs/2026-11-24-theme-packs-design.md`.
- **Packs:** a pack is a folder (`theme.json` + fonts) under `%LOCALAPPDATA%\VJJJJ\themes`.
  - It is edited in a Theme panel with live preview, and hand-editing the JSON also works
    (Reload).
  - Default is compiled in and read-only.
- **Runtime values:** panel colours moved from `constexpr` constants to runtime values
  (`theme::c()`); the shell layer only.
- **Font changes:** they rebuild the ImGui 1.91 font atlas at the frame boundary. That needs
  one `wait_idle` and costs one slow frame (44 ms measured), so fonts are applied on a pick or a
  slider release, never during a drag.
- **Rejected:**
  - Hand-edited JSON only. Colours as numbers are not "free" editing.
  - An editor that saves into user settings with no files. Packs could not be switched or
    shared.
  - Image-based widget skins. They would mean replacing most of ImGui's drawing; out of scope.

## ADR-038 Owner logo, icon and loading screen — Accepted (implemented 2026-11-26)

- **Source art:** the owner's logo (white fill, black lines, transparent outside) is kept as
  `assets/logo/logo.png`.
- **Built assets:**
  - `src/shell/dev/logo.png` (512 px), embedded as RCDATA "LOGO";
  - `src/shell/dev/vjjjj.ico`: the logo on a dark rounded square, 16-256 px, so it reads on light
    and dark taskbars.
- **Decoding:** the PNG is decoded with WIC (Windows Imaging Component, part of Windows: no new
  dependency) on the main thread. It is copied to a GPU texture on the first GUI frame.
- **Loading screen:**
  - It is drawn by the GUI over everything.
  - It stays until every shader the project requested is built, for at least 1.2 s and at most
    15 s. Click or Esc skips it.
  - It never appears on the projector output or with `--hide-gui`.
- **Rejected:** a native Win32 splash window before the device exists. It would cover only the
  short device start-up (shaders are cached since ADR-036) and needs a second drawing path.
## ADR-039 Collect Media into the project — Accepted (implemented 2026-11-27)

- **Need:** the owner wants loaded videos kept "inside" VJJJJ. Projects stored only file paths, so
  moving or deleting an original broke the set, and a set could not be carried to another machine.
- **Decision:** File > Collect Media into Project... copies every video and image the project
  refers to (deck clips, media node paths, Media Bin slots) into `<project folder>/<project
  name>_media/` and relinks the references, stored relative to the project. Then the project is
  saved. The originals are never changed or deleted.
- **Rules:**
  - Files already inside the project folder stay where they are.
  - Missing files are listed and left as they are.
  - Two different files with the same name get "name (2).ext".
  - A copy from an earlier collect with the same name and size is reused, not copied again.
  - Shader files are not collected: their `#include` lines are relative to where they live.
- **Threads:** the plan (file sizes) and the copy run on a worker thread (`app::MediaCollector`,
  `CopyFileExW` into `.part`, then renamed). Neither the render thread nor the control thread waits
  on the copy. Progress shows in the menu bar; clicking it cancels. The relink is one undoable
  step (`doc::relink_media`).
- **Rejected:**
  - Embedding the video data in the `.vjjjj` file. Projects would become huge JSON, and saves
    would become slow.
  - Copying automatically on every import. Not yet asked for; it can be added as an option later.

## ADR-040 Beat Barrage mini game — Accepted (implemented 2026-11-27)

- **Request:** the owner asked for an arrow-key bullet-pattern shooter tab "like Touhou, without
  copying it", plus playful mystery features.
- **Decision:** an original game in a GUI panel (View > Beat Barrage).
  - Its own names, shapes and patterns.
  - The boss is the owner's own drawing, a cat-eared ghost (`assets/enemy/boss_source.webp`).
  - No characters, art, music, names or stages from any existing game.
- **Pixel art (owner request, 2026-11-27):**
  - Bullets, the ship, shots and rings are drawn as small character bitmaps, snapped to a dot grid
    of at least 2 screen pixels.
  - The boss is `scripts/make_boss.py`: the drawing reduced to a 128 px sprite with a dark contour
    and a light outer ring, scaled up 4x with nearest-neighbour. It is embedded as RCDATA "BOSS".
  - It sways, hops on the kick, and spins only in party mode. The logo is the fallback.
- **Tie-in with VJJJJ:**
  - The boss fires on the project's beat clock (`App::beats`). Changing the BPM changes the game.
  - Audio level makes waves denser.
  - The live program output can be the playfield background.
- **Mystery features:**
  - **JUST:** a Bass Drop within 0.1 beat of a beat is free, scores and hurts the boss.
  - **FEVER:** grazing fills HYPE; a full meter turns grazed bullets into points for 6 s.
  - **Secret:** typing the app's name toggles party mode. The help tooltip only hints at it.
- **Layering:**
  - The logic is `src/shell/dev/game/barrage.*`: library `vjjjj_game`. Pure CPU, fixed arrays (no
    allocation after construction), seeded xorshift randomness, fixed 1/120 s steps. It is
    unit-tested in `vjjjj_shell_tests`.
  - Drawing is ImGui only, in `panels/game.cpp`. Colours are theme palette entries (group
    "Beat Barrage"); party mode's rainbow is deliberately not themed.
  - The game never changes the document or the output.
- **Input:** while the panel has focus, the arrows, Z, X and Shift go to the game. Single-key
  global shortcuts (cue keys 1-9, T tap) are off, and ImGui keyboard navigation is off for that
  window. When it loses focus, the game pauses.

## ADR-041 GUI language: English and Japanese — Accepted (implemented 2026-11-27)

- **Request:** the owner wants to switch VJJJJ's language to Japanese.
- **Decision:** View > Language > English / 日本語. The choice switches at once and is remembered
  in `%LOCALAPPDATA%\VJJJJ\ui_prefs.txt` (`VJJJJ_WORKSPACE_DIR` overrides the folder).
- **Mechanism:** the GUI stays written in English, and `i18n::tr("label")` returns the Japanese
  text from a table (`src/shell/dev/i18n_ja.cpp`).
  - The English text is the key.
  - A `##id` suffix is kept, so ImGui IDs do not depend on the language.
  - Missing entries fall back to English.
  - `trf()` translates `std::format` strings.
  - No new dependency. Japanese glyphs come from the font merge of ADR-037.
- **Panel windows:** titles are `"<translated>###<English name>"`, so the window ID is the same in
  every language.
  - Layouts saved before this ADR used the bare name, so `i18n::migrate_layout` rewrites their
    window sections and dock `Selected=` ids when they are read.
  - Checked with copies of the owner's saved layouts: they open unchanged.
- **What stays English:**
  - document content and engine data (node and effect names, parameter names, shader metadata,
    log messages);
  - technical readouts (fps, ms, ids);
  - labels not yet routed through `tr()`.
- **Guard:** a test scans the shell sources for every `tr()`/`trf()`/`panel_title()` label. Each
  must have a Japanese entry or sit in an explicit "kept English" list. Format fields (`%d`, `{}`)
  must match.
- **Rejected:** gettext / .po files (a new dependency and tooling for one language); translating
  through ImGui window names (would break every saved layout).

## ADR-042 Last session restore — Accepted (implemented 2026-11-27)

- **Request:** the owner wants the Media Bin to keep its videos after VJJJJ is closed.
- **Finding:** bins already live in the project document, but:
  - an unsaved set was lost on close;
  - a bin page with no target layer was saved without `target` while loading required it, so such
    a project (the owner's `save/set.vjjjj`) could not be opened again. Fixed, with a regression
    test.
- **Decision:** what is open at exit comes back on the next start when no project is given on the
  command line.
  - The document is autosaved to `%LOCALAPPDATA%\VJJJJ\session\last.vjjjj`, with media paths made
    absolute: on exit, and every 10 s on the service thread when the snapshot changed.
  - `last_session.txt` records the project it came from and whether it had unsaved changes.
  - **Clean**, and the project file exists: that file is opened.
  - **Otherwise:** the autosaved copy is opened, pointed back at its project, and still marked
    unsaved (`*`), so Ctrl+S saves to the original file.
- **Controls:**
  - File > New starts a fresh set, which is then what comes back.
  - `--no-session` turns restore and autosave off.
  - Timed runs (`--run-seconds`) use the session only when `VJJJJ_WORKSPACE_DIR` points them at a
    scratch folder (`<dir>\session`), so verification runs never replace the owner's session.
- **Threads:** the writes never run on the render thread (service thread, and the main thread at
  exit).
- **Rejected:** a global media library separate from projects (a second representation of the same
  content); silently saving into the owner's project file.

## ADR-043 Music panel (music files inside VJJJJ) — Accepted (implemented 2026-11-27)

- **Request:** the owner asked where music goes in. Owner wishlist item 3: a Music tab whose cover
  art spins like a record, with the analysis following the playing file.
- **Decision:**
  - **Playlist:** saved in the document as `music` (`tracks`, `volume`).
    - Paths are stored relative to the project like other media.
    - They are collected by Collect Media.
    - The playlist comes back with the last session.
    - Files without a playlist are written as before (no `music` key).
    - Unknown fields are preserved.
    - Edits go through `doc::set_music`: one undo step, and a volume drag is merged.
  - **Not saved:** which track plays and where (runtime state).
  - **Decoding:** `media::AudioFile` (FFmpeg avformat/avcodec, already in the manifest: no new
    dependency, no swresample).
    - It reads tags (title, artist, album).
    - It converts any sample layout to stereo float.
    - The cover is the embedded picture, else `cover.jpg` / `folder.jpg` / `front.jpg` (or `.png`)
      next to the file. It is decoded with WIC as a 256×256 centre crop.
  - **Playback:** `media::MusicPlayer`, one thread with WASAPI shared mode, event driven, on the
    default output device.
    - Windows converts the file rate to the device format (`AUTOCONVERTPCM`).
    - Commands use a lock-free queue, so the GUI never blocks.
    - A state from an earlier `open()` is never reported for a newer one (serial in the state
      word).
    - Volume is ramped over about 20 ms.
    - If the output device changes or is lost, the player reopens the default device at the same
      position.
  - **Analysis follows by construction:** the sound leaves through the default output device, so
    the existing loopback capture analyses it like any other program. There is no second analysis
    path and no second set of audio features.
  - **GUI (Music panel):**
    - The record turns at 33⅓ rpm, spins up and coasts down, and shows the cover as its label.
    - A tonearm moves inward with the track and rests off the record when stopped.
    - A ring around the record shows the live analysis spectrum.
    - Transport, seek, volume, "Loop playlist", and a playlist (double-click plays; right-click to
      play, move or remove).
    - At the end of a track the next one starts. Files that fail are skipped, at most one pass.
    - Audio files dropped on the window go to the playlist and start playing when nothing plays.
- **Rejected:**
  - Feeding decoded samples to the analysis directly: a second control path, and it would ignore
    what is actually heard.
  - Adding swresample: Windows already resamples in shared mode.
  - Exclusive mode: it would take the device away from other programs.

## ADR-044 Computer keyboard as a controller; sections — Accepted (implemented 2026-11-27)

- **Request:** the owner sent a reel of a VJ playing clips and effects from a laptop keyboard, with a
  build-up into a drop, and asked for more keyboard assignments and for song structure ("展開").
  They approved the three-part plan (key assignment, perform mode with an on-screen keyboard,
  sections).
- **Decision: keys are one more trigger source of the existing controls.** No second effect or
  control path:
  - **Parameters:** a `key` modulator (params `key`, `mode` hold / toggle / one-shot, `attack`,
    `release` in seconds of engine time), mapped like any modulator. "Learn key (while held)" on a
    parameter maps the current value (key up) to the far end of the range (key held).
  - **Cues, media bin slots, sequencer lanes and patterns:** a `key` field next to their MIDI
    note / OSC triggers. Lanes get live input 3 (computer key).
  - **Default keys:** the first nine cues keep answering to 1-9, unless that number key is learned
    for something else. T taps the tempo unless T is learned.
  - **Names:** documents store key names (`control::key_names()`: letters, digits, punctuation,
    navigation keys, number pad). Tab, Esc, F1-F12 and anything pressed with Ctrl or Alt stay with
    the GUI.
  - **Flow:** the shell writes `App::keys` (which keys are down) once per frame. Key modulators and
    lane keys read it in modulation; press / release edges fire cues, slots, patterns and sections
    in `App::handle_keys`.
- **Momentary cues** (`Cue::momentary`, "Only while held"):
  - While the trigger (key, MIDI note, OSC, or the button) is held, `control::CueFlash` fades the
    cue's look in over its fade, on top of the cue player. On release it fades back out.
  - Nothing is written to the document, unlike a normal cue launch (ADR-023). Several can be held
    at once.
- **Perform mode** (GUI state, not saved; Ctrl+P, the PERFORM badge in the menu bar, or the
  Keyboard panel button):
  - Every learned key plays, whichever panel has focus.
  - The graph's letter shortcuts, keyboard deletion in the graph, the media bin's slot hotkeys and
    ImGui keyboard navigation are off.
  - Outside perform mode, those panels keep their keys while they have focus, and text fields
    always do.
- **Keyboard panel:**
  - Draws the keyboard with every key coloured by what it does. Held keys light up.
  - Click a key to see, edit (mode, in / out times, "only while held") or remove its bindings.
  - While learning, a key can also be clicked.
- **Sections** (`Document::sections`, saved as `sections` only when used): the parts of a show,
  each recalling a cue.
  - Per section: launch grid (now / beat / bar / 2, 4, 8 bars), fade (the cue's own or an override,
    up to 16 bars), length in bars, and an optional jump key.
  - Next / Prev keys default to Space / Backspace and only exist once there are sections.
  - Moving on by itself: when a section's bars are over, the next one starts exactly on that beat.
  - Loop is an option.
  - "+ Build-up" stores the current look as the peak, fading in over 8 bars and then moving on.
    "+ Drop" stores a hard cut on the next bar.
  - `control::SectionPlayer` runs on the render thread on top of the cue player. A section becomes
    current when its fade starts; a cue launched by hand cancels a section that is still waiting.
  - Which section plays is runtime state.
- **Rejected:**
  - Raw key events in the document, or a keymap file next to the project: bindings belong with the
    things they trigger, so they copy, undo and save with them.
  - A separate "performance" layer of effects toggled by keys: against the one-graph rule. Key
    modulators drive the same parameters.
  - Shift+key as separate bindings: Shift is used for fine drags; this can be added later if needed.
  - Section timing in a time signature other than 4/4: the engine has no time signature yet (bars
    are 4 beats everywhere).

## ADR-045 Any effect on a key: an on/off amount for every effect — Accepted (implemented 2026-11-27)

- **Request:** the owner wants to put any effect they like on a key.
- **Problem:** "Learn key" on a parameter (ADR-044) only works when the effect has an off value.
  21 of the 31 library effects have one (`identity`, e.g. Pixel Sort amount 0). Trails, Mirror,
  Tunnel, Lens and others do not. Bypass is a structural edit (a document command, an undo step,
  a recompile), so it cannot follow a key.
- **Decision:** every shader node with an input has an on/off amount, `_on` (`engine::kEffectOnKey`).
  - It is not a shader parameter: shaders, presets and cues never see it. The runtime adds it at
    1 before cues, timeline and mappings, so only mappings change it.
  - At 0 the effect is skipped like an idle effect (no GPU work). Feedback effects keep running
    so their trails are current when they come back.
  - Between 0 and 1 the output is crossfaded with the input by one extra pass (`wet_mix.hlsl`), so
    a key's in / out times become a fade.
- **GUI:**
  - FX Browser, right-click an effect: "Add on a key: on while held / on / off (toggle)". The effect,
    a `key` modulator and the mapping to `_on` are added as one undo step, and the effect stays off
    until the key is pressed.
  - FX Chain, right-click an effect: "Key: on while held / on / off (toggle)" for effects already in
    the chain.
  - The Keyboard panel shows these keys as "Effect: <name>".
- **Rejected:**
  - Animating bypass: structural, one undo step per press.
  - Adding a `mix` parameter to every effect shader: 31 shader edits, and parameter names are HLSL
    macros that could clash.

## ADR-046 Simulation effects, a pointer modulator, analog and Z10000-style effects, wipes — Accepted (implemented 2026-12-03)

- **Request:** more reaction-diffusion and liquid looks, most of the classic Panasonic XV-Z10000
  style effects, analog looks, feedback that behaves like an analog video loop, the mouse pointer as
  the origin of the reaction diffusion, a PC-88 look, and wipes.
- **Simulation state (engine):** shader metadata `"state": true` (optional `"state_scale"`, 0.1–1)
  gives an effect a persistent RGBA16F state texture at that scale.
  - Each frame the runtime runs N simulation passes that ping-pong between two state textures
    (`vj_stage_display` false, `vj_misc.x` = step index), then one display pass that reads the
    state as texture slot 6 and writes the output.
  - The `steps` parameter is "steps per 1/60 s of engine time". Steps accumulate from engine time,
    so the result is the same at 60 or 120 fps and in offline render; at most
    `graph::kMaxStateSteps` (48) per frame. Without a `steps` parameter: one per frame.
  - State starts at zero (and again after a reset or resize). A state effect cannot also be a
    feedback, history or multi-pass effect. Identity skipping is off for state effects; at
    `_on` = 0 they are skipped and their state freezes until they are on again.
  - Rejected: compute shaders and UAVs (a second binding model for one feature); CPU simulation.
- **New "Simulation" effects:** Reaction Diffusion (Gray–Scott with presets, origin + inject,
  five looks, 11 colour schemes with a hue shift and two custom colours, and a pattern size 1–8: the
  Laplacian is read `size` texels apart, i.e. the same equation on a coarser grid, with a light 3x3
  blur of the centre so the sub-grids do not drift apart), Fluid (velocity / pressure / dye), Ripple Simulation (wave equation), Melt.
- **New "Analog" effects:** Analog Feedback (a camera-on-monitor loop at 60 loops / s: YIQ
  bandwidth limits, amplifier clipping, colour phase drift, chroma delay, peaking, barrel,
  wobble, snow, persistence, scan lines), Composite (NTSC encode / decode), Colorizer, Scan
  Displace, Sync Loss, and a Scope generator (Lissajous with phosphor feedback). The old Feedback
  node stays as it was (digital).
- **Z10000-style effects:** Bit Paint, Multi Picture (history up to 64 frames), Field (interlace
  field effects), Tone (posterise / solarise / negative). The list is based on publicly described
  XV-series features; no Panasonic code, names or artwork are used.
- **PC-88 Style** (category Retro): 640 x 200 tall pixels, digital 8 colours / 512 colours /
  green / amber, tile dithering, line art, scan line gaps. Only the screen look: no game UI
  such as a message window (owner, 2026-12-03).
- **Pointer modulator** (`"pointer"`, output X / Y / pressed / speed): the shell writes
  `App::pointer` from the mouse over the Program panel image, or over the whole window when the GUI
  is hidden. X / Y hold their last value while the pointer is outside. Parameter right-click:
  "Follow the pointer" (vec2) and "Drive from the pointer" (others).
- **Wipes:** one pattern library, `shaders/lib/vj_wipe.hlsli` (30 patterns; identifiers start with
  `w_` so they never clash with parameter macros), used by the Wipe node (`vjjjj.mix.wipe`), clip
  deck transitions (Wipe mode: pattern + softness) and the Layer Mix crossfader (Fade / Wipe).
- **Categories:** FX Browser gains "Simulation" and "Analog".

## ADR-047 Signal Maze: an original first-person maze game — Accepted (implemented 2026-12-03)

- **Request:** "put Doom in". Rejected as asked: id Software's Doom source is GPL (VJJJJ is
  distributed as a binary-only zip, ADR-029) and its assets are not ours; a look-alike would be a
  recreation of an existing game.
- **Decision:** an original raycaster game in its own panel, "Signal Maze".
  - Pure-CPU game logic in `src/shell/dev/game/maze.*` (no ImGui, no allocation after
    construction, seeded randomness), unit tested in `tests/shell/test_maze.cpp`.
  - The panel draws the 3D view with ImGui: every wall column is a slice of the live program
    output, so the show is the level's texture.
  - Enemies hop one cell per beat of the project tempo; a shot within the JUST window of a beat
    does double damage. Collect the tapes, then reach the exit. Shock pulse every 16 beats.
  - Controls: arrows / WASD, Z shoot, X pulse, M map. Colours come from the theme ("Signal Maze").

## ADR-048 PC-98 style and a larger "drug movie" set — Accepted (implemented 2026-12-10)

- **Request:** a PC-98 look, and many more of the looks used in films about drug experiences.
- **PC-98 Style** (Retro): 640 x 400 (also 640 x 200 and 320 x 200), 16 colours from the 4096-colour
  (4 bits per channel) space, checker or 4 x 4 dithering, outlines, scan line gaps, glow.
  - Palettes: five original 16-colour sets (Warm, Night, Pastel, Sepia, Twilight) plus plain
    4096 colours and digital 8. Nothing is copied from a game.
  - Rejected: a per-frame adaptive 16-colour palette (needs a colour analysis pass per frame;
    not needed for the look).
- **Psychedelic, 13 new effects** (all graph nodes in `shaders/builtin`, seeded noise and engine
  time only):
  - Form Constants: hallucination geometry (honeycomb, lattice, spiral, tunnel, cobweb, checker)
    that breathes and bends the picture.
  - Breathing Surfaces: swelling and shrinking areas plus crawling fine texture.
  - Double Vision: ghost copies that drift apart and back into focus.
  - Droste Spiral: endless recursive zoom (log-polar, seamless spiral with `arms`).
  - Afterimage: a simulation-state "retina" adapts over `memory` seconds; what disappears lingers
    in complementary colours.
  - Tunnel Vision: blurred, dark, fringed rim that pulses with the beat, a heartbeat or breathing.
  - Prism: spectral dispersion outwards, along shapes, sideways or in a spin.
  - Acid Contours: flowing contour lines and bands, or a thermal look.
  - Dolly Zoom (Vertigo): the middle keeps its size while the surroundings stretch.
  - Moiré: interference of two fine patterns, bent by the picture.
  - Mandala: flat kaleidoscope with fractal folds.
  - Oil Slick: thin-film iridescence.
  - Tracers: frozen, colour-shifted copies of moving things (history, 48 frames).

## ADR-049 macOS port — Accepted (planned 2026-12-10)

- **Request:** the owner wants a Mac version that works the same as on Windows ("同じ感じで").
- **Target:** macOS 14+ on Apple Silicon (arm64). Intel Macs are not a target.
- **GPU:** a native Metal backend, written in Objective-C++ files with no extra dependency.
  - Rejected: Vulkan through MoltenVK. It would add a second translation layer and still need
    Metal work for the window and the GUI.
  - This ADR is the concrete need that ADR-002 asked for before adding another GPU backend.
- **Shaders:** the HLSL library stays the only source.
  - The Mac path is HLSL -> DXC -> SPIR-V -> SPIRV-Cross -> MSL.
  - SPIRV-Cross (Apache-2.0) gets its own dependency entry when it is added.
  - Rejected: Apple's Metal Shader Converter. It is proprietary and not in vcpkg.
- **Where the work happens:** builds and tests run on GitHub Actions (ADR-052); the owner's Mac
  runs the built app. The Windows machine cannot build or run Apple tools.
- **Plan and mapping:** MAC_PORT.md. Each step builds, passes its tests and is checked in the
  app on the Mac. The Windows build must keep working.
- **Open:**
  - notarization (needs an Apple Developer account);
  - system-audio capture (ScreenCaptureKit, or a loopback driver the user installs);
  - Syphon output.

## ADR-050 Dependency: SPIRV-Cross for HLSL -> MSL — Accepted (2026-12-10)

- **What:** SPIRV-Cross from vcpkg (`spirv-cross`), linked statically into the engine.
  - **License:** Apache-2.0. The licence text ships in `licenses/spirv-cross.txt`.
  - **Size:** a few MB of static libraries at build time. Only the MSL translator code that
    the engine uses ends up in the exe.
- **Why:** MAC_PORT.md step 3. DXC already emits SPIR-V (`-spirv`). SPIRV-Cross turns that SPIR-V
  into Metal Shading Language, so the HLSL library stays the only shader source.
- **Built on Windows too:** the Windows tests translate every library shader, so a shader change
  that would break the Mac build fails on Windows.
- **Metal argument table:** fixed, see `engine/shader_cross.hpp`.
  - `b0` -> `buffer(0)`;
  - `t0`..`t7` -> `texture(0..7)`, and `t6` as a structured buffer -> `buffer(1)`;
  - `u0` -> `buffer(2)`;
  - `s0`, `s1` -> `sampler(0..1)`.
  - Any other register fails translation with a clear error.
- **Exceptions:** SPIRV-Cross reports errors with exceptions. They are caught inside
  `spirv_to_msl`, which runs on the shader worker thread, never on the render thread.

## ADR-051 macOS: DXC built from source — Accepted (2026-12-10)

- **What:** the DirectX Shader Compiler, built from source as `libdxcompiler.dylib` by
  `scripts/build_dxc.sh`.
  - **Version:** v1.8.2505, the release vcpkg's `directx-dxc` port uses on Windows (baseline
    2025.08.27), so both platforms compile the same HLSL the same way.
  - **License:** University of Illinois/NCSA Open Source License (DXC's `LICENSE.TXT`), the same
    as the `dxcompiler.dll` that the Windows package already ships.
  - **Size:** about 30 MB of dylib in the app bundle. The build takes about an hour on a 3-core
    machine, so CI caches it.
- **Why:** MAC_PORT.md step 3. vcpkg's `directx-dxc` port supports only Windows and Linux x64,
  and DXC publishes no macOS binaries.
- **Loading:** `engine/dxc.*` wraps DXC on both platforms. `dxc_load_win.cpp` uses
  `LoadLibrary`, `dxc_load_mac.cpp` uses `dlopen` (next to the executable, or in the app
  bundle's `Contents/Frameworks`). CMake finds the macOS build through `VJJJJ_DXC_DIR`.
- **Rejected:** the DXC in the Vulkan SDK. It is a different, newer release and a large
  download, and the SDK installer changes the system.

## ADR-052 macOS builds run on GitHub Actions — Accepted (2026-12-10)

- **Why:** the owner's Mac (macOS 26.1) cannot install Apple's build tools: Software Update
  offers no Command Line Tools for it, and the App Store Xcode needs a newer macOS. The owner
  chose not to update macOS and asked to build on GitHub Actions instead.
- **How:**
  - The repository `spacegal777/VJJJJ` holds the code; the port is on the `mac-port` branch.
  - `.github/workflows/macos.yml` builds and tests on a `macos-15` Apple Silicon runner, with a
    vcpkg pinned to the manifest baseline and a cached binary cache.
  - `.github/workflows/windows.yml` builds the same branch with MSVC and runs the CPU-only
    tests, so a shared-code change that breaks Windows fails there. GPU tests still run on the
    owner's Windows machine.
  - The owner's Mac downloads the built app and runs it; that is where it is checked in use.
- **Visibility:** the owner made the repository public (2026-12-10), because private
  repositories get only about 200 macOS runner minutes a month, too few for the port.
- **Changes ADR-049:** the work no longer happens in a session on the Mac with local tools.

## ADR-053 macOS package: VJJJJ.app with dynamic FFmpeg, ad-hoc signed — Accepted (2026-12-10)

- **What:** `scripts/package.sh` (MAC_PORT.md step 7) builds `VJJJJ-<version>-macos-arm64.zip`
  with `VJJJJ.app`, and `VJJJJ-<version>-ffmpeg-source-macos.zip` with the compiled FFmpeg tree.
  CI builds both and keeps them as workflow artifacts for 30 days.
- **FFmpeg linkage:** ADR-006 requires dynamic linking, but vcpkg's `arm64-osx` triplet builds
  every port static. The overlay triplet `triplets/arm64-osx-vjjjj.cmake` keeps everything static
  except FFmpeg. The bundle carries the FFmpeg dylibs and `libdxcompiler.dylib` in
  `Contents/Frameworks`; the executable's only load path is `@executable_path/../Frameworks`.
  The script refuses a GPL, non-free or version3 FFmpeg build, as on Windows.
- **Signing:** ad-hoc (`codesign -s -`). There is no Apple Developer account, so the app is not
  notarized; macOS asks the user to allow it once (DISTRIBUTION.md). Notarization stays an open
  question for the owner (MAC_PORT.md).
- **No new dependency.** The bundle uses only system tools (`sips`, `iconutil`, `codesign`,
  `ditto`).
- **Rejected:** a static FFmpeg in the app (breaks the LGPL relinking right, ADR-006); a CMake
  `MACOSX_BUNDLE` target (the bundle layout is a packaging concern, and the dev build stays a plain
  executable that tests and CI run directly).

## Open questions (consolidated)

- O-GPU-1 minimum GPU feature level
- O-SH-1 ISF / GLSL compatibility scope
- ~~O-VG-1 shader metadata syntax~~ → ADR-018
- O-UI-1 final UI toolkit (Qt 6 vs. ImGui-based vs. other)
- O-AU-1 WASAPI directly vs. miniaudio
- O-AU-2 ASIO support
- O-TEST-1 Catch2 vs. GoogleTest
- O-UI-2 Floating panels as OS windows (ImGui multi-viewports) — W-3
- O-FX-2 Optical flow source for flow distortion / real datamosh
- O-FX-4 Flash-guard thresholds (luminance only vs. red rule; defaults)
- O-FXP-1 Output FX inside the Output node vs. before it (depends on O-ARCH-4)
- O-LIC-1 Distribution model — partly resolved by ADR-029 (binary-only zip); price and final end-user terms still open
