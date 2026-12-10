# Known Limitations

Current state: **prototype (M0–M5) + audio analysis, timeline, text, GPU particles, 3D primitives,
cues and a projector output window**, 2026-11-19. Listed so nothing is
mistaken for working. See ROADMAP.md for what is planned next.

## Not implemented yet (no UI, no placeholder)

- macOS: the app runs on Windows 11 only. A macOS port is planned (ADR-049, MAC_PORT.md); it is
  built and tested on the owner's Mac, not on the Windows machine
- Timeline: no event tracks (clip launch/cues), no per-key interpolation editing in the GUI (new
  keys are smooth, recorded keys linear), no zoom/scroll of the timeline view, one timeline per project
- Vector paths and masks beyond the shader-based Mask node (M7)
- 3D: only procedural primitives — no scene hierarchy, camera/light objects, model import (glTF),
  shadows or PBR materials (M10)
- User-written compute shaders: the "particles" and "mesh" pipelines are available to shader files
  but undocumented beyond shaders/README.md and not hot-reload tested for compute errors
- Clip decks play video/image files only (no generator or sub-graph clips), with up to 6 layers per
  Layer Mix. Switching opens the file when triggered (heavy codecs take a moment before the
  transition starts; the old clip keeps playing meanwhile). No per-clip settings (speed, in/out
  points, cue points), no BPM-synced clip playback, no audio. Thumbnails are static (no hover
  scrubbing), at most 264 per session; drag-and-drop from Explorer and the multi-file dialog were not
  exercised automatically.
- Media bin: no folder import or search, no "eject" of a layer, no per-slot trigger mode (always
  retrigger), slots cannot be dragged between pages, layer previews are limited to 8 layers. Slot
  keys work only while the Media Bin window has focus; a deck's clip list keeps every file played on
  it (it is not trimmed automatically).
- Cues: no crossfade curve choice (always smoothstep), no per-parameter timing, no cue list
  "Go next" button or cue stack; a cue launch has no effect on parameters a Replace-mode mapping
  drives or a playing timeline track overrides; editing a parameter by hand during its fade is
  hidden until the fade ends and is then overwritten by the recall.
- Spout2, NDI, camera input (rest of M6)
- Offline (non-real-time) rendering, image sequences, render queue (M12)
- Native plugin API (Stage 3) — user HLSL shader files are the extension mechanism today
- Subgraphs / components / presets
- GLSL / ISF shader import
- Projector output: one output window; switching monitors needs Close then open; no edge
  blending, mapping/warping or multiple outputs with different content. While it is open the GUI
  window presents without vsync (it may tear) and the loop runs at the projector's rate.

## Engine

- **Device removal (TDR / driver reset) is not recovered.** The render loop stops with exit code 2.
- Graph planning and texture creation run on the render thread (ARCHITECTURE.md §4 says the
  control thread). Measured: 288 structural edits in 30 s produce no extra slow frames at 240 Hz,
  so moving it is deferred until a larger graph shows a cost.
- The whole document is copied on every edit (copy-on-write snapshots). Fine for hundreds of nodes;
  very large projects would need structural sharing (O-PF-2).
- `std::atomic<std::shared_ptr>` (MSVC: a short internal spin lock) is used for snapshot hand-off.
- Parameter resolution uses `std::map`/`unordered_map` and may allocate on the render thread when
  the set of nodes or mappings changes. Steady-state frames reuse capacity.
- Internal colour is "sRGB-encoded values in RGBA16F" (no linear-light pipeline, no HDR output).
- A user shader with an endless loop can trigger a GPU timeout (TDR) → see first point.
- Window resizes drain the GPU (`wait_idle`) and cause 1–3 slow frames.
- One direct queue only (no async copy/compute queues). Video uploads are recorded on it.

## Text

- Text is rasterised at canvas resolution on a worker thread when text/font/size/style change; the
  new image appears a frame or two later (the old one stays until then). Position/scale/rotation
  and colour are GPU parameters and animate freely.
- Unknown font names fall back to the system default (DirectWrite behaviour), no error is shown.

## Tempo

- BPM is set manually (drag, type, tap, half/double). Nudge changes the beat clock by ±8% while
  held. No automatic BPM detection, no MIDI clock or Ableton Link.

## Media

- Video decoding is CPU (FFmpeg, multi-threaded) + colour conversion to RGBA8 written straight into
  D3D12 upload memory. No hardware decode (NVDEC/D3D12VA) yet: 4K H.264/HEVC may not keep up.
  HAP, ProRes and intra-frame codecs are recommended for VJ clips.
