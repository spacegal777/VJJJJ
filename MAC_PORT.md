# macOS port plan (ADR-049)

Goal: the same VJJJJ on macOS. Same Document, graph, effects, panels, keys and project files.
Target: macOS 14+ on Apple Silicon (arm64). Intel is not a target (owner's Mac is Apple Silicon).

The work is done on the Mac, in a Claude Code session opened on a copy of this project
(owner's choice, 2026-12-10). Windows cannot build or run Apple tools, so nothing Mac-specific
can be verified on the Windows machine.

## Rules that do not change

- The CLAUDE.md core principles and code rules apply as written. Only the build commands
  and tool paths differ on macOS.
- Each step must build, pass the tests and be checked in the running app on the Mac.
- The Windows build must keep working. Shared code must not break MSVC `/W4 /permissive-`.
  Code that only exists on one platform lives in its own file. The rule is one backend per
  file, not `#ifdef` blocks scattered through shared files.
- No fake implementations. Anything the Mac build does not support yet stays out of the
  Mac UI, or fails loudly. Each such gap is listed in KNOWN_LIMITATIONS.md under "macOS".
- New dependencies need an ADR entry, as before. FFmpeg stays LGPL-only.

## What is Windows-specific today

About 27 files use D3D12 types directly. Most of the use is in these files:
- `engine/gpu_context.*`
- `engine/graph_runtime.cpp`
- `engine/shader_library.cpp`
- `engine/flash_guard.cpp`
- `rhi/*`
- `engine/recorder.cpp`
- `shell/dev/gui.cpp`
- `panels/clips.cpp`
- `panels/splash.cpp`

About 20 files include Windows system headers.

| Area | Windows (today) | macOS |
|---|---|---|
| GPU | D3D12, DXGI swap chain | Metal (Objective-C++ `.mm` files, no extra dependency), `CAMetalLayer` |
| Shaders | HLSL -> DXC -> DXIL | HLSL -> DXC -> SPIR-V -> SPIRV-Cross -> MSL -> `MTLLibrary` (worker thread; hot reload and cache stay) |
| GUI backend | imgui `dx12-binding` + Win32 | imgui `metal-binding` + `osx-binding` |
| Window, input, IME | Win32 | AppKit (`NSWindow`, `NSView`, `NSTextInputClient`) |
| File dialogs, reveal in folder | shell APIs | `NSOpenPanel`, `NSSavePanel`, `NSWorkspace` |
| Audio analysis input | WASAPI loopback | No system loopback on macOS. Use an input device (Core Audio) plus ScreenCaptureKit system-audio capture (needs the user's permission). |
| Music player output | WASAPI | Core Audio (`AudioUnit`) |
| MIDI | winmm | CoreMIDI |
| OSC | Winsock | BSD sockets |
| Text node | DirectWrite / D2D | CoreText + CoreGraphics |
| Thumbnails | WIC | ImageIO |
| Video decode and encode | FFmpeg (+ nvcodec) | FFmpeg with VideoToolbox (LGPL-compatible); no nvcodec |
| Clock | QPC | `mach_absolute_time` |
| Real-time threads | MMCSS (`avrt`) | thread QoS / Mach time-constraint policy |
| Data folders | `%LOCALAPPDATA%\VJJJJ` | `~/Library/Application Support/VJJJJ`, caches in `~/Library/Caches/VJJJJ` |
| Shortcuts | Ctrl | Cmd (the same actions; the key table maps Ctrl to Cmd) |
| Package | zip with exe | `VJJJJ.app` in a zip (ad-hoc signed) |

## Steps

Each step ends with: build, tests pass, check in the app, and the docs are updated.

1. **Toolchain on the Mac.**
   - Install Xcode (or the Command Line Tools), CMake and a standalone vcpkg. Each install
     needs the owner's approval, per CLAUDE.md.
   - Add a `macos` CMake preset and `scripts/build.sh`.
   - Build `core`, `doc`, `graph` and their tests with Apple clang.
   - Fix portable C++ issues in shared code, without breaking MSVC.
2. **Platform services split.**
   - Clock, logging paths, data folders, threads and file APIs go behind small per-platform
     files.
   - All CPU-only tests pass on macOS: doc, graph, control evaluation, serialization, i18n.
3. **Shader path.**
   - Done on Windows (2026-12-10, ADR-050):
     - `engine/shader_cross.*` does SPIR-V -> MSL through SPIRV-Cross, with the fixed Metal
       argument table.
     - `spirv_dxc_args()` gives the DXC flags.
     - `shader_entries()` lists the entry points per pipeline kind.
     - The test "Every library shader translates from HLSL to Metal Shading Language" passes for
       every file in `shaders/builtin` and `shaders/examples`.
   - Left for the Mac:
     - load `libdxcompiler.dylib` (vcpkg `directx-dxc` or a DXC build) with `dlopen`;
     - port `tests/engine/test_shader_cross.cpp`, which is Windows-only for now;
     - compile the MSL with `MTLDevice newLibraryWithSource` on the shader worker thread, and
       make this test also compile every result with Metal.
4. **Metal RHI and GpuContext.**
   - Device, queue, frames in flight, deferred release, pooled targets, upload rings and a GPU
     timer.
   - Graph runtime on Metal.
   - Run the engine tests, including "Every FX library effect renders...", with Metal API
     validation (`MTL_DEBUG_LAYER=1`). Validation errors fail the test.
5. **Dev shell on AppKit.**
   - Window, input, IME, file dialogs, ImGui Metal/OSX backends and the projector window on a
     second display.
   - All panels as on Windows.
   - Timed run: `--run-seconds`, `--stats-out`, exit codes.
6. **Control and media.** CoreMIDI, OSC, audio input and system-audio capture, the music
   player, the text node, thumbnails, and FFmpeg decode/encode with VideoToolbox.
7. **Package.**
   - `scripts/package.sh` builds `VJJJJ.app` with the shaders, examples and licences.
   - Ad-hoc code signing.
   - Update DISTRIBUTION.md.

## Progress (2026-12-10)

Builds run on GitHub Actions (ADR-052): `.github/workflows/macos.yml` builds, tests, runs the app
for 15 s and packages it; `windows.yml` checks that shared changes still build and pass on
Windows.

- Steps 1–3: done (toolchain on CI, platform services, DXC + SPIR-V -> MSL; ADR-050, ADR-051).
- Step 4: written. `rhi/*_metal`, `realtime/render_loop_metal.mm`, `engine/gpu_context_metal.mm`,
  `engine/shader_library_metal.mm`; the engine code and tests use the neutral GPU API, so the
  same tests run on both backends. Verified on Windows (D3D12 + WARP); Metal is verified by the
  macOS CI run.
- Step 5: written. `shell/dev/main_mac.mm` (AppKit window, CAMetalLayer view, input, IME,
  clipboard, Finder drops, projector window), `gui_gfx_metal.mm` (ImGui Metal renderer),
  `shell_services_mac.mm` (open/save panels, screens, Trash), `shell_platform_mac.mm` (fonts,
  built-in images). Shared: `main_common.*`, `gui_gfx_*` behind `Gui::gfx_*`.
- Step 6: written. CoreMIDI, OSC (BSD sockets), audio input (AudioQueue, default input device),
  the music player (AudioQueue output), cover art (ImageIO), the text node (CoreText),
  thumbnails and FFmpeg decode/encode (VideoToolbox H.264 when available). System-audio capture
  is not built (KNOWN_LIMITATIONS.md).
- Step 7: written. `scripts/package.sh`, the overlay triplet with dynamic FFmpeg, ad-hoc
  signing (ADR-053); CI uploads `VJJJJ-<version>-macos-arm64.zip`.

## Open questions

- Notarization needs an Apple Developer account. Without it, macOS Gatekeeper asks the user to
  allow the app the first time (right-click > Open). This needs the owner's decision.
- Is system-audio capture through ScreenCaptureKit acceptable, given the permission prompt?
  The alternative is to ask users to install a loopback driver such as BlackHole themselves.
- Do we need hardware NDI or Syphon output on macOS? Syphon is the macOS norm for sharing video
  between apps. It is not part of the first port.
