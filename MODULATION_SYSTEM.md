# Modulation System

Status: **Proposed**.

Requirement: **every editable parameter** can be edited manually, animated on a timeline, driven by
audio, connected to LFOs/random sources, and mapped to MIDI or OSC — through one mechanism.

## 1. Parameter

```
ParamDef (from node type / object type)
  key: "amount"   type: Float | Int | Bool | Enum | Vec2/3/4 | Color | Trigger | String | AssetRef
  default, min, max, soft range, step, unit, curve (lin/log), smoothing default
  modulatable: bool   (String/AssetRef are not continuously modulatable)

Parameter (Document)
  id: ObjectId (stable, used by mappings and timelines)
  owner: ObjectId + key
  base value          <- what the user sets by hand
```

Mappings and timelines refer to the **parameter ObjectId**, so renaming or moving a node does not
break MIDI mappings or animations.

## 2. Value resolution (per frame, render thread, no allocation)

```
value = base
value = cue_fade(value)                     while a cue launch is fading/holding (implemented: ADR-023)
value = timeline(value)                     if the parameter has a timeline track (replace or add)
for each mapping m in order:
    s = m.source.sample(t)                  normalised 0..1
    s = m.smoothing(s), m.curve(s), m.steps(s)   implemented (MOD-2), in this order
    v = lerp(m.min, m.max, s)
    value = blend(value, v, m.mode, m.amount)   mode: replace | add | multiply | min | max
value = clamp(value, def.min, def.max)      (hard range only)
```

- Resolution happens in the render thread's frame prep step from **snapshots** of all sources, so
  all parameters in a frame see a consistent state.
- The resolved value block is also published back (sampled, lock-free) so the UI can show the
  *effective* value next to the base value (e.g. a ghost slider).
- `Trigger` parameters are edge events (clip launch, reset particle system, tap tempo); they are
  delivered once per frame via an event list, not as a held value.

### 2.1 Mapping shaping (MOD-2, implemented 2026-11-24)

Each mapping has three optional fields, applied to the modulator value before the range:

| Field | Values | Effect |
|---|---|---|
| `smooth` | seconds (0 = off) | One-pole low-pass on engine time: `y += (x - y) · (1 - e^(-dt / smooth))`. A jump in engine time (seek, reset, first frame) snaps to the input, so offline renders are deterministic. |
| `curve` | 0 linear, 1 exponential, 2 logarithmic, 3 S-curve | `x³`, `1 - (1 - x)³`, smootherstep |
| `steps` | 0/1 = off, n ≥ 2 | Rounds to n evenly spaced levels |

Smoothing comes before the curve and the steps, so stepped output always lands on a step. The
Inspector shows the shaped value as a bar beside each mapping.

## 3. Sources (modulators)

| Source | Runs on | Notes |
|---|---|---|
| Manual (base value) | control thread | UI and fast path writes |
| LFO | render (frame prep) | shapes: sine, tri, saw, square, S&H; free or tempo-synced; phase |
| Random / noise | render | seeded → deterministic in offline render |
| Envelope (trigger-driven ADSR) | render | |
| Audio band / level / onset / beat | analysis thread → snapshot | evaluated per frame from latest analysis. Implemented: low, mid, high, level, onset (beat), and 8 log bands 30 Hz–16 kHz (MOD-2) |
| Macro | control thread (manual) | implemented (MOD-2): type `macro`, one `value` 0..1, shown as a knob in the FX Chain header and mapped to any number of parameters |
| BPM / beat phase | analysis or tap / MIDI clock | musical time source |
| MIDI CC / note / pitch bend | MIDI thread → control → value table | 7-bit and 14-bit CC, note velocity, learn |
| OSC address | OSC thread → control → value table | float/int/bool, address patterns |
| Timeline track | render | evaluated at engine time |
| Graph signal output | render | any node's `Signal` output |
| Expression | render | **Open (O-MOD-2)**: small expression language? Deferred |

Modulators are Document objects (with their own parameters — an LFO's rate is itself a modulatable
parameter). Cycles between modulators are detected and rejected.

## 4. MIDI and OSC

- MIDI input via WinMM / Windows MIDI Services (Open O-MOD-3: which API; Windows MIDI Services adds
  MIDI 2.0 and multi-client but is newer). Input callbacks only enqueue timestamped messages.
- OSC over UDP: dedicated socket thread, parses packets/bundles, enqueues.
- **Learn mode**: next incoming message/address is bound to the selected parameter.
- **Soft takeover / pickup** for absolute controllers (avoid value jumps).
- **Feedback out** (motorised faders, controller LEDs, OSC echo): later.
- Mappings are stored in the project; device-specific aliases (controller profiles) are stored
  separately so a project can be moved to another controller (Open O-MOD-4).

## 5. Fast path for manual and MIDI/OSC values

Changing a base value must not trigger snapshot recompilation:

1. Control thread updates the Document parameter (for undo/saving; undo for continuous drags is
   coalesced into one entry per gesture).
2. It writes `(slot, value)` into the render-facing value table (triple-buffered or atomic per
   slot). Slots are assigned by the compiler (VISUAL_GRAPH.md §4).
3. The render thread reads it at the next frame prep.

Target latency from MIDI message receipt to the GPU work that uses it: ≤ 1 frame (+ display latency).

## 6. Recording modulation

Because performance changes are parameter changes, a live performance can be **recorded into a
timeline** (automation recording) as well as into video. This is a key long-term capability; the
data model supports it from the start, the feature is scheduled for M9.

## 7. Open questions

- O-MOD-1 Normalisation convention for sources (0..1 vs -1..1) per type — needs a table.
- O-MOD-2 Expression language (deferred; risk of becoming a scripting system).
- O-MOD-3 MIDI API choice.
- O-MOD-4 Controller profile format.
- O-MOD-5 Should smoothing be per mapping, per parameter, or both? (Proposed: per mapping.)
