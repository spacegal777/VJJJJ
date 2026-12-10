# Roadmap

Status: **Proposed.** Implementation begins only after explicit approval of this blueprint.
Durations are rough single-developer-with-AI-assistance estimates and will be revised after M0.

## Prototype goal

Prove the central concept: **create and perform visuals inside one real-time environment.**
The prototype (M0–M5) must demonstrate all ten points of the brief:

| # | Capability | Milestone |
|---|---|---|
| 1 | Load a video | M2 |
| 2 | Decode and display it | M2 |
| 3 | Generate graphics internally | M1 |
| 4 | Create and connect nodes | M1 |
| 5 | Composite generated graphics with video | M2 |
| 6 | Apply GPU effects | M1/M2 |
| 7 | Edit parameters during playback | M1 |
| 8 | Control parameters via a live control mechanism (MIDI + LFO) | M3 |
| 9 | Record the output | M4 |
| 10 | Save and reopen the project | M5 |

## M0 — Foundation — **implemented 2026-11-19**

Verification on the reference machine (240 Hz display, internal stats; PresentMon not yet run):
- Build from clean with `scripts/build.ps1`: OK, zero warnings. 11/11 tests pass (incl. WARP and
  RTX 4070 Ti offscreen clear with debug layer, 0 validation errors).
- 10-min Release run: 143,963 frames; interval p50 4.167 / p99 4.218 / p99.9 4.307 ms
  (refresh 4.167 ms) → p99.9 within +0.14 ms, inside the ±0.5 ms target.
  10 slow intervals (> 1.5× refresh): 2 at startup, 8 mid-run (max 19.7 ms, CPU-side). The window
  was resized during the run (1600×900 → 1920×1009), which accounts for at least one; the rest are
  not yet attributed (desktop not isolated). Needs a PresentMon + Tracy run to confirm.
- Debug-layer runs with repeated live window resizes: 0 validation errors.

Original plan (~1–2 weeks):

Scope: repository + git, CMake presets, vcpkg manifest, `core` library (logging, asserts, IDs,
clocks, SPSC/MPSC queues, triple buffer), `rhi` (device, swapchain, frame loop with fences, deferred
release, GPU timestamps), dev window with Dear ImGui showing frame stats; test executable.

Acceptance:
- Clean build from a fresh clone with one preset command.
- Window clears to an animated colour at display refresh; frame stats overlay shows CPU/GPU time.
- PresentMon 10-min run meets jitter target for the idle case.
- D3D12 debug layer: zero errors. Unit tests for queues pass, including a stress test.

## M1–M5 — **implemented 2026-11-19** (owner asked to build without phase gates)

Verified on the reference machine (240 Hz display):
- 38 automated tests pass (Debug, D3D12 debug layer on), including GPU tests: every built-in shader
  compiles; a graph renders and is read back with the expected colour; bypass; feedback state
  survives unrelated structural edits; hot reload keeps the last good shader on a syntax error and
  swaps in the fix; control-thread save → undo → reopen; OSC/MIDI/LFO/mapping/FFT/onset tests.
- Edit storm (Release, `--edit-storm`, 30 s, 288 structural and parameter edits at 100 ms
  intervals): 1–2 slow intervals per run, versus 3 in a baseline run without edits; p99.9 4.27 ms
  at a 4.167 ms refresh. Before render-target pooling the same test showed 18 slow intervals.
- Recording: 6 s at 1080p60 via h264_nvenc, 350 frames, 0 dropped; the file plays back as a video
  node in VJJJJ itself (decode → kaleidoscope → blend with a shape → glitch → output).
- Projects with unknown node types and unknown fields load, and those are preserved on save.
- Debug runs: 0 D3D12 validation errors and warnings.

Prototype items 1–10 are covered; item 8 is MIDI + OSC + LFO + audio. Deviations from the plan are
in KNOWN_LIMITATIONS.md (for example, graph planning runs on the render thread).

## Beyond the prototype — implemented 2026-11-19 (second pass)

