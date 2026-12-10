# Project Format

Status: **Proposed** (ADR-015).

## 1. Requirements

- Human-readable and diffable (works with git; inspectable when something breaks).
- Stable IDs so references survive edits, merges and migrations.
- Versioned with explicit, tested migrations.
- Portable: media referenced relative to the project where possible.
- Robust against crashes during live use (autosave, atomic writes).

## 2. Layout

**Implemented (ADR-020):** a project is a single `name.vjjjj` JSON file with the structure in §3.
Media paths are stored relative to the file where possible. The folder layout below remains the
plan for a future "collect project" export.

Originally proposed folder layout:

```
MySet.vjjjj/
  project.json          # the Document (single file at first)
  workspace.json        # UI layout / transient view state (not part of the Document; optional)
  assets/               # optional: copied/collected media, shaders, fonts
  shaders/              # project-local HLSL shader nodes
  cache/                # thumbnails, PSO cache — deletable, never required
  autosave/             # rolling autosaves
```

Open (O-PF-1): single-file container (zip) as an export/"collect project" option only.

## 3. `project.json` structure (sketch)

```json
{
  "format": "vjjjj.project",
  "schemaVersion": 1,
  "appVersion": "0.1.0",
  "settings": { "canvas": [1920, 1080], "fps": 60, "colorSpace": "srgb-linear-internal" },
  "assets":    { "a1f3...": { "kind": "video", "path": "media/loop01.mov", "hash": "xxh3:...", "meta": {} } },
  "graphs":    { "g7c2...": { "name": "Master", "nodes": { ... }, "links": [ ... ] } },
  "params":    { "p91b...": { "owner": "n55e...", "key": "amount", "value": 0.42 } },
  "modulators":{ "m0d1...": { "type": "lfo", "params": { ... } } },
  "mappings":  [ { "id": "...", "source": "m0d1...", "target": "p91b...", "mode": "add", "range": [0, 1] } ],
  "timelines": { },
  "performance": { "decks": [ ], "layers": [ ] }
}
```

Implemented (ADR-020, ADR-023): the file also has `"timeline"` (length, loop, tracks with keys
`[beat, value, interp]`) and `"cues"`:
`{ "id", "name", "fade": beats, "quantize": beats, "midi": {"note", "channel"}, "osc": address,
"values": [ { "node", "param", "value", "snap" } ] }`. Unknown fields inside a cue are preserved.
Media bin pages (ADR-028) are stored in `"bins"`:
`{ "id", "name", "target": deck id, "columns", "slots": [ { "path", "midi": {"note", "channel"},
"osc" } ] }` — an empty `path` is an empty cell; paths are made relative to the project on save like
node media paths. Unknown fields on pages and slots are preserved.

- IDs: 64-bit random, serialized as 16 hex chars. Never reused, and unique across all object kinds
  (nodes, links, modulators, mappings, tracks, cues, media bin pages).
- Node entries store `type` and `typeVersion`; unknown types (missing plugin) are **preserved
  verbatim** and shown as "missing" nodes, never dropped (do not silently remove user data).
- Floats are written with round-trip precision.

## 3a. Planned additions from the UX & Visual FX supplement (Proposed)

- `"sequencers"`: glitch sequencer objects with lanes and patterns (GLITCH_SEQUENCER.md §2).
  Lanes drive parameters through ordinary `modulators` of type `seq` and `mappings`. A pattern
  may have `"midi": {"note": n, "channel": c}` (implemented): that note-on makes it active.
- Node fragments (clipboard, `.vjfx` presets) may carry `"modulators"` and `"mappings"`
  (implemented): the mappings onto the fragment's nodes and the modulators they read.
- Mapping fields `curve` (0–3), `smooth` (seconds), `steps` (levels); implemented, written only
  when not default (MODULATION_SYSTEM.md §2.1). Modulator type `macro` with param `value`.
- A bin slot field `fx` holds a node fragment for Source FX (FX-2).
- Not in the project:
  - workspace layouts, favourites and recents (per-user, `%LOCALAPPDATA%\VJJJJ`)
  - FX and chain presets (`.vjfx` node-fragment files in `Documents\VJJJJ\FX Presets`)
  - sequence exports (`.vjseq`)

## 4. Versioning and migration

- `schemaVersion` is a single integer for the document structure. Each node type also has its own
  `typeVersion` with per-type upgrade functions.
- Migrations are pure functions `json(vN) -> json(vN+1)`, applied in sequence on load, each covered
  by a fixture test (old file in `tests/fixtures/project/vN/` → expected result).
- Files from a *newer* app version open read-only with a warning.
- Saving always writes the current version; the original is kept as `project.json.bak-vN` on first
  migrated save.

## 5. Safe saving

Write to `project.json.tmp`, flush, then atomic replace (`ReplaceFileW` / `MoveFileExW`). Autosave
runs on the IO thread from an immutable Document copy (the Document is cheap to snapshot thanks to
persistent/structural sharing or a fast copy — Open O-PF-2), so saving never stalls the control
thread noticeably and never touches the render thread.

## 6. Presets

A preset is a serialized component (subgraph + exposed parameters) or a parameter set, using the
same JSON object schemas, stored as `.vjjjjpreset` files.

## 7. Open questions

- O-PF-1 zip container
- O-PF-2 Document snapshot strategy for async save
- O-PF-3 Binary side-car for large data (e.g. recorded automation, baked geometry)?
- O-PF-4 Media relinking UI/strategy (by hash, by name, search paths)
