# VJJJJ

VJJJJ is a unified real-time audiovisual creation and performance environment for Windows 11.

It is not a video editor with a VJ mode, and not a clip player with generative add-ons. Creating
visuals and performing them share **one** project model, **one** parameter system, **one** visual
graph and **one** render engine. Anything you can build, you can edit, modulate and record while
the output keeps running.

## Status

**Prototype (M0–M5) implemented, plus audio analysis (M6), text (M7), GPU particles (M8),
timeline + automation recording (M9), 3D primitives (M10, partial), cues (M11, partial) and a
projector output window.**
In one running application you can:

- build a node graph of generators, effects and mixers (20 built-in shader nodes, including Marble,
  Marble Warp and Layer Mix, plus Clip Deck, Video/Image,
  Shader File and Output) and edit it while the output keeps running — add/remove/connect nodes,
  change parameters, bypass, undo/redo;
- load videos and images (FFmpeg) and composite them with generated graphics;
- write your own HLSL shader nodes and edit them live (background compile, hot reload; errors
  never stop the output) — see [shaders/README.md](shaders/README.md);
- drive any parameter with LFOs, random, audio (low/mid/high/level/beat from what the PC plays),
  MIDI (learn) and OSC (learn);
- record the output to MP4/MKV (NVENC H.264 when available);
- save and reopen projects (`.vjjjj`, JSON);
- send the program to a projector: Output menu → monitor (borderless full screen, paced by that
  monitor's refresh);
- animate any parameter on a beat-based timeline, or record live moves (MIDI/OSC/audio/GUI) into
  it with **Rec automation**;
- render text (DirectWrite, any installed font, Japanese included), GPU particles (compute shader,
  up to 1M) and 3D primitives (sphere, torus, cube, plane, cylinder, instanced grids, lighting,
  textured with any node's output);
- perform with clips like a VJ mixer (VDMX-style): the **Media Bin** keeps your clips in pages of
  thumbnails; clicking one, pressing its key (1–0, Q–P, A–;, Z–/ while the bin has focus) or its
  MIDI note / OSC address plays it on the target layer (cut, crossfade, through black or wipe, over
  N beats, optionally on the next beat/bar). The **Layers** window shows every layer live, with
  opacity, blend mode, A/B side and transition; layers are composited by the Layer Mix node with an
  A/B crossfader. Drop video files from Explorer onto the bin to add them;
- add effects from a library of 59: flashes and strobes, film grain, TV static, halftone,
  RGB split, tears, block glitch, datamosh, stutter, infinite tunnel, 3D kaleidoscope, lens and
  camera shake, a real-3D point cloud (Luma Extrude), liquid/acid warps, psychedelic trails,
  colour cycling, fractal zoom, VHS, CRT, edges, bloom, mirrors and more. Chains per layer or on the
  program, presets, randomise;
- grow living pictures: reaction diffusion, fluid, water ripples and melting simulated in real time,
  started from the mouse pointer over the Program view ("Follow the pointer" on any position);
  analog video looks (a camera-on-monitor feedback loop, NTSC composite, colorizer, sync loss,
  oscilloscope), classic video-mixer effects (bit paint, multi picture, field), PC-88 and PC-98
  style screens, drug-movie looks (hallucination geometry, breathing surfaces, double vision,
  afterimages, tunnel vision, Droste spirals, tracers, mandalas, prisms and more), and 30 wipe patterns for the Wipe node, clip transitions and the crossfader;
- play **Signal Maze**, a first-person maze game whose walls show your live program and whose
  enemies move on the beat;
- play the show from the computer keyboard: put any effect on a key (right-click it in the FX Browser),
  learn any key for parameters, cues (also "only while
  held"), clips and sequencer lanes; see them on the **Keyboard** panel; **perform mode** (Ctrl+P);
  song structure (intro, build-up, drop) in the **Sections** panel, moved with Space / Backspace;
- play music files (mp3, wav, flac, ogg, m4a) from the **Music** panel: a playlist saved with the
  project, a spinning record with the cover art; the audio analysis follows what plays;
- fire effects in time with the music from the **Glitch Sequencer** (probability, ratchets, swing,
  random-target lanes, MIDI and audio-onset hits);
- see the flash rate of the output at all times; optionally limit fast flashing (photosensitivity);
- set the tempo freely in the menu bar (drag/type BPM, tap or T key, half/double, nudge, resync);
- store cues (parameter "scenes") and launch them from the Cues panel, keys 1–9, a MIDI note or an
  OSC address: the change starts on the next beat/bar and fades over a set number of beats.

The application starts without a console window (logs go to the Log panel and
`%LOCALAPPDATA%\VJJJJ\vjjjj.log`). Japanese text can be typed with the IME.

Try it: `vjjjj_dev.exe examples/showcase.vjjjj --play`.

Not implemented yet: Spout/NDI, camera input, model import (glTF), plugin API,
offline render, hardware video decode. See [ROADMAP.md](ROADMAP.md) and
[KNOWN_LIMITATIONS.md](KNOWN_LIMITATIONS.md).

## Using the dev shell

| Action | How |
|---|---|
| Add a node | Right-click the Graph background |
| Connect | Drag from `out >` to an input; dropping onto a used input replaces its link |
| Delete | Select a node or link, press Delete |
| Edit parameters | Select a node, use the Inspector; right-click a parameter for MIDI/OSC learn or mapping |
| Modulators | Modulators panel → Add (LFO, Random, MIDI, OSC, Audio), then map from a parameter's menu |
| Undo / redo / save | Ctrl+Z / Ctrl+Y / Ctrl+S |
| Hide GUI / fullscreen | Tab / F11 (use both on the projector monitor for the show) |
| Record | Record menu (the file is finalised when you stop) |
| Tap tempo | Monitor → Tempo / Audio → Tap |
| Timeline | Right-click a parameter → Add to timeline; double-click a lane to add keys, drag keys, right-click to delete |
| Record automation | Timeline → Rec automation + Play: mapped and touched parameters are written as keys |
| Projector | Output menu → choose a monitor; Output → Close output window |
| Add node | Shift+A (search) or right-click the graph background |
| Insert into a link | Drag an unconnected node onto a link (it turns orange), release |
| Connect / cut | Alt + right-drag from one node to another; Ctrl + right-drag across links to cut them; F connects the selection left to right |
| Copy / paste / duplicate | Ctrl+C / Ctrl+V (at the mouse, also between projects), Shift+D or Ctrl+D; text fields copy and paste Japanese text |
| Delete / dissolve / bypass | X or Delete; Ctrl+X removes a node and reconnects around it; M bypasses |
| Fine adjustment | Drag a number field; hold Shift for 10x finer, Shift+Alt for 100x; click (or Ctrl+click) to type a value |
| Pan / zoom graph | Middle-drag / mouse wheel (View → Shortcuts lists everything) |
| Workspaces | F1 LIVE, F2 CREATION, F3 FX LAB, F4 NODE (buttons in the menu bar); panels dock side by side — drag a panel's tab to move it; Workspace → Save workspace as / Reset workspace; layouts are kept per user |
| Effects | FX Browser: search or pick a category (Flash, Grain, Glitch, 3D Space, Psychedelic, Retro, Time, Composite); double-click adds to the FX Chain target, drag onto a layer or the Program panel; star = favourite. FX Chain: on/off, reorder (^ v or drag), ? = randomise, x = remove, parameters inline, Save as preset |
| Glitch Sequencer | + Sequencer; click steps, right-click a step for probability / velocity / ratchet; drop an effect from the FX Browser onto a lane; right-click a lane for gate / pool (random target) / trigger, envelope and live MIDI or audio-onset hits |
| Flash guard | Menu bar shows flashes per second of the program output (amber over 3/s, red over the limit); Project settings → Flash guard: Off / Warn / Limit |
| Media Bin | + Files (or drop files, or click an empty cell); click a clip to play it on the target layer; drag a clip onto another cell to move it, or onto a layer to play it there; right-click: play on another layer, MIDI learn, OSC address, remove; tabs = pages (+ adds, right-click renames) |
| Layers | Click a layer to make it the Media Bin target; live preview, opacity, blend, A/B side, transition + length in beats, launch Now/Beat/Bar; + Layer adds one |
| Tempo | Menu bar: drag or click the BPM field, Tap (or T), /2, x2, hold < or > to nudge, Sync = next bar starts now |
| Cues | Cues → Store cue (all nodes) or Store selected node; click a cue or press 1–9 to launch; right-click to edit fade, launch quantise, MIDI note (Learn) and OSC address |
| Log | View → Log (a red "error(s)" item appears in the menu bar when something failed) |

Every technical choice in these documents is marked either **Proposed** (a recommendation awaiting
approval) or **Open** (unresolved). Nothing is marked "Decided" until the project owner approves it.

## Document map

| Document | Contents |
|---|---|
| [ARCHITECTURE.md](ARCHITECTURE.md) | System overview, layering, unified data model, edit propagation, threads |
| [MAC_PORT.md](MAC_PORT.md) | macOS port plan: platform mapping and steps (ADR-049) |
| [MODULES.md](MODULES.md) | The twelve engine modules: responsibility, boundaries, dependencies |
| [REALTIME_ENGINE.md](REALTIME_ENGINE.md) | Frame loop, scheduling, threads, GPU resources, overload handling |
| [VISUAL_GRAPH.md](VISUAL_GRAPH.md) | Node graph model, evaluation, live modification, render graph compilation |
| [MODULATION_SYSTEM.md](MODULATION_SYSTEM.md) | Unified parameters, modulators, MIDI/OSC/audio mapping |
| [PROJECT_FORMAT.md](PROJECT_FORMAT.md) | On-disk format, IDs, versioning, migration |
| [PLUGIN_SYSTEM.md](PLUGIN_SYSTEM.md) | Staged extension strategy (shader plugins first, native later) |
| [TECHNICAL_DECISIONS.md](TECHNICAL_DECISIONS.md) | Technology evaluation and decision records |
| [PERFORMANCE.md](PERFORMANCE.md) | Targets, budgets, benchmarking methodology |
| [TESTING.md](TESTING.md) | Test strategy, layers, GPU testing, soak tests |
| [ROADMAP.md](ROADMAP.md) | Milestones, acceptance criteria, dependencies, risks |
| [CLAUDE.md](CLAUDE.md) | Persistent rules and conventions for development |

## Target environment

- Windows 11 (x64)
- Reference machine: Intel Core i7-13700KF, NVIDIA GeForce RTX 4070 Ti (12 GB), 32 GB RAM
- The architecture must scale to other DirectX 12 capable GPUs (NVIDIA, AMD, Intel).

## Building

Requirements: Visual Studio 2022 (17.14+) with the C++ desktop workload, Git for Windows,
Windows SDK 10.0.26100. Optional: Windows "Graphics Tools" feature for the D3D12 debug layer.

```powershell
powershell -File scripts/build.ps1                 # configure, build Debug, run tests
powershell -File scripts/build.ps1 -Config release # RelWithDebInfo
build\msvc\bin\Debug\vjjjj_dev.exe                 # dev window
build\msvc\bin\Debug\vjjjj_dev.exe my_set.vjjjj         # open a project
build\msvc\bin\Debug\vjjjj_dev.exe --run-seconds 60 --stats-out stats.json   # timed verification run
build\msvc\bin\RelWithDebInfo\vjjjj_dev.exe --edit-storm --run-seconds 30   # live-edit stress test
```

The first configure downloads and builds dependencies through vcpkg (FFmpeg takes several minutes).
All flags: `--warp --no-debug-layer --gpu-validation --no-vsync --no-audio --no-midi
--frames-in-flight N --shaders DIR --record out.mp4 --edit-storm --run-seconds S --stats-out file.json
--output MONITOR_INDEX --play --hide-gui`.
