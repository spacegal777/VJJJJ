# FX Library

Status: **FX-1 implemented, FX-2 history and compute effects implemented** (2026-11-24). Remaining items are listed in KNOWN_LIMITATIONS.md. Originally proposed 2026-11-23. The taxonomy, the browser and the prototype selection come
from the UX & Visual FX supplement. Effects listed as existing are implemented; everything else is
a plan. Processing (stages, chains, ordering, resources) is in FX_PROCESSING_PIPELINE.md. Step
patterns are in GLITCH_SEQUENCER.md.

## 1. What an effect is

An effect is an **ordinary graph node type**. Usually it is a shader file in `shaders/builtin/fx/`
with `@vjjjj` metadata (shaders/README.md); a few need engine code (compute or history). There is
no second effect system: an effect in a layer's FX chain is the same node you see in the graph
(ADR-031), with one parameter system and one modulation system.

The library scales because adding an effect means adding a shader file and nothing else. The
registry scans the folder, the browser lists the effect, and the compiler loads it lazily (§7).

### Metadata added for the library (extends shaders/README.md)

| Field | Meaning |
|---|---|
| `category` | One of the categories in §2 (`"Flash"`, `"Grain"`, ...) |
| `tags` | Free words for search: `["breakcore", "vhs", "beat"]` |
| `description` | One line, shown in the browser |
| `identity` | Parameter values for which the effect returns its input unchanged, e.g. `{"amount": 0}`. The runtime then skips the node (FX_PROCESSING_PIPELINE.md §5) |
| `scalable` | May render at reduced internal resolution under load or in Draft quality |
| `flash` | Can produce large frame-to-frame luminance changes. Counted by the flash guard (§6); marked in the browser |
| `random: false` (per param) | Excluded from Randomise (e.g. `seed`, `mode`) |
| `history` | Needs N past frames of its input (temporal effects, §3 class T) |

The fields are optional. Today's shaders keep working, and unknown metadata fields are preserved.

## 2. Taxonomy

The browser shows eight categories in this order, and tags cut across them (Breakcore, Beat-sync,
Psychedelic, Retro, 3D, Flash). The tags are how "drug movie" or "breakcore" looks are found
without a category of their own.

| Cat. | Name | Character | Example tags |
|---|---|---|---|
| A | Flash / Strobe | Whole-frame luminance and colour events, beat-locked | flash, beat, strobe |
| B | Grain / Noise / Texture | Film, video and digital texture overlays | film, vhs, dither |
| C | Glitch / Breakcore | Digital corruption, time chopping, channel abuse | breakcore, datamosh, glitch |
| D | 3D Space | Depth, camera, perspective, real geometry | 3d, tunnel, camera |
| E | Psychedelic | Liquid warps, colour cycling, feedback trails ("drug movie" looks) | psychedelic, acid, trails |
| F | Analog / Retro | VHS, CRT, tape, low resolution, quantisation | retro, crt, lofi |
| G | Time / Trail | Echo, freeze, stutter, slit-scan, time displacement | time, trails, freeze |
| H | Composite / Transform | Blending, keys, masks, edges, blur and glow, mirrors | key, blur, mirror |

