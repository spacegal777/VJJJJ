# CLAUDE.md — VJJJJ project rules

VJJJJ is a unified real-time audiovisual creation + performance engine for Windows 11 (C++23,
Direct3D 12). Read README.md and ARCHITECTURE.md first.

## Current phase

Prototype (M0–M5) and audio analysis were implemented on 2026-11-19. The same day the owner said
phases may be ignored and everything may be built ("フェーズ無視で全部つくってOK"). Later
milestones therefore need no separate go-ahead, but every step must still build, pass the tests and
be checked in the running app. Do not install software outside the vcpkg manifest or change
system configuration without approval. Keep KNOWN_LIMITATIONS.md and ROADMAP.md current.

## Core principles

- One Document, one parameter system, one graph, one engine. Never create a separate
  representation of visual content for "performance" vs "editing".
- Live output continuity beats features. The render thread never waits on IO, compilation,
  decoding, encoding, or the control thread.
- Edits reach the renderer via: value fast path (Class A), snapshot recompile + frame-boundary
  swap (Class B), async resource jobs (Class C). See ARCHITECTURE.md §4.
- Nodes never read the wall clock; they use engine time (needed for deterministic offline render).

## Code rules

- C++23 on MSVC 14.44+. No C++20 modules. `/W4 /permissive- /utf-8`.
- No exceptions, no heap allocation, no locks, no logging-to-disk on render/audio hot paths.
  Use `std::expected` / error codes there. Per-frame scratch uses arena allocators.
- Audio callback: copy samples into a lock-free ring buffer and return. Nothing else.
- Layering: `core` <- `rhi`/`doc` <- engine modules <- `app` <- `shell`. Lower layers never include
  higher layers. The shell (UI) talks to `app` only via commands and read-only views; never
  include Qt/ImGui headers in engine modules.
- References between Document objects use `ObjectId`, never raw pointers or indices.
- Never silently drop user data: unknown node types and unknown JSON fields are preserved.
- No fake or placeholder implementations. If something is not implemented, it does not appear
  in the UI, or it fails loudly with a clear "not implemented" error and is listed in Known Limitations.
- No speculative abstractions (e.g. no Vulkan backend, no generic plugin ABI) until there is a
  concrete need recorded in TECHNICAL_DECISIONS.md.
- Add a dependency only with an ADR entry (license, size, why). FFmpeg must stay LGPL-only.

## Build

- **On macOS** (ADR-049): the Windows commands below do not apply. Follow MAC_PORT.md: step 1
  sets up the toolchain and adds `scripts/build.sh` and a `macos` preset; installing tools needs
  the owner's approval. The owner's Mac has no build tools: macOS builds, tests, a 15 s app run and
  `scripts/package.sh` (VJJJJ.app) run in `.github/workflows/macos.yml` (ADR-052, ADR-053).
  Platform code goes in `*_win.cpp` / `*_d3d12.*` and `*_mac.*` / `*_metal.*` files.
- **Do not use the `cmake` or `git` that are first on PATH** — they are devkitPro MSYS2 builds and
  break vcpkg. Always build through `scripts/build.ps1`, which uses the VS-bundled CMake/vcpkg,
  Git for Windows, and keeps vcpkg caches in `build/vcpkg-cache`.
- Build + test (Debug): `powershell -File scripts/build.ps1`
- Release (RelWithDebInfo): `powershell -File scripts/build.ps1 -Config release`
- Tests only: VS-bundled `ctest --preset debug` (or `release`)
- Dev shell: `build/msvc/bin/<Config>/vjjjj_dev.exe` — flags: `--run-seconds S --stats-out f.json`
  (timed verification run, exit code 0 ok / 2 loop error / 3 validation errors), `--warp`,
  `--no-session` (no last-session restore/autosave, ADR-042), `--no-debug-layer` (Debug default: on) / `--debug-layer` (Release default: off), `--gpu-validation`, `--no-vsync`, `--frames-in-flight N`, `--no-overlay`, `--no-shader-cache`
  (compiled shaders are cached in `%LOCALAPPDATA%\VJJJJ\shader-cache`; `VJJJJ_SHADER_CACHE_DIR`
  overrides the folder).
- vcpkg baseline is pinned to 2025.08.27 to match the VS-bundled vcpkg tool; do not bump it
  without also switching to a standalone vcpkg.

## Source layout

- `src/core` — L0: logging, assert, ObjectId, QPC clock, SPSC/MPMC queues, triple buffer
- `src/rhi` — L1: D3D12 device/fence/deferred release, swapchain, GPU timer
- `src/realtime` — L2: render thread loop, frame statistics
- `src/doc` — Document model, commands, snapshot undo history, JSON serialization
- `src/graph` — shader metadata and prelude, node registry, planner (pure CPU)
- `src/media` — FFmpeg video decoder (writes into GPU upload memory) and encoder
- `src/control` — MIDI, OSC, WASAPI loopback audio analysis, modulation evaluation
- `src/engine` — GpuContext (root signature, rings, pooled targets), ShaderLibrary (DXC worker,
  hot reload), GraphRuntime (runs the graph), Recorder
