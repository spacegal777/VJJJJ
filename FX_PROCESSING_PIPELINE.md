# FX Processing Pipeline

Status: **Partly implemented** (2026-11-24): Layer and Program chains, chain commands, identity skipping, history rings and compute2d are built; Source FX, Group FX, pass fusion and resolution scaling are not. Originally proposed 2026-11-23 (ADR-031 and ADR-034). This document defines where effects run,
how chains map onto the graph, ordering, resources and cost control. Effects themselves are in
FX_LIBRARY.md.

## 1. Stages

The supplement asks for Source, Layer, Group, Composition and Output FX. The single-graph rule
(CLAUDE.md, ARCHITECTURE.md §1) forbids a second processing system. A stage is therefore not a
separate engine: it is **a position in the one graph**, and an FX chain is a **linear run of
single-input effect nodes** at that position.

```
 clip file ─► [Source FX] ─► Clip Deck ─► [Layer FX] ─► Group Mix ─► [Group FX] ─┐
 generator ────────────────────────────► [Layer FX] ──────────────────────────────┤
                                                                                  ▼
                                    Layer Mix ─► [Composition FX] ─► Output ─► [Output FX] ─► display
```

| Stage | Host (where the chain starts) | Chain ends at | Notes |
|---|---|---|---|
| **Layer FX** | A layer source: a deck or any node feeding a Layer Mix input | That Layer Mix input | FX-1 |
| **Composition FX** | The Layer Mix | Output `src` (or the next mix) | FX-1 |
| **Output FX** | The node feeding an Output | Inside the Output node, per output | FX-1: as a chain before Output. Per-projector chains need multi-output (O-ARCH-4) |
| **Group FX** | A Layer Mix used as a group (its output feeds another Layer Mix layer) | The parent mix input | Falls out of nesting mixes; the UI adds "Group selected layers" (FX-2) |
| **Source FX** | A clip inside a deck | The deck's internal clip texture | FX-2, see §1.1 |

The FX Chain panel's "chain of host H" is the maximal run of nodes, starting at H's output,
where each node:
- has its first input fed by the previous node
- has exactly one consumer
- is an effect (registry `category` is one of the FX categories in FX_LIBRARY.md §2, or a
  single-input shader node)

This is **computed from the graph**, not stored, so editing in the Graph or in the chain panel is
the same edit. Effects with side inputs (Displace's map, Mask's matte) stay in the chain; their
extra inputs show as small "sockets" you can drop sources onto.

### 1.1 Source FX

The effects belong to one clip and go wherever that clip plays. A bin slot may carry a chain
preset (`fx`: a node fragment, ADR-025 format).

When a deck plays such a clip, the deck runtime instantiates the fragment as a **hidden
sub-graph**: the nodes run inside the deck, between the decoded clip and the transition. They are
evaluated by the same GraphRuntime code and edited in the FX Chain panel when that clip is
selected.

This needs subgraph support (VISUAL_GRAPH.md §6), so it is FX-2. Until then, a clip-specific look
is made as Layer FX plus a cue.

## 2. Ordering and determinism

- **Within a chain:** strictly upstream to downstream, the order shown in the FX Chain panel. It
  is reordered by relinking (one undoable command, `move_in_chain`).
- **Across the frame:** the graph's topological order (the planner) is fixed for a given
  snapshot, with no data-dependent scheduling.
- **Randomness:** effects never call system random sources. Random values come from hashes of
  `(seed parameter, frame number or beat step, pixel)`. The same project and the same engine time
  therefore give the same pixels, which offline render depends on.
- **Time:** only engine time, beats and frame index (CLAUDE.md: nodes never read the wall clock).

## 3. Resources and texture lifetime

- **Pooled intermediates (exists):** each node writes a pooled render target sized from the
  canvas. Targets are released for reuse once their last consumer in the frame has run.
- **Effects that read only input 0 at the same pixel** can be fused (§6), which saves a target and
  a pass.
- **Feedback** nodes own a persistent target (exists). **History** (class T) nodes own a ring of
  N frames (implemented in FX-2 as one RGBA8 atlas texture per node; frames are recorded at a
  fixed 60 per second of engine time, so effects look the same at any frame rate and offline
  renders match; rings are not yet shared between nodes, nor shown in the Monitor panel):
  - The format and scale are set per node: `rgba8` and half resolution by default; full rgba16f
    is opt-in.
  - A ring is shared when several nodes request history of the same upstream node; the longest
    request sets its length.
  - Rings count toward the GPU memory budget (PERFORMANCE.md §6) and appear in the Monitor panel.