Since ADR-046 the browser also has **Simulation** (effects with a persistent state stepped at a fixed
rate of engine time: Reaction Diffusion, Fluid, Water Ripples, Melt) and **Analog** (an analog video
loop and signal-path effects: Analog Feedback, Composite, Colorizer, Scan Displace, Sync Loss).
Z10000-style effects (Bit Paint, Multi Picture, Field, Tone) sit in the existing categories, PC-88
Style in Retro.
ADR-048 adds PC-98 Style (Retro) and 13 Psychedelic effects for drug-movie looks: Form Constants,
Breathing Surfaces, Double Vision, Droste Spiral, Afterimage, Tunnel Vision, Prism, Acid Contours,
Dolly Zoom, Moiré, Mandala, Oil Slick and Tracers. Effects with an `origin` parameter can follow the mouse ("Follow the pointer" on the
parameter's right-click menu).

The full catalogue from the supplement is the long-term list. §5 picks the first prototype set.

## 3. Implementation classes

Every effect is one of these classes. The class decides what engine support it needs and its
performance budget (§7, PERFORMANCE.md).

| Class | Engine support | Examples | Status |
|---|---|---|---|
| **P** single-pass pixel | Pixel shader on the input | Flash, grain, RGB split, channel swap, posterize, halftone, scanlines, hue cycle, swirl, fisheye | Exists |
| **M** multi-pass | `passes`, half-resolution intermediates | Blur, bloom/glow, edge with blur, VHS bleed | Exists (`passes`); half-res planned |
| **F** feedback | `feedback` (`vj_prev`) | Trails, echo, acid melt, datamosh-like smear, freeze/stutter (hold `vj_prev`), chaotic feedback | Exists |
| **T** temporal history | ring of N past input frames (`history`) | Frame repeat, random frame offset, slit-scan, time displacement, motion echo with N taps, reverse | **Implemented** (FX-2): Slit Scan, Time Displace, Echo / Delay |
| **C** compute | `pipeline: "compute2d"`: a compute shader writes one uint per pixel to a buffer, then a pixel shader reads it | Pixel sorting (per-row sort), histogram-driven effects, voxel averaging | **Implemented** (FX-2): Pixel Sort |
| **R** raymarched space | Pixel shader that casts rays into an implicit scene textured with the input | Infinite tunnel, 3D kaleidoscope, fractal zoom, spherical and 360 warps, mirror space | Uses class P support |
| **G** geometric 3D | `pipeline: "mesh"` with instancing and depth, input as texture or height | Depth displacement (luma extrude), point cloud, wireframe, voxelization, 3D feedback | Mesh pipeline exists; needs a camera |

Classes R and G meet the "not every spatial effect is a flat filter" requirement:
- **R** builds a real 3D scene inside the shader.
- **G** renders actual geometry with depth.

Both read camera values from parameters today: fov, distance, yaw, pitch, roll and a shake
amount. Once the 3D Creation Engine (M10) exists, they read a shared Camera object, so camera
shake, roll and dolly zoom move every G effect and the 3D scene together.

## 4. FX Browser

A dockable panel (UI_ARCHITECTURE.md).

- **Search:** typing filters by name, tag, category and description. Uses the same fuzzy matcher
  as the graph's Shift+A search.
- **Left column:** All, Favourites, Recent (the last 20 used), Presets, User groups, then the
  eight categories.
- **Entries:** a 128×72 preview thumbnail, the name and tag chips. Flash effects get a ⚡ badge.
- **Applying an effect:** drag the entry onto one of these:
  - a layer row in Layers: appended to that layer's FX chain
  - a position in the FX Chain panel: inserted there
  - a link in the Graph: spliced in (existing `insert_on_link`)
  - the Program panel: Output FX

  Double-click adds the effect to the current FX Chain target.
- **Previews:** each effect is rendered once over a fixed reference image (a bundled test card
  plus a short motion clip), at the default parameters plus a moderate `amount`. Rendering happens
  off the live budget, in the preview slot that is dropped first (REALTIME_ENGINE.md §6).
  - Previews are cached as PNG files in `%LOCALAPPDATA%\VJJJJ\fx-previews\`, keyed by a hash of
    the shader source.
  - Hovering an entry shows a live animated preview.
- **Presets:** a preset is one node's parameter values, or a whole chain. Both are stored as the
  existing node fragment format (`"format":"vjjjj.nodes"`, ADR-025), so pasting, sharing and the
  browser all use one format.
  - Files are `.vjfx` in `Documents\VJJJJ\FX Presets\`. Import and export means copying files.
- **User groups:** a named chain preset ("my breakcore rack"). Dropping it inserts the whole
  chain.
- **Favourites and recents** are per-user preferences (`%LOCALAPPDATA%\VJJJJ\prefs.json`), not
  stored in projects.

The other chain operations are in FX_PROCESSING_PIPELINE.md §4:
- **Batch enable/disable:** select several chain entries, then bypass them (`set_bypass_many`,
  exists).
- **Randomise:** applies to the chain or one effect, over parameters that are not `random: false`.
  The range is the parameter's min/max, narrowed by an optional "Randomise amount". It is one
  undoable command.
- **Macro controls** and **MIDI/OSC/audio mapping:** through the unified modulation system
  (MODULATION_SYSTEM.md).

## 5. First prototype set (FX-1)

The first set was chosen for:
- covering every category the owner named (flash, 3D space, grain/noise, breakcore, "drug
  movie")
- needing no new engine features: classes P, M, F and R only, plus one G effect to prove real
  geometry

Roughly 26 nodes. Several catalogue entries become modes of one node (e.g. one Flash node with
white, black, invert and RGB modes), so the browser shows more distinct looks than node types.

| # | Node | Cat. | Class | Covers from the catalogue |
|---|---|---|---|---|
| 1 | Flash | A | P | White, black, invert and RGB flash; beat flash; exposure burst; frame flicker. Modes: trigger, beat division, rate, probability, decay |
| 2 | Strobe | A | P | Strobe, random strobe; duty cycle; colour |
| 3 | Film Grain | B | P | Film, fine, coarse, luma and chroma grain (size, amount, colour, response) |
| 4 | TV Static | B | P | TV static, pixel noise, Gaussian noise overlay or replace |
| 5 | Halftone / Dither | B | P | Halftone (dots, lines), ordered dither, posterize, colour quantisation |
| 6 | Dust & Scratches / Film Burn | B | P | Dust, scratches, burn flashes (procedural) |
| 7 | RGB Split | C | P | RGB split, chromatic aberration (radial/linear) |
| 8 | Channel Swap | C | P | Channel swap, channel shift, invert per channel |
| 9 | Tear | C | P | Horizontal and vertical tear, scanline displacement, signal corruption |
| 10 | Block Glitch | C | P | Macroblock glitch, pixel displacement, bitcrush |
| 11 | Datamosh | C | F | Datamosh-like smear: blocks keep the previous frame and drift along luminance gradients; bloom on trigger |
| 12 | Stutter / Freeze | C, G | F | Frame stutter, frame repeat (hold), freeze/release, frame skip (hold every N) |
| 13 | Infinite Tunnel | D | R | Tunnel, tunnel warp; input mapped on the walls; speed, twist, shape (round, square, hex) |
| 14 | 3D Kaleidoscope | D | R | 3D kaleidoscope, recursive geometry, mirror space |
| 15 | Lens | D | P | Fisheye, spherical warp, perspective distortion, camera shake and roll (seeded, beat-synced) |
| 16 | Luma Extrude | D | G | Depth displacement and point cloud from a grid mesh displaced by input luminance; wireframe mode; orbit camera |
| 17 | Liquid / Acid Warp | E | F | Liquid melt, acid warp, liquid displacement, melting with feedback flow |
| 18 | Psychedelic Trails | E, G | F | Trails with hue rotation, zoom and rotation per frame; feedback loop |
| 19 | Swirl / Wave | E | P | Swirl, wave distortion, ripple |
| 20 | Color Cycle | E | P | Colour cycling, hue shift, palette mapping (gradient LUT) |
| 21 | Fractal Zoom | E, D | R | Fractal zoom with input as the orbit-trap texture |
| 22 | VHS | F | M | VHS tracking, tape warp, chroma bleed, dropout, VCR noise |
| 23 | CRT | F | M | CRT curvature, phosphor mask and glow, interlacing, scanlines |
| 24 | Edge | H | P | Sobel, emboss, threshold, neon edges |
| 25 | Bloom / Glow | H | M | Bloom, glow (half-res passes) |
| 26 | Mirror | H | P | Mirror (H, V, quad), kaleidoscope-lite tiling |

Existing nodes that stay as they are: Glitch, Blur, Displace, Pixelate, Feedback, Kaleidoscope,
Key, Mask, Blend, Color, Transform. In FX-1 they get a `category`, `tags` and `identity`.

**FX-2 effects (implemented 2026-11-24; Posterize Time 2026-11-26):**

| # | Effect | Category | Class | What it does |
|---|---|---|---|---|
| 27 | Slit Scan | Time | T | Rows, columns, rings or noise regions each show a different moment of the last 47/60 s |
| 28 | Time Displace | Time | T | Bright, dark, noisy or mapped areas lag up to 31/60 s behind |
| 29 | Echo / Delay | Time | T | Up to 7 decaying delayed copies, or an RGB time split |
| 30 | Pixel Sort | Glitch | C | Sorts runs of pixels between two brightness thresholds along rows or columns, by brightness, hue or saturation |
| 31 | Posterize Time | Time | F | Plays the input at a lower frame rate (After Effects' Posterize Time): a new picture every 1/fps seconds or every beat division, held in between. Engine time only |

**Still deferred**, because they need more engine work or the M10 camera:
- reverse, time remapping and speed ramp of a whole clip (these belong to the deck, not to a
  history ring)
- voxelization, 3D feedback, spatial echo, 360° panorama projection (G + camera)
- optical flow distortion: needs motion vectors; Open question O-FX-2

### Shared shader library

Many effects share noise, hashes, colour-space conversions, SDFs and the camera ray setup. FX-1
adds `#include` support to the shader compiler (a DXC include handler restricted to
`shaders/lib/`). Hot reload tracks included files too. This avoids copying noise code into
twenty files.