- `src/app` — Session (control thread) and App (per-frame orchestration, service thread)
- `src/shell/dev` — L4: window, Win32 input forwarding, file dialogs, Dear ImGui GUI (the only
  place ImGui/Win32 UI code may live):
  - `gui.cpp` — frame, menus and global keys
  - `workspace.cpp` — docking presets and layouts
  - `theme.*` — all colours and sizes
  - `panels/*.cpp` — one file per panel group
  - `gui_common.hpp` — shared helpers
- `shaders/builtin` — the standard node library (HLSL + metadata); `shaders/README.md` documents it
- `tests/` — Catch2 tests per module; GPU tests in `tests/rhi` and `tests/engine`

## Verifying changes in the running app

- `vjjjj_dev.exe` is a GUI-subsystem program: PowerShell does not wait for it — use
  `Start-Process -Wait -PassThru` (or bash/Python) to get the exit code. Logs also go to
  `%LOCALAPPDATA%\VJJJJ\vjjjj.log`.
- New effects: `shaders/builtin/fx_<name>.hlsl` with `#include "vj.hlsli"` and library metadata.
  The engine test "Every FX library effect renders..." runs them all.
- Automated GUI drivers must read or discard the app's stdout. An unread pipe blocks the render
  thread once its buffer fills, which looks like a stall.
- Set `VJJJJ_PRESET_DIR` for automated runs that save FX presets.
- Set `VJJJJ_THEME_DIR` to a scratch folder for automated runs that touch theme packs (the owner's
  packs live in `%LOCALAPPDATA%\VJJJJ\themes`).
- Set `VJJJJ_WORKSPACE_DIR` to a scratch folder for automated GUI runs, so the owner's saved
  layouts in `%LOCALAPPDATA%\VJJJJ\workspaces` are never changed by tests.
- Screenshots for verification: capture the VJJJJ window only (PrintWindow on class `VJJJJ.Dev`),
  never the whole screen — the owner's other windows may be in front.
- Timed run with stats: `vjjjj_dev.exe --run-seconds 15 --stats-out f.json` (exit 0 means no loop
  error and, in Debug, no D3D12 validation errors).
- Release builds run without the D3D12 debug layer unless `--debug-layer` is given; add it to
  Release timed runs that should count validation errors.
- Distribution zip: `powershell -File scripts/package.ps1` (see DISTRIBUTION.md).
- Live-edit stress: `vjjjj_dev.exe --edit-storm --run-seconds 30` (Release); compare
  `slow_intervals` with a run without `--edit-storm`.
- Recording: `--record out.mp4`.
- Showcase of most features: `vjjjj_dev.exe examples/showcase.vjjjj --play` (`--hide-gui` shows
  only the output; `--output 0` opens the projector window on monitor 0).
- Shader parameter names are macros: never reuse them as struct fields or locals in HLSL.

## Testing

- Every module has a test executable; tests run without the GUI. See TESTING.md.
- Bug fix = regression test first.
- GPU tests run with the D3D12 debug layer; validation errors fail the test.
- Performance claims require numbers from `bench/` (PERFORMANCE.md).

## UX & FX design (2026-11-23, Proposed — implement only after owner approval)

- Read UI_ARCHITECTURE.md, WORKSPACE_SYSTEM.md, FX_LIBRARY.md, FX_PROCESSING_PIPELINE.md and
  GLITCH_SEQUENCER.md before touching the GUI layout or adding effects.
- Effects are graph nodes. FX chains are computed graph paths. The glitch sequencer is a
  modulation source. Never build a parallel effect or control path.
- New effects go in `shaders/builtin` with library metadata (`category`, `tags`, `identity`, ...).
  Use hashed, seeded randomness only: no system RNG, no wall clock.
- Panels use the theme module for every colour and size (the owner will restyle the UI).
- GUI labels go through `tr()` (`trf()` for `std::format`, `panel_title()` for panel windows),
  with a Japanese entry in `src/shell/dev/i18n_ja.cpp`; the i18n test fails otherwise (ADR-041).
  Workspace presets list only panels that exist.
- Flash safety: the default is Warn. Never change pixels or document values silently.

## Documentation

- Decisions go into TECHNICAL_DECISIONS.md with a status (Proposed / Accepted / Open / Rejected).
  Never present an assumption as a decision.
- Each design doc keeps an "Open questions" section; resolve items by moving them into a decision.
- Keep a Known Limitations list current (to be created in M0 as `KNOWN_LIMITATIONS.md`).

## Workflow

- Small, verifiable milestones (ROADMAP.md). Build and test after each step.
- Prefer finishing a vertical slice over starting a new system.
- Communicate with the owner in Japanese; code, comments and docs in English.