- **Half-resolution passes** (bloom, blur, VHS bleed) use pooled targets at 1/2 or 1/4 size,
  declared in metadata (`"pass_scale": [0.5, 0.25, ...]`).
- **No CPU readbacks** in effects. The flash guard's 1×1 mean is a reduction plus a 2-frame-late
  readback with no wait.
- **No GPU copies** in chains: bypass and identity skip pass the upstream texture pointer through
  (exists for bypass).

## 4. Chain operations (document commands)

All of these are single undoable commands built from existing primitives:

| Operation | Built from |
|---|---|
| Insert effect at chain index i | `add_node` + `insert_on_link` (exists) |
| Append to host | `add_node` + relink of host → consumer |
| Remove | `dissolve_node` (exists, reconnects) |
| Reorder | New `move_in_chain(node, new_index)`: relinks three links atomically |
| Copy / paste | The chain (or one effect) goes to the clipboard as node JSON, mappings included. Paste appends, inserts after a row, or replaces the chain with `replace_chain` (one undo step); any layer or the program can be the target. Implemented |
| Bypass / solo | `set_bypass_many` (exists); solo bypasses all others in the chain, and un-solo restores the previous states |
| Insert chain preset | `insert_fragment` + relink (exists) |
| Randomise | One `set_params` command over many params |

## 5. Skipping idle work

ADR-034. For each effect node per frame, the runtime decides "pass through" without touching the
GPU when:
1. it is bypassed (exists), or
2. every parameter named in its `identity` metadata currently resolves, after modulation, to the
   identity value; e.g. Flash with intensity 0 between hits, or Glitch with amount 0.

This makes large prepared chains, and sequencer-driven effects that are "off" most of the time,
free. It is decided after parameter resolution, so a sequencer or LFO that brings `amount` above
0 turns the effect on in the same frame.

Exception: stateful nodes (feedback, history) keep updating their state while they are skipped,
so turning them on shows no stale frame. They declare `"skip_keeps_state": true`, and the runtime
only skips the output composite.

## 6. Optimisations (measured before adoption)

1. **Pass fusion** (later): consecutive class P effects that sample only `src` at the current UV
   (declared `"pointwise": true`, e.g. colour cycle, posterize, grain, channel swap) can be
   generated into one shader at snapshot compile time. Fused PSOs compile on the worker and are
   cached by chain signature; until a PSO is ready the unfused path runs. Adopt only if the
   `bench/` chain benchmark shows a gain larger than 0.2 ms at 1080p for a 6-effect chain.
2. **Resolution scaling:** `scalable` effects render at the node or quality-preset scale (Draft
   0.5, Normal 1.0) and are bilinearly upscaled in the consumer's sample.
3. **Overload ladder** (REALTIME_ENGINE.md §6): scalable effects step down first, then previews.
   - Degradation is shown in the Monitor panel and the global bar. It never changes document
     values.
   - The performer can pin a node to "never scale".

## 7. Integration with the shared parameter / modulation system

Every effect parameter is an ordinary parameter (MODULATION_SYSTEM.md). That gives it all of the
following:
- manual control and keyframes
- LFO, random, MIDI, OSC and audio bands
- cues, sequencer lanes (GLITCH_SEQUENCER.md) and macros

Items added by this supplement (implemented 2026-11-24 as MOD-2, except chain presets storing
macro mappings and Signal ports):
- **Mapping curves** (linear, exponential, logarithmic, S-curve), **smoothing** (one-pole, in ms
  or beats) and **quantisation** (steps) on mappings. These are fields of the Mapping object;
  depth already exists as min/max.
- **FFT bands:** the audio analysis exposes 3 bands plus level today. Extend it to 8 log bands
  plus onset (beat), as modulator sources `audio:band0..7` and `audio:onset`.
- **Macro:** a modulator type `macro` with one manual value (a knob in the FX Chain header) that
  can be mapped to any number of parameters. Chain presets store their macro mappings.
- **Other node outputs:** Signal ports (VISUAL_GRAPH.md §2), e.g. the luminance of a texture as a
  signal. FX-2.

## 8. Open questions

- **O-FXP-1:** should Output FX live inside the Output node (one Output, per-display FX) or as
  graph nodes before it? This depends on O-ARCH-4 (multi-output).
- **O-FXP-2:** hidden sub-graphs for Source FX versus visible subgraph nodes (VISUAL_GRAPH.md §6).
- **O-FXP-3:** should identity skipping be visible (a dimmed node in the graph) or invisible?
