# Glitch Sequencer

Status: **Implemented** (GS-1, 2026-11-24, ADR-032). MIDI pattern switching added the same day (right-click a pattern, "Learn MIDI note"). Not built: switch on the next bar, .vjseq files, step painting by drag, per-step parameter locks.

A step sequencer that fires effects in time with the music: breakcore-style rapid FX switching,
beat-locked stutters and probability-driven chaos. Example pattern from the supplement, at 1/16:
RGB Split → Frame Skip → Invert → Pixel Sorting → Random FX.

## 1. Principle: the sequencer is a modulation source

The sequencer does not switch effects by itself. Each **lane** produces a value per frame (a gate
with an envelope, 0..1), and that value reaches effects through the **existing mapping system**
(MODULATION_SYSTEM.md).

So a lane can drive any parameter: an effect's `amount`, Flash intensity, a deck's `active`
clip, a Layer Mix opacity, or a Stutter's `hold`. MIDI learn, curves and depth all work
unchanged, and a sequencer step is no different from an LFO for the renderer: no second control
path.

Combined with identity skipping (FX_PROCESSING_PIPELINE.md §5), an effect that a lane keeps at 0
between hits costs no GPU time.

## 2. Model (Document)

```
Sequencer
  id, name
  steps: 1..64            division: 1/1 .. 1/64 (also triplets 1/12, 1/24)
  swing: 0..0.75          seed: uint (random choices, reproducible)
  playing: bool           sync: "transport" | "free" (free = own start at launch)
  patterns: Pattern[]     active_pattern: index
  lanes: Lane[]

Lane
  id, name, color
  kind: "gate"            value follows the step envelope
      | "pool"            each firing step picks ONE target from a pool (random FX selection)
      | "trigger"         a rising edge per step (for Flash trigger, deck retrigger, cue launch)
  targets: [ { node, param, on_value, off_value } ]   via generated Mappings (see §3)
  envelope: { attack, hold, release }   in steps (fractions allowed)
  input:  none | midi_note | audio_onset | audio_band(k) > threshold

Pattern
  name
  cells[lane][step]: { on: bool, probability: 0..1, velocity: 0..1, ratchet: 1..4 }
```

- **Multiple simultaneous triggers:** lanes are independent, so several fire on the same step.
- **Ratchet:** a cell fires 2–4 sub-hits inside its step (classic breakcore rolls).
- **Probability:** each step's firing is decided by `hash(seed, lane, step, loop_count) <
  probability`. The pattern plays the same on every run, which offline render relies on. Changing
  the seed rerolls it.
- **Pool lanes:** the target is `hash(seed, lane, step, loop_count) mod pool_size`, optionally
  weighted. "Random FX" in the example is a pool lane over RGB Split, Tear, Invert flash and Block
  Glitch.
- **Patterns** are saved in the project and switched live: by click, by MIDI note, or on the next
  bar. They can be exported and imported as `.vjseq` JSON in `Documents\VJJJJ\Sequences\`.

## 3. Lane → parameter wiring

Assigning a target in the sequencer UI creates a modulator of type `seq` with parameters
`sequencer` and `lane`, plus a Mapping from it to the parameter, with min/max = off/on value and
mode Replace or Add.

Everything the mapping system offers then applies: curves, smoothing, depth and MIDI learn of the
depth. Removing the lane removes its modulators and mappings in the same undo step.

This reuses `control::Modulation::evaluate`: a `seq` modulator's value is the lane's current
envelope, computed from beats in the same pass as LFOs. No new per-node code is needed.

## 4. Timing and the render thread

- Lane values are computed on the render thread during modulation evaluation, from the beat clock
  (`beats_`, which already includes nudge and resync). This is a pure function of
  `(beats, pattern, seed, live inputs)`: no allocation and no locks.
- `division` maps beats to steps, `step = floor(beats * steps_per_beat)`. Swing delays odd steps
  by `swing × step_length`.
- **Live inputs:**
  - `midi_note` lanes fire on a rising edge (the same edge logic as cue and bin triggers, ADR-023
    and ADR-028), quantised to the next step or immediately (per lane).
  - `audio_onset` lanes fire on detected onsets, gated by the pattern's `on` cells when "gate by
    pattern" is set, or freely.
- **Visual-frame quantisation:** at 60 fps a 1/32 step at 180 BPM lasts 41.7 ms, about 2.5
  frames. Envelopes are evaluated at frame time, so very short hits still appear for at least
  one frame (minimum hold of one frame; documented).

## 5. UI (Glitch Sequencer panel)

```
 [Pattern A][B][C][+]   steps 16   1/16 ▾   swing 0.00   seed 1234 🎲   ▶ sync: transport
 ─────────────────────────────────────────────────────────────────────────────────────────
 RGB Split   ■ □ □ □  ■ □ ■ □  ■ □ □ □  ■ □ ■ ■    gate   env 0/1/0.5   → RGB Split.amount
 Stutter     □ □ □ ■  □ □ □ ■  □ □ □ ■  □ ■ ■ ■    gate                 → Stutter.hold
 Flash       ■ □ □ □  □ □ □ □  ■ □ □ □  □ □ □ □    trig                 → Flash.trigger
 Random FX   □ ■ □ ■  □ ■ □ ■  □ ■ □ ■  ■ ■ ■ ■    pool(4)              → RGB/Tear/Invert/Block
                         ▲ playhead
```

- **Click** toggles a cell. **Drag** paints. **Right-drag** sets probability (cell brightness),
  and **Shift-drag** sets velocity.
- **Alt-click** cycles ratchet 1–4.
- Dropping an FX Browser entry on a lane name makes it a target: the effect is added to the FX
  Chain target if it is not in the graph yet.
- The panel uses digits for patterns while it has focus (UI_ARCHITECTURE.md §5).

## 6. Verification plan (GS-1)

**Unit tests:**
- The step index from beats holds for every division, including triplets and swing.
- Probability is deterministic for a fixed seed, and pool selection follows its distribution over
  many loops.
- Ratchet sub-steps fire as specified.
- MIDI and onset edges fire once.
- Pattern JSON round-trips, including unknown fields.

**Engine test:** a lane mapped to a Flash intensity yields the expected frame-by-frame output
luminance at a fixed BPM.

**Running app:**
- A 16-step pattern on RGB Split, Stutter and Flash, at 170 BPM.
- `slow_intervals` matches the idle baseline.
- Capture several frames.

## 7. Open questions

- **O-GS-1:** should lanes also be able to switch whole cues or bin slots (a "scene lane")?
  Possible via trigger lanes into deck `active`; a dedicated UI may be nicer.
- **O-GS-2:** a per-step parameter lock, as on Elektron machines (a step sets a specific value,
  not just on/off). This is a natural extension of `velocity`.