- Playback speed must be >= 0 (no reverse). Seeking/scrubbing UI does not exist; loop restarts
  from the beginning.
- Audio tracks in video files are ignored.
- Recording: video only (no audio track yet). NVENC H.264 is used when available, then HEVC NVENC,
  AMF, QSV, and finally FFmpeg's MPEG-4 Part 2 encoder (lower quality). The canvas is read back to
  CPU memory (≈8 MB per 1080p frame) before encoding; a zero-copy NVENC path is future work.
- FFmpeg is built LGPL-only (no x264/x265). See TECHNICAL_DECISIONS.md ADR-006.

## Control

- MIDI input only (WinMM, all devices opened). No MIDI output/feedback, no MIDI clock, no
  14-bit CC, no soft takeover, no controller profiles.
- OSC input only, UDP, first argument per address; 512 distinct addresses max.
- Audio analysis uses WASAPI loopback of the default output device only (what the PC plays).
  Microphone/line input selection is not implemented. Beat detection is a simple low-band onset
  detector; BPM is set manually or by Tap, not detected.
- No smoothing option on mappings yet; no expression language.

## Dev GUI

- Dear ImGui runs on the render thread; Win32 input is forwarded through a lock-free queue.
  Japanese input uses the system IME (enabled only while a text field is active; the composition
  window is placed at the text cursor and drawn by Windows, not inline in ImGui). The GUI font only
  contains ImGui's Japanese range (common kanji); rarer characters show as "?" in the GUI (text
  nodes render them correctly through DirectWrite). Ctrl+V paste is untested. No cursor shape changes.
- Node layout in the editor is saved in the project; GUI panel layout is not saved.
- Number fields: Shift / Shift+Alt fine adjustment and click-to-type verified by building and
  showing the fields; drag behaviour with modifiers not exercised by an automated test. Integer,
  colour and enum parameters have no fine mode. Phases of integrated speeds restart from 0 when a
  project is reopened (they are runtime state, not saved).
- Node editor: drop-on-link insert only for nodes without any links and when dragging a single
  node; links are hit-tested against an approximation of the drawn curve. Copy/paste copies nodes
  and the links among them, not their modulator mappings, timeline tracks or cue values. No node
  frames/groups, reroute points, "grab" (G) mode or Ctrl+Shift+click viewer. The right-button gestures
  and keyboard operations were verified by tests of their document commands; drag-insert and menu
  paste were also exercised in the running app.
- Logo and loading screen (BR-1):
  - The loading screen starts with the first GUI frame. The moment before it (window creation,
    D3D12 device start-up) shows an empty window.
  - The "VJJJJ" title on the loading screen is the GUI font scaled up, not a designed wordmark.
  - The icon and the embedded logo are generated by `scripts/make_logo.py <image>` (Python with
    Pillow, a developer tool only, not a build dependency). Re-run it after changing the logo.
- Posterize Time:
  - The held picture is this node's own last output. With "amount" below 1 the held picture is
    already a mix, so partial amounts look like a soft echo rather than a clean hold.
- Collect Media (ADR-039):
  - It runs only from the File menu. Imports are not copied automatically.
  - It does not collect shader files or fonts.
  - Copies are not checked by content: a file in `<project>_media` with the same name and size is
    taken as the same file.
  - After a cancel, the files copied so far are used and the rest keep their original paths.
  - The "save first" route for an untitled project goes through the Windows save dialog, which the
    automated GUI check did not drive. That route was tested only through its parts.
- Beat Barrage (ADR-040):
  - No sound effects, no saved high score (per session only), no gamepad, and one boss with four
    patterns that loop harder.
  - Ctrl+Z (undo) does not work from the keyboard while the game has focus; use the Edit menu.
  - Up to 2048 bullets; when full, waves are thinner.
  - The boss sprite is a 128 px grid. In a small tab it is drawn smaller than its grid, so it looks
    smooth rather than blocky; bullets and the ship stay blocky at any size. To change the boss,
    re-run `scripts/make_boss.py` (Python with Pillow, a developer tool only).
- GUI language (ADR-041):
  - Only English and Japanese.
  - Effect, node and parameter names (shader metadata), log messages, the Shortcuts list, the
    names of the Theme panel's colour and size entries, and some composed labels (combo item
    lists, status texts built with `std::format`) are still English.
  - The table is compiled in. There is no language pack file to edit.