## 6. Flash safety

Fast, large luminance changes (more than about three per second) can trigger photosensitive
seizures (ITU-R BT.1702, WCAG 2.3.1). VJJJJ is a creative tool and must allow strobes. Protection
is therefore **configurable, visible and never silent**.

**Flash guard** is a check at the output stage, set per output in Project settings:
- **Measure:** at the end of each frame the output is reduced on the GPU to the mean luminance
  and the mean red level. The readback is 2 frames late, with no stall.
- **Count:** a "flash" is a pair of opposing changes in that mean, each larger than a threshold
  (default ΔL ≥ 0.1, relative). The guard tracks a rolling one-second count.

Modes:

| Mode | Behaviour |
|---|---|
| **Off** | No analysis |
| **Warn** (default) | A ⚡ indicator in the global bar and on Program/Preview turns amber when the count exceeds 3 per second, and red when it exceeds the user limit. The output is unchanged |
| **Limit** | Like Warn, and the output stage additionally applies a temporal luminance limiter, so the flash rate on that output stays at or below the limit. Previews stay unlimited so the performer sees what the set does. The indicator shows "LIMITING" |

- **Effect-level caps:** the Flash and Strobe nodes have their own "max rate (Hz)" parameter,
  visible in the Inspector. It is not hidden or forced.