| Item | Status |
|---|---|
| Projector output window (second swapchain, paced by the projector's vsync) | done |
| M9 Timeline: beat-based keyframe tracks (smooth/linear/step), loop, scrub; automation recording of mapped and touched parameters (punch-in, one undo step per pass) | done |
| M7 Text node (DirectWrite/Direct2D off-thread, any font, colour/position/scale/rotation on the GPU) | done; vector paths/masks not yet |
| M8 GPU particles (compute simulation, curl-noise turbulence, emitters incl. emit-from-texture, audio react) | done; general compute-shader nodes for users not yet |
| M10 3D: procedural primitives with depth, lighting, instancing, twist/displacement, wireframe, texture input | partial: no scene hierarchy, cameras/lights as objects, or mesh import |

Verification: 43 automated tests pass (new: timeline evaluation/override/recording/serialization,
text rasterizer, GPU particles, 3D depth render, text node render). Showcase project
(`examples/showcase.vjjjj`: 131k particles + textured torus + Japanese text + feedback + 2
timeline tracks) in Release: GPU ≤ 0.9 ms at 1080p, 1 slow interval in 20 s (start-up);
edit storm unchanged (1 slow interval in 289 edits); projector window opened in a Debug run with 0
D3D12 validation errors.

## Third pass — implemented 2026-11-19

| Item | Status |
|---|---|
| Application shell: no console window, app icon and version info, log file + Log panel, start-up errors in a message box | done |
| Japanese IME input in the GUI | done (system IME window) |
| M11 Cues: store parameter scenes, launch quantised to beat/bar with a fade in beats, keys 1–9, MIDI note (learn) and OSC triggers, one undo step per recall | done; decks/clips not yet |

Verification: 51 automated tests (new: quantised start, fade/snap, commit-and-hold, timeout,
relaunch continuity, MIDI/OSC rising edges, trigger re-learn, commands/undo/JSON round trip, unknown
cue fields). Showcase with three cues launched over OSC in a running app (Debug: 0 D3D12 validation
errors; Release: 1 slow interval in 22 s, at start-up; p99.9 4.27 ms at 240 Hz). The executable's
PE subsystem is GUI (2).

## Fourth pass — implemented 2026-11-19

| Item | Status |
|---|---|
| Blender / Node Wrangler-style graph editing: Shift+A search, drop node on link to insert, Alt+right-drag connect, Ctrl+right-drag cut, F connect selection, X / Ctrl+X dissolve / M bypass / Shift+D duplicate, middle-mouse pan, shortcut list | done |
| Copy / paste nodes through the system clipboard (between projects too); Japanese text copy/paste in text fields via a window-thread clipboard bridge | done |

Verification: 54 automated tests (new: fragment copy/paste round trip, splice and cycle rejection,
dissolve/cut/bulk bypass). In the running Debug app (window messages, 0 validation errors): a node
dragged onto a link highlights it and is spliced in on release; nodes with Japanese labels on the
system clipboard paste through the graph menu with their link.

## Fifth pass — implemented 2026-11-19

| Item | Status |
|---|---|
| Marble generator (domain-warped fbm, swirl, veins, 4 colours, flow) and Marble Warp effect (marbles any input) | done |
| Integrated speed parameters (`"integrate": true`): speeds change live without jumps; spin + beat sync on Kaleidoscope, Transform, Shape; zoom flow on Kaleidoscope; Plasma/Noise/Gradient speeds converted | done |
| Blender-style number fields: drag, Shift / Shift+Alt fine, click to type, range bar | done |

Verification: 56 automated tests (new: integrate metadata/prelude, phase continuity when the speed
changes; every built-in shader, including both Marble nodes, compiles). Marble, Marble into
Kaleidoscope (spin + zoom flow, mirrored sampling) and Marble Warp rendered in the running Debug
app with 0 validation errors; Inspector shows the new fields.

## Sixth pass — implemented 2026-11-19

| Item | Status |
|---|---|
| M11 Clip decks: clip list per deck, click-to-trigger with cut / crossfade / through black / wipe over N beats, launch on next beat/bar, retrigger, failed clips keep the old one playing | done |
| Layer Mix (6 layers, opacity, 8 blend modes, A/B crossfader, master) and Arena-style Clips panel with thumbnails, + Layer, file drop, multi-file add | done |
| Tempo bar: BPM drag/type, tap (T), /2, x2, nudge, resync, beat lights | done |

Verification: 60 automated tests (new: deck cut and crossfade on decoded image clips, Layer Mix
opacity and crossfader, clip-list renumbering and undo merge, thumbnail decode/crop). In the running
app: four clips recorded by VJJJJ itself, two layers in a Layer Mix; thumbnails appear and clicking
them switches clips (Debug: 0 validation errors). Release: 16 clip switches in one run with 1 slow
interval (start-up), p99.9 4.25 ms at 240 Hz.

## Seventh pass — implemented 2026-11-20

| Item | Status |
|---|---|
| VDMX-style Media Bin: pages (tabs), grid of thumbnails, target layer, click / key / MIDI note (learn) / OSC triggers, drag to move, drag onto a layer, Explorer drop onto a cell, playing-layer badges, delayed hover preview | done |
| Layers window: live preview per layer, click to target, opacity / blend / A-B / transition / launch, drop a bin clip to play it | done |

Verification: 62 automated tests (new: load_clip append/retrigger, bin JSON round trip with unknown
fields, slot trigger rising edges). In the running app (Debug, 0 validation errors): click, target
change via the Layers window, drag-move and drag-onto-layer all switched the right layer; slot keys
2 and 4 played the right clips (Release). Release, 30 s with 9 clip switches: 3 slow intervals
(start-up and two single missed refreshes); idle baseline: 2.

## UX & Visual FX supplement — planned 2026-11-23 (awaiting approval)

Design: UI_ARCHITECTURE.md, WORKSPACE_SYSTEM.md, FX_LIBRARY.md, FX_PROCESSING_PIPELINE.md,
GLITCH_SEQUENCER.md (ADR-030…034). Proposed order, each step built, tested and checked in the
running app before the next:

| Step | Content | Depends on |
|---|---|---|
| **W-1** Workspaces | Split gui.cpp into panels + theme module; ImGui docking; presets LIVE / CREATION / NODE (FX LAB once its panels exist); save / restore / reset / custom layouts; F1 / F2 / F4; Program panel | **done 2026-11-24** (WORKSPACE_SYSTEM.md §7) |
| **FX-1a** Effect foundations | Library metadata (category, tags, identity, scalable, flash); `#include` from `shaders/lib`; identity skipping; disk shader cache | **done 2026-11-24** (disk shader cache added the same day) |
| **FX-1b** First effects | The 26 prototype effects of FX_LIBRARY.md §5 (flash, grain/noise, breakcore glitch, tunnel/3D kaleido/lens/luma extrude, acid/trails/colour cycle/fractal zoom, VHS/CRT, edge/bloom/mirror) | **done 2026-11-24** |
| **FX-1c** FX Browser + FX Chain | Search, categories, tags, favourites, recent, drag to layer / chain / link / program; chain view with reorder, bypass, solo, randomise; effect and chain presets (.vjfx) | **done 2026-11-24** (drop on a graph link and solo added the same day) except effect previews |
| **FG-1** Flash guard | Output luminance analysis, Warn / Limit modes, indicator | **done 2026-11-24** |
| **GS-1** Glitch sequencer | Lanes (gate / pool / trigger), probability, ratchet, swing, patterns, MIDI + onset input, panel | **done 2026-11-24** (MIDI pattern switching added the same day) except .vjseq export |
| **MOD-2** Modulation extensions | Mapping curves, smoothing, quantise; 8 FFT bands + onset; macro modulator | **done 2026-11-24** (macro mappings in chain presets added the same day) |
| **FX-1d** FX chain copy / paste | Copy a whole chain or one effect; paste onto any layer or the program, appended, at a row, or replacing the chain (one undo step) | **done 2026-11-24** |
| **BR-1** Logo and loading screen | Owner's logo as the app icon (16-256 px), a loading screen until the project's shaders are built, a menu bar logo with an About box (ADR-038) | **done 2026-11-26** |
| **FX-2b** Posterize Time | Hold pictures at a lower frame rate, in fps or beat divisions (FX_LIBRARY.md #31) | **done 2026-11-26** |
| **MB-2** Collect Media | Copy the media a project uses into `<project>_media` next to it and relink, on a worker thread with progress and cancel (ADR-039) | **done 2026-11-27** |
| **FUN-1** Beat Barrage | Arrow-key pixel-art bullet-pattern shooter tab synced to the beat clock, the owner's drawing as the boss, JUST drops, FEVER, a secret party mode (ADR-040) | **done 2026-11-27** |
| **UI-L** Japanese GUI | View > Language: English / 日本語, switched live and remembered; old layouts migrated (ADR-041) | **done 2026-11-27** |
| **FX-3** Simulation, analog and Z10000-style effects | Simulation state for effects (fixed-rate steps from engine time); Reaction Diffusion, Fluid, Ripple Simulation, Melt; Analog Feedback, Composite, Colorizer, Scan Displace, Sync Loss, Scope; Bit Paint, Multi Picture, Field, Tone; PC-88 Style; pointer modulator; Wipe node, wipe deck transitions and crossfader (ADR-046) | **done 2026-12-03** |
| **FX-4** PC-98 style and drug-movie looks | PC-98 Style; Form Constants, Breathing Surfaces, Double Vision, Droste Spiral, Afterimage, Tunnel Vision, Prism, Acid Contours, Dolly Zoom, Moiré, Mandala, Oil Slick, Tracers (ADR-048) | **done 2026-12-10** |
| **MAC-1** macOS port | Same features on macOS 14+ / Apple Silicon: Metal backend, HLSL -> SPIR-V -> MSL, AppKit shell, Core Audio / CoreMIDI, `.app` package (ADR-049, MAC_PORT.md) | in progress: shader translation (HLSL -> MSL, ADR-050) done and tested on Windows; the rest happens on the Mac |
| **FUN-2** Signal Maze | Original first-person maze game tab: walls show the program, enemies hop on the beat, JUST shots (ADR-047) | **done 2026-12-03** |
| **KB-2** Any effect on a key | Every effect has an on/off amount driven by keys (skip at 0, crossfade in between); FX Browser "Add on a key", FX Chain "Key: on while held / toggle" (ADR-045) | **done 2026-11-27** |
| **KB-1** Keyboard control and sections | Learn any key for parameters (hold / toggle / one-shot), cues (momentary "only while held"), media bin slots, sequencer lanes and patterns; Keyboard panel with an on-screen keyboard; perform mode; Sections panel with build-up / drop, launch grid, auto-advance (ADR-044) | **done 2026-11-27** |
| **MU-1** Music panel | Playlist of audio files in the project, played on the PC output (the loopback analysis follows it); spinning record with the cover art, tonearm, spectrum ring (ADR-043) | **done 2026-11-27** |
| **S-1** Last session | Reopen what was open at exit (unsaved changes and Media Bin included), autosave every 10 s; fixed loading of bins without a target (ADR-042) | **done 2026-11-27** |
| **UI-T** Theme packs | Every GUI colour, size and font as a pack folder (`theme.json` + fonts), edited live in a Theme panel; Default built in (ADR-037) | **done 2026-11-24** |
| **W-1b** Layout pass | Arena / VDMX LIVE layout, broken-layout guard, panels open in their own pane, Resolve-style Clean up graph (ADR-035) | **done 2026-11-24** |
| **FX-2** | History rings (slit-scan, time displacement, frame repeat), compute2d (pixel sort), Source FX sub-graphs, group FX, effect previews, pass fusion (if measured) | **history rings + compute2d done 2026-11-24** (Slit Scan, Time Displace, Echo / Delay, Pixel Sort); Source FX, Group FX, previews and fusion remain |
| **W-3** | Floating OS windows / multi-monitor panels (ImGui multi-viewports) | W-1 |

### Verification of KB-2 Any effect on a key (2026-11-27)

- **Automated tests:** 124 tests pass (Debug). New GPU test: the on/off amount at 0 skips the effect
  (input passes through), at 0.5 crossfades it with its input (red to white gives pink), at 1 shows
  it fully; without a mapping the effect is on. No D3D12 validation errors.
- **In the app (Release, debug layer):**
  - FX Browser, right-click Pixel Sort > "Add on a key: on while held" > G: Pixel Sort was added to
    the chain as "(idle)", and G showed it on the Keyboard panel.
  - Holding G turned it on; releasing turned it off.
  - The FX Chain right-click menu offers the same for effects already in the chain.
  - No validation errors.

### Verification of KB-1 Keyboard control and sections (2026-11-27)

- **Automated tests:** 123 tests pass (Debug). New:
  - **control, keys:**
    - Key names are unique and Tab / Esc / F-keys are not bindable.
    - Key modulators: hold with release, toggle, and one-shot with attack.
    - A lane is hit from a key.
    - Default cue keys give way to learned keys.
    - The binding list covers every kind.
  - **control, momentary cues:** fade in while held and out after release, snap at the midpoint,
    cut cues.
  - **control, sections:**
    - Launch on the bar.
    - A section fade overrides the cue's fade.
    - Auto-advance starts exactly on the boundary.
    - Next / Prev and loop work.
    - A hand-launched cue cancels a waiting section.
    - A missing cue is refused.
  - **control, triggers:** cue triggers report MIDI note releases.
  - **doc:**
    - Key fields and sections round-trip and keep unknown fields.
    - Files without them are unchanged.
    - A section added with its look is one undo step.
- **In the app (Release, debug layer, showcase + a key modulator on J, a momentary cue on K, three
  sections):**
  - View > Keyboard showed the coloured keys. Holding J lit the key and changed the plasma; holding
    K showed the Flash look and it went away on release.
  - Space started Intro on the next bar, Space again started Build ("bar 2 / 2" with progress), and
    the Drop followed by itself.
  - Right-click Trails amount > Learn key (while held) > L: L appeared as a parameter key, and
    holding it drove amount to 1.0.
  - The Perform mode button and the PERFORM badge switched perform mode; J still played with
    another panel focused.
  - No validation errors.
  - A style-stack bug in the Perform button (found on the first run) was fixed and checked again.

### Verification of MU-1 Music panel (2026-11-27)

- **Automated tests:** 115 tests pass (Debug). New:
  - **doc:** the playlist round-trips; unknown fields are kept; files without one are unchanged;
    paths follow the project; edits are one undo step and a volume drag merges.
  - **media, decoding:** a generated WAV (with a non-ASCII name) decodes to stereo with its
    title/artist; the folder `cover.png` is used; seeking works.
  - **media, cover:** an embedded ID3 picture wins over the folder picture.
  - **media, player:** with silent volume it opens paused, seeks, plays, pauses (position held),
    ends, plays again from the start, and reports a missing file as failed. Skipped where no output
    device exists.
- **In the app (Release, debug layer):** a project with two generated 120 BPM tracks (ID3 tags,
  embedded covers):
  - View > Music opened the panel.
  - Play started the first track: its cover turned as the label, the Japanese title, artist and
    album showed, the time advanced and the arm moved onto the record.
  - Seeking near the end moved on to the second track with its own cover.
  - Pause held the position.
  - No validation errors.

### Verification of S-1 Last session (2026-11-27)

- **Automated tests:** 111 tests pass (Debug).
  - **New doc regression test:** a bin without a target loads again.
  - **New app test:**
    - an untitled set with a bin clip comes back unsaved;
    - an edited project comes back from the autosaved copy, pointed at its project, with working
      relative media;
    - a clean project reopens from its own file (outside edits win), or from the copy when the
      file is gone;
    - a restored dirty session shows as unsaved.
- **In the app (Release):**
  - A copy of the owner's `save/set.vjjjj` failed to open before the fix ("missing id field
    'target'"). Now it opens.
  - After closing, a start without a project restored it: the Media Bin showed its four video
    clips with thumbnails.
  - No validation errors.

### Verification of UI-L Japanese GUI (2026-11-27)

- **Automated tests:** 109 tests pass (Debug). Four are new, in `vjjjj_shell_tests`:
  - table keys are unique, and the format fields match;
  - `tr` keeps `##ids` and falls back;
  - panel titles keep their window ids;
  - old layouts are migrated idempotently;
  - every `tr()` label in the shell sources is translated or deliberately kept English.
- **In the app (Release):**
  - Started with `language=ja`, using copies of the owner's saved layouts: menus, panel tabs,
    buttons and hints showed in Japanese, and the LIVE layout opened with every panel in place.
  - Started in English with a fresh layout: View > Language > 日本語 switched the whole GUI at
    once without moving any panel, and wrote `language=ja` to `ui_prefs.txt`.
  - No validation errors.

### Verification of FUN-1 Beat Barrage (2026-11-27)

- **Automated tests:** 105 tests pass (Debug). Six are new, in `vjjjj_shell_tests`:
  - waves fire only when the beat clock crosses a beat, a clock jump fires no burst, and louder
    audio gives denser rings;
  - movement is clamped, and focus is slower;
  - graze, hit, invulnerability, game over, and the high score kept across games;
  - a JUST drop is free and damages the boss, and an off-beat drop costs one;
  - phases advance and loop;
  - the secret code toggles party mode;
  - a seed gives the same game.
- **In the app (Release):** the showcase project was driven with posted keys.
  - The title screen showed, and Z started the game.
  - The boss (later the owner's drawing as a pixel sprite) fired rings on the beat over the live
    program background. The bullets showed as crisp dot sprites, and the boss was drawn above
    them.
  - Arrows moved the ship, X cleared the bullets, and the secret code switched to rainbow party
    mode.
  - A phase change showed "Hi-hat Spiral".
  - Clicking another panel paused the game.
  - No validation errors.

### Verification of MB-2 Collect Media (2026-11-27)

- **Automated tests:** 99 tests pass (Debug).
  - **Doc test:**
    - Files referenced from deck clips, a media path and the Media Bin are planned into `show_media`.
    - Same-name files get " (2)", missing files and files already inside the project are skipped,
      and shader files are ignored.
    - The relink is one undo step, with paths relative to the project.
    - A second collect finds nothing to do, and an earlier copy is reused.
  - **App test:** a real 3 MB copy runs on the worker thread with no `.part` left behind; a second
    run reuses the copy; a cancel leaves nothing half-written.
- **In the app (Release):**
  - A project in a folder with a Japanese name used a recorded clip from another folder (a deck
    clip and a Media Bin slot). File > Collect Media copied it (14.1 MB) into `test_media`, relinked
    both references and saved.
  - Then the original folder was renamed away and the project reopened: the clip still played.
    Collecting again reported "Nothing to collect".
  - With one more outside file and one missing file, the second file was copied and the missing
    one was listed in the report.
  - No validation errors.

### Verification of BR-1 and Posterize Time (2026-11-26)

- **Automated tests:** 97 tests pass (Debug). New engine test: Posterize Time at 1 fps takes a new
  picture on frames that cross a whole second and holds it otherwise; in beat mode it takes one
  per beat. The FX library test also renders it.
- **In the app (Release):**
  - The loading screen shows the logo, "VJJJJ", shader progress and the version, then fades out
    (at least 1.2 s; click or Esc skips it).
  - The logo button at the left of the menu bar opens About.
  - The window and taskbar use the new icon.
  - A plasma → Posterize Time (1 fps) project was captured 8 times about 0.4 s apart: some
    consecutive captures were identical (held) and others changed. No validation errors.

### Owner wishlist (2026-11-26) — order proposed by Claude, owner started with item 1

1. Logo, icon, loading screen (BR-1, done) and Posterize Time (FX-2b, done)
2. Flash / Strobe on the beat with simpler controls; automatic BPM detection
3. Music files inside VJJJJ: a Music tab whose cover art spins like a record; analysis follows the
   playing file (MU-1, done)
4. MIDI clock sync and MIDI output; several output windows / monitors
5. Feedback with the look and feel of the Sony XV-Z10000 (owner to describe what to match)
6. Automatic load handling: resolution scaling when frames get slow; hardware video decode
7. 3D: glTF import (from Blender), cameras and lights, richer spatial scenes (M10)
8. macOS (Metal port of the whole engine): a separate project, last

### Verification of UI-T theme packs (2026-11-24)

- **Automated tests:** 96 tests pass (Debug). Nine are new, in `vjjjj_shell_tests`:
  - Default round-trips through JSON;
  - missing keys take defaults;
  - unknown keys survive;
  - a bad colour or size is refused, naming the key;
  - colour syntax;
  - scale never compounds;
  - only real font files are accepted;
  - pack names are safe and unique;
  - pack listing.
- **In the app (Release, scratch `VJJJJ_THEME_DIR`):**
  - A hand-written "Neon" pack loaded at start-up, using `segoeui.ttf` at 16 px and 1.1x scale
    with its own colours. Japanese text still showed (Yu Gothic merged).
  - In the Theme panel, dragging Frame padding changed every panel live and showed
    "* Unsaved changes".
  - Releasing the font size slider rebuilt the fonts.
  - Duplicate + Enter wrote `Neon copy\theme.json`, with the edits and the unknown key `"mine"`
    kept, and made it the active pack.
  - A pack with `"playing": "red"` fell back to Default at start-up, with a logged message.
  - Default looks the same as before the change.
- **Cost:**
  - Colour and size edits added no slow frames.
  - The one font rebuild (Segoe UI plus the Japanese glyph range) gave one 44 ms frame (CPU atlas
    build and a GPU drain). No validation errors.

### Verification of FX-1d and the disk shader cache (2026-11-24)

- **Automated tests:** 87 tests pass. New ones:
  - A copied chain (blur → pixelate, through JSON) replaces another layer's chain. It keeps its
    parameters and is wired to the new layer's source and mixer input, the first layer is
    untouched, and one undo brings the old chain back.
  - The shader cache: a miss then a hit across two libraries with identical DXIL. A different
    entry point, or an edited source, misses. A garbage cache file is recompiled. Failed compiles
    are not cached.
- **In the app (Release):**
  - On a two-layer project, the Background layer's chain (RGB Split → Pixelate) was copied from
    its right-click menu and pasted onto Overlay, which then showed both effects.
  - "Paste, replacing the chain" kept two effects instead of four.
  - The FX Chain header confirmed "Pasted 2 effects". The clipboard was backed up and restored.
- **Start-up:** Release, showcase. The first run compiled 65 shader stages (58 builds, 536 ms on
  the worker). The second run took all 65 from the cache (21 ms). No validation errors.

### Verification of W-1b and the FX-1c / GS-1 / MOD-2 remainders (2026-11-24)

- **Automated tests:** 85 tests pass. New ones cover:
  - auto layout: column order, a straight main chain, side inputs below, the kept anchor,
    cycles, unknown ids, a second run changing nothing, crossing reduction
  - Clean up as one undo / redo step that moves the nodes back
  - fragments carrying macro mappings: a JSON round trip; paste shares the macro, a preset gets
    its own
  - a MIDI note switching a pattern once per press, and the pattern `midi` JSON round trip
- **In the app (Release, scratch layouts, window-only screenshots):**
  - The owner's broken `live.ini` (no dock nodes) was rebuilt into the new LIVE.
  - Clean up on the showcase graph gave one straight row Plasma → Torus → Add → Over → Trails →
    Output, with Sparks and Title below their inputs.
  - Pixel Sort dragged from the FX Browser onto the Add → Over link lit the link and was spliced
    in.
  - Solo on Pixel Sort bypassed Trails and Echo. A second click restored them, and Trails
    (bypassed before) stayed bypassed.
  - The pattern right-click menu offers Learn / Clear MIDI note. No MIDI device was attached, so
    this is covered by the unit test only.
  - No validation errors in any run.

### Verification of FX-2, part 1 (2026-11-24)

- **Automated tests:** 78 tests pass. New ones check that:
  - Echo's RGB delay takes green from 2 and blue from 4 ticks earlier.
  - Pixel Sort leaves every row non-decreasing (and reversed when asked).
  - Pixel Sort is skipped at amount 0.
  - All 30+ FX render without errors or NaNs.
- **Look:** checked on a spinning star over Marble. The first sheet recorded history every
  frame, and at 240 Hz the time effects were barely visible. Recording was changed to a fixed
  60 per second of engine time.
- **Load:** Release, 1080p, RTX 4070 Ti, 240 Hz, 15 s, with Pixel Sort, Slit Scan, Time Displace
  and Echo in one chain:
  - GPU time was at most 1.73 ms.
  - There were 2 slow intervals: frame 1 at start-up, and one of 7.3 ms when the history rings
    were first created.
  - The Debug run with the debug layer reported 0 validation errors.

### Verification of MOD-2 (2026-11-24)

- **Automated tests:** 76 tests pass. New ones cover curve shapes and monotonicity, steps,
  smoothing on engine time (one time constant gives 1 - e^-1; a seek snaps), a macro driving a
  mapping, the 8 bands (a 4 kHz tone peaks in band 7), and the new fields' JSON round trip.
- **In the app (Debug, FX LAB):** one macro was mapped to RGB Split amount (S-curve) and Swirl
  amount (500 ms smoothing), and an LFO to Swirl radius (4 steps). Dragging the macro from 0.80 to
  0.05 changed RGB Split at once, Swirl amount glided 2.40 → 0.42 → 0.15, and radius took only the
  values 0.2 / 0.533 / 0.867 / 1.2. No validation errors.

### Verification of FX-1, FG-1 and GS-1 (2026-11-24)

**Automated tests:** 73 tests pass. New ones cover:
- library metadata and `#include` expansion
- identity skipping
- every FX effect rendering 4 frames without errors or NaNs
- chain insert, append and swap
- the flash counter
- the flash limiter on a 10 Hz strobe: the ripple stays under 0.1
- sequencer steps, swing, ratchets, probability, pool lanes, envelopes and mappings
- JSON round trips

**Running app:**
- A contact sheet of all 26 effects (Release) was reviewed. The 3D Kaleidoscope, Luma Extrude,
  Swirl and VHS defaults were retuned after it.
- In the FX Browser, double-click and drag add effects to a layer's chain. The FX Chain shows the
  chain with inline parameters, and the "(idle)" mark appears when an effect sits at its identity
  values.
- The flash-guard indicator showed 4.5/s for a 4.3 Hz strobe in Warn mode, and LIMITING in Limit
  mode.
- In the Glitch Sequencer, steps toggle, and dropping Flash and RGB Split onto lanes maps them.
  The lane value drives RGB Split's `amount` (log and screenshot).

**Release run** (1080p, 7 effects in a row plus a 2-lane sequencer at 170 BPM, 20 s at 240 Hz):
- 1 slow interval (start-up), p99.9 4.28 ms
- GPU time at most 1.50 ms

Original plan:

## M1 — Graph core + generators + live edit (~3–4 weeks)

Scope: Document model with commands/undo; node registry; graph compiler (full recompile); snapshot
handoff; parameter fast path; shader-file nodes with async DXC compile and hot reload; built-in
nodes: Solid, Gradient, Noise, Shape(SDF), Transform2D, Blend, Blur, ColorCorrect, Feedback, Output;
node editor in dev GUI (imgui-node-editor or imnodes).

Acceptance:
- Build a generator → effect → output graph in the GUI while output runs.
- Add/remove/connect nodes and edit a shader file 100× during a scripted run: **0 missed frames**.
- A shader with a syntax error shows the error; output keeps the old version.
- Feedback node state survives unrelated graph edits.
- Undo/redo for all graph commands (unit-tested).

## M2 — Video (~3–4 weeks)

Scope: FFmpeg (LGPL build) integration; VideoFile node; CPU decode + upload path first, then HAP and
hardware decode (D3D12VA or D3D11VA shared); playback controls (play, pause, loop, speed, seek);
image node (WIC).

Acceptance:
- 1080p60 H.264 and HAP files play smoothly and composite with generated graphics.
- Decode never blocks the render thread (decode misses counted; 0 in normal playback).
- Seeking and looping work without output hitches beyond the affected source.

## M3 — Live control (~2 weeks)

Scope: modulation core (mapping evaluation), LFO and random modulators, MIDI input + learn,
OSC input; a minimal two-layer master graph with crossfader parameter.

Acceptance: a MIDI fader controls any parameter with ≤ 1-frame latency; LFO modulates any float
parameter; mappings are undoable.

## M4 — Recording (~2 weeks)

Scope: recorder module: output → NVENC (H.264/HEVC) via FFmpeg hw frames, MP4/MKV, start/stop live;
frame-drop accounting; then audio input muxing (simple WASAPI capture) with QPC-based sync.

Acceptance: 10-min 1080p60 recording plays correctly in an external player with no dropped frames
and no visible effect on live output timing.

## M5 — Save / load (~1–2 weeks) → **Prototype complete**

Scope: JSON serialization of the whole Document, atomic save, autosave, load with validation,
missing-media and missing-node handling, schemaVersion 1 + migration framework with a test.

Acceptance: build a set, save, quit, reopen → identical output (golden-image comparison of an
offline-rendered frame). Unknown node types are preserved on save.

**Prototype demo script:** open app → load video → add noise generator → blend with video → add
blur + feedback → map MIDI fader to blur amount and LFO to colour hue → perform while editing the
shader → record 1 minute → save → reopen → continue performing.

## After the prototype (order to be confirmed)

| Milestone | Content |
|---|---|
| M6 | ~~Audio analysis (FFT, bands, onset)~~ done; BPM detection, Spout2 in/out, NDI in/out, camera input, hardware video decode |
| M7 | 2D creation: text, vector shapes, masks, image tools; glTF mesh import begins |
| M8 | Generative: GPU particles (compute), instancing, noise library, procedural geometry |
| M9 | Timeline & sequencer; automation recording from live performance |
| M10 | 3D scene engine: hierarchy, cameras, lights, PBR materials, SceneRender node |
| M11 | Performance structures: decks, clips, cues, quantised launch, transitions |
| M12 | Offline render queue, image sequences; plugin Stage 2; real UI shell (user's design) |

## Key risks

| Risk | Impact | Mitigation |
|---|---|---|
| Scope is enormous (twelve systems) | project never ships anything usable | strict milestones, prototype first, each milestone usable on its own |
| D3D12 complexity (barriers, lifetimes, device removal) | crashes, GPU hangs | debug layer + GBV in tests, render-graph-managed barriers, PIX |
| Hot-swap correctness (state carry-over, races) | glitches/crashes during live edits | immutable snapshots, single swap point, stress test "edit storm" from M1 |
| Video decode performance & HW interop | stutter with real media | HAP first-class, decode-ahead, HW decode, decode-miss metrics |
| Shader compile / PSO stalls | frame drops on edit | all compilation async, PSO cache, standard formats |
| Licensing (FFmpeg GPL leak, NDI terms, codecs) | cannot distribute | LGPL-only FFmpeg build audited in M2; license review before release; O-LIC-1 |
| UI toolkit decided late | rework | strict shell/engine API boundary from M0 |
| Toolchain: wrong `cmake` on PATH (devkitPro MSYS2) | confusing build failures | presets pin VS-bundled CMake/Ninja; documented in CLAUDE.md |
| Build on `Z:` (drive type unknown) | slow builds if network drive | put build dirs on local SSD if needed |
| Audio real-time constraints | glitches, unstable BPM | callback does copy-only; analysis on its own thread |