- Effects on keys (ADR-045): while an effect is partly on (during a key's in / out fade) it costs one
  extra full-screen pass. The on/off amount of a feedback effect (Trails, Echo ...) only fades its
  output; the effect keeps running while off.
- Simulation effects and the pointer (ADR-046):
  - The pointer modulator only follows the mouse over the Program panel image, or over the window
    while the GUI is hidden. The projector window does not report the pointer.
  - A simulation effect at most runs 48 steps per frame; at low frame rates with high `steps` it
    runs slower than engine time. Its state is not saved with the project and starts empty.
  - Simulation effects freeze while their on/off amount is 0 or they are bypassed.
  - Multi Picture shows at most 64 frames of history.
  - The Z10000-style set follows publicly described features of that mixer family; it is not a
    bit-exact emulation.
- PC-98 Style uses fixed 16-colour palettes; it does not pick the best 16 colours for each picture
  (ADR-048). Afterimage, like the other simulation effects, freezes while it is off.
- Signal Maze (ADR-047): no sound effects, no saved high score, no mouse look; the walls show the
  program at Program-panel resolution.
- Keyboard control and sections (ADR-044):
  - Keys are named after a US layout. On a JIS keyboard some punctuation keys show under another
    name (for example `@` appears as "`"), and keys such as 半角/全角, 変換 and ろ cannot be bound.
  - Shift+key is not a separate binding. Pressing Ctrl or Alt counts as releasing every key.
  - A key acts one frame after it is pressed (the shell reports keys at the end of a frame).
  - Perform mode, toggle states and which section is playing are not saved.
  - Sections assume 4/4 (a bar is 4 beats).
  - A section recalls a whole look (a cue). Going back from a build-up needs a section whose look
    resets what the build changed; "+ Drop" captures the current look for that.
  - Momentary cues interpolate integer parameters like normal cues (enums and switches snap at the
    middle of the fade).
  - Ctrl+P was checked through the menu badge and the panel button; the automated GUI driver cannot
    hold Ctrl.
- Music panel (ADR-043):
  - Playback is on the default output device only; there is no device choice.
  - The analysis hears everything the PC plays (loopback), not just the track.
  - The tempo is not taken from the track (BPM is still set by hand or Tap).
  - No crossfade or gapless playback.
  - The playing track and position are not saved, only the playlist.
  - The music is not in recordings (recordings have no audio track).
  - DRM-protected files cannot be played.
- Last session (ADR-042):
  - Restore happens only when VJJJJ starts without a project argument. There is no "recent
    projects" list yet.
  - The undo history is not restored.
  - A crash loses at most about 10 s of edits.
- Themes (UI-T):
  - Only colours, sizes and fonts can be changed. There are no image skins or icon sets.
  - A font change rebuilds the font atlas on the render thread and drains the GPU once. Measured:
    one 44 ms frame, which the projector output also shows. Colour and size edits are free.
  - Theme files are read on the render thread when a pack is loaded, switched or reloaded, and
    the Windows fonts folder is listed the first time a font list opens (as FX presets are).
    Writes go through the window thread.
  - Fonts use their first face only (a .ttc collection always gives face 0). Only the Japanese
    glyph range is merged for CJK; other scripts need a UI font that contains them.
  - Pack files changed by hand are picked up with Reload, not by watching the folder.
- The MIDI device list in the Monitor is read under a mutex every ~0.5 s (render thread).
- Undo covers document edits; node moves are deliberately not undo steps.

## Application shell

- The executable has no console window (Windows subsystem). PowerShell/cmd return immediately after
  starting it; use `Start-Process -Wait` for scripted runs. Logs: View → Log and
  `%LOCALAPPDATA%\VJJJJ\vjjjj.log` (overwritten each start; no rotation).
- The executable is still named `vjjjj_dev.exe`; there is no installer, Start-menu entry or file
  association for `.vjjjj` yet.

## macOS (MAC_PORT.md, ADR-049 to ADR-053)

- Builds run only on GitHub Actions (ADR-052); the owner's Mac runs the downloaded app.
- Audio analysis listens to the default input device (microphone or an interface), which asks
  for microphone permission. System-audio capture (what WASAPI loopback does on Windows) is not
  built; a loopback driver such as BlackHole can be chosen as the input in System Settings.
- The stats report's `missed_refreshes_dxgi` is always 0: Metal has no DXGI frame statistics.
- GPU time is measured per frame (command buffer), not per pass.
- Every pass is its own Metal encoder; nothing is merged yet.
- IME: the input method shows the composition in its own window; committed text goes to the
  focused field.
- Command and Control both act as the GUI's Ctrl (Cmd+Z, Cmd+S...). Menu labels still say Ctrl.
- The projector window picks its screen by position and name from the Output menu.
- Recording uses VideoToolbox H.264 when FFmpeg offers it, otherwise MPEG-4 Part 2.
- Fonts: the Japanese fallback is Hiragino; Windows font names in a theme pack do not resolve.
- The app is ad-hoc signed and not notarized (DISTRIBUTION.md).

## Build / environment

- Windows: MSVC (Visual Studio 2022 generator). macOS: Apple clang on GitHub Actions (see macOS above).
- vcpkg baseline is pinned to `2025.08.27` to match the vcpkg tool bundled with VS 17.14.
- `scripts/build.ps1` must be used: it puts Git for Windows and the VS-bundled CMake ahead of the
  devkitPro MSYS2 tools on PATH and keeps vcpkg caches in `build/`.
- PresentMon has not been run; frame-pacing numbers come from the internal statistics.
- Distribution (ADR-029):
  - The zip is not code-signed, so SmartScreen warns on first start.
  - There is no installer and no auto-update.
  - It has not been tested on a PC without Visual Studio.
  - `packaging/LICENSE.txt` is a draft awaiting owner review.
- Workspaces (W-1):
  - Panels can float only inside the main window; they cannot become OS windows on another
    monitor (W-3).
  - The 3D SPACE preset does not exist yet; F5 does nothing.
  - A panel opened from the View menu is placed by a fixed list of related panels. It may land
    in a small pane; drag it elsewhere if needed (the layout is saved).
  - A layout with no dock nodes at all is treated as broken and replaced by the preset. A
    deliberately all-floating layout cannot be saved.
  - Layouts are stored for the current window size and scale proportionally; there are no
    per-monitor-setup layouts.
  - Dropping a panel on the centre target of another still makes a tab group (ImGui's choice).
- FX library (FX-1):
  - The disk shader cache stores DXIL only. Pipeline state objects are still created at every
    start, and the cache folder is never pruned (each edited shader version adds a small file).
  - Effects have no preview thumbnails in the FX Browser.
  - FX chain copy / paste goes through the system clipboard as node JSON. Pasted effects get
    their own copies of mapped macros and LFOs (as presets do). Pasting into the middle of a
    chain from a layer's menu is not offered (the FX Chain row menu can).
  - Solo remembers the bypass states of one chain at a time, in the GUI only. Closing the app
    while soloed leaves the other effects bypassed in the project.
  - Source FX (per clip) and Group FX are not built.
  - Pass fusion and resolution scaling are not built (ADR-034 degradation part).
  - History effects (Slit Scan, Time Displace, Echo / Delay):
    - Each node keeps its own ring (about 33 to 75 MB at 1080p). Rings are not shared between
      nodes and do not appear in the Monitor panel or a memory budget.
    - The ring is created on first use, on the render thread. This gave one slow frame (7 ms)
      in the benchmark.
    - Past frames are stored at reduced resolution (0.4 to 0.5) in 8 bits, so older parts look
      softer than the present.
    - Frames are recorded 60 times per second of engine time. Above 60 fps, ages are in steps of
      1/60 s.
  - Pixel Sort sorts lines in pieces of at most 2048 pixels, so at 4K a run cannot cross the
    middle of a row. The sort key has 10 bits.
  - Luma Extrude's point cloud uses one quad per grid cell (max 256 x 256).
- Flash guard:
  - It measures mean luminance only. There is no saturated-red rule, and it cannot see patterned
    flashing (stripes, checkerboards).
  - Limit mode smooths the whole program output; it does not single out the flashing region.
  - There is one program output, so the guard is not per-projector.
- Clean up graph (Shift+C):
  - Columns follow the data flow only. There are no frames or groups, and dead-end nodes are
    placed by their inputs.
  - Long links that skip columns are not routed around nodes, so a link may pass behind one.
  - Node sizes are those measured on screen; a node whose content changes size later can
    overlap its neighbour until the next clean-up.
- Glitch sequencer:
  - Patterns switch by click or by a learned MIDI note (immediately). There is no switch on the
    next bar, and no OSC.
  - There is no .vjseq export or import, and no per-step parameter locks.
  - Probability and velocity are edited in a right-click popup, not by painting.
  - Only effects with a known intensity parameter can be dropped onto a lane. Others are mapped
    from the Inspector (right-click a parameter, then "Drive from sequencer lane").
- Modulation (MOD-2):
  - Chain presets (.vjfx) store the macros and other modulators mapped onto their effects. A
    preset always brings new copies (one more "Macro 1" per insert); copy and paste shares them.
  - The 8 audio bands are the mean of 4 of the 32 analysis bands, with the same fixed gain; there
    is no per-band gain or auto-level.
  - Mapping `min` / `max` modes are not implemented (replace, add and multiply are).
  - Smoothing is set in milliseconds only, not in beats.