- **Visibility:** the browser marks `flash` effects. The first time a project uses one, the Log
  and the indicator tooltip explain the guard.
- **Documentation:** the guard is documented in README.md. The default mode is a stated decision
  (ADR-033), not an assumption.
- **Limitations:** the guard measures the output; it does not detect patterned flashing such as
  stripes or checkerboards. This is listed in KNOWN_LIMITATIONS.md.

## 7. Scaling to a large library

- **Lazy loading:** the registry reads only metadata at start-up, so parsing a few hundred small
  headers is cheap. A shader compiles when a node of that type first appears; the browser preview
  uses the same path off the live budget.
- **Shader cache (implemented 2026-11-24):** DXC output is cached on disk at
  `%LOCALAPPDATA%\VJJJJ\shader-cache\<16 hex>.dxil`.
  - Key: a hash of the full source after `#include` expansion and prelude, the target, the entry
    point, the compiler arguments, and the size and time of `dxcompiler.dll`.
  - Writing: written by the shader worker to a temporary name, then renamed. A torn file (no
    `DXBC` header) is recompiled. Failed compiles are never cached.
  - Options: `VJJJJ_SHADER_CACHE_DIR` moves the folder; `--no-shader-cache` turns it off.
  - Effect: Release start-up builds 58 shaders in 21 ms instead of 536 ms.
  - Not cached yet: PSOs. A D3D12 pipeline library (`ID3D12PipelineLibrary`) could do that later.
- **Idle effects cost nothing:** a bypassed node and a node at its `identity` values are skipped
  (FX_PROCESSING_PIPELINE.md §5). A chain full of prepared but idle effects is therefore free on
  the GPU.

## 8. Open questions

- **O-FX-1:** ISF import. This is the existing O-SH-1: it would add many community effects.
- **O-FX-2:** optical flow (for flow distortion and real datamosh). Options: compute-based
  block-matching, the NVIDIA Optical Flow SDK (vendor-specific), or decoder motion vectors
  (FFmpeg side data; only for video sources).
- **O-FX-3:** whether the bundled reference image for previews should be the owner's own artwork.
- **O-FX-4:** flash-guard thresholds: luminance only, or also a saturated-red rule; per-output or
  global defaults.
