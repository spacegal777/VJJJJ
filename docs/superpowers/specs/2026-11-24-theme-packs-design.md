# Theme packs and the Theme editor — design (2026-11-24, approved by the owner and implemented)

## Intent

The owner wants to restyle the GUI freely, "like Minecraft texture packs": colours and fonts,
changed without rebuilding. A look is a folder (a *pack*) that can be switched, copied and handed
to someone else. It is edited inside the app with live preview.

## Goals

- Every GUI colour is editable:
  - all ImGui style colours (`ImGuiCol_*`: window, frame, button, header, tab, text, ...);
  - the VJJJJ state colours now in `theme.hpp` (playing, pending, target, record, grid, ...).
- Sizes are editable: rounding, padding, spacing, border sizes, window background alpha and a
  global UI scale.
- Fonts are editable:
  - the main GUI font: a .ttf / .otf / .ttc file from the pack folder or `C:\Windows\Fonts`;
  - its size;
  - the Japanese fallback font, which is merged in so any Latin font still shows Japanese.
- Colour and size edits show immediately, with no Apply step.
- A pack is a folder: `<themes>\<name>\theme.json` plus any font files it uses. Copying the
  folder copies the look.
- The Theme panel can:
  - switch packs;
  - duplicate a pack, rename it and delete it (to the recycle bin);
  - save;
  - revert unsaved edits;
  - open the pack folder in Explorer;
  - reload, picking up edits made to `theme.json` by hand.
- The app remembers the chosen pack across restarts.

## Non-goals

- Images or textures for widgets, icons or backgrounds.
- Sounds.
- Panel layout. Workspaces already cover that.
- Per-project themes. A theme belongs to the machine, not the set.
- Online sharing.

## Anti-goals (a failure even if it "works")

- A theme change disturbs program output (the projector).
  - Colour and size edits must cost nothing.
  - A font change may cost at most one slow GUI frame, and only when it is applied.
- A broken pack locks the owner out of the UI.
  - Unreadable JSON, an unreadable colour or a missing font keeps the previous look, or falls
    back to Default.
  - The panel says what was wrong, and the log does too.
- Silently losing data:
  - unknown fields in `theme.json` survive a save;
  - unsaved edits are not thrown away by switching packs without asking.
- Unreadable defaults: a theme whose text cannot be read (for example text colour = background).
  Mitigation: a "Reset this colour" item per entry, and the built-in Default pack can never be
  broken.

## Constraints

- Shell layer only (`src/shell/dev`). The engine, app and Document do not know about themes.
- No new dependencies. `nlohmann-json` is already in the manifest.
- Dear ImGui is 1.91.9, which has no dynamic font atlas.
  - A font change rebuilds the atlas and recreates the DX12 font texture between frames.
  - That may wait on the GPU once. It is why font edits are applied with a button (or on releasing
    the size slider), not on every frame of a drag.
- Pack files are read and written only on an explicit action: start-up, switch, save, reload,
  duplicate. They follow the path FX presets already use. Nothing polls files every frame.
- Flash safety and every other behaviour are unchanged. Theme values are GUI colours only.
- Automated runs set `VJJJJ_THEME_DIR` to a scratch folder, so the owner's packs are never
  touched (like `VJJJJ_WORKSPACE_DIR`).

## Approaches considered

- **A. Packs + in-app editor (picked by the owner).** The pack folder holds the JSON. The Theme
  panel edits it live and saves into it. Hand-editing the JSON also works (Reload).
- **B. JSON only, edited by hand, reloaded on save.** Smaller, but colours become numbers in a text
  editor; not "free" editing.
- **C. Editor only, stored in the user's settings.** No folders to switch or share; loses the
  texture-pack idea.

## Design

### Where packs live

- Folder: `%LOCALAPPDATA%\VJJJJ\themes\`. `VJJJJ_THEME_DIR` overrides it.
- One subfolder per pack.
- The active pack's name is stored in `themes\active.txt`.
- **Default:**
  - is compiled in (today's development skin) and is read-only;
  - is always first in the list;
  - "Duplicate" is how you start editing.

### `theme.json`

Every key is optional. A missing key takes the Default value. Colours are `#RRGGBB` or `#RRGGBBAA`.

```json
{
  "format": 1,
  "name": "Midnight",
  "scale": 1.0,
  "fonts": {
    "ui":       { "file": "Inter-Regular.ttf", "size": 15 },
    "japanese": { "file": "C:/Windows/Fonts/YuGothM.ttc" }
  },
  "style":  { "WindowRounding": 3, "FrameRounding": 2, "FramePadding": [6, 4], "ItemSpacing": [8, 4] },
  "imgui":  { "WindowBg": "#16161aee", "Button": "#2a2f3aff", "Text": "#e6e6eaff" },
  "colors": { "playing": "#46dc78ff", "pending": "#ffaa28ff", "record": "#ff4040ff" }
}
```

- A font `file` without a folder is looked up in the pack folder first, then in `C:\Windows\Fonts`.
- Unknown keys are kept and written back on save.

### Code shape

- `theme.hpp` keeps its names, but the values become runtime data.
  - Today: `constexpr kPlaying`.
  - New: `theme::c().playing`, a struct of the current palette and sizes.
  - Panel code changes mechanically (about 60 uses).
- One table describes every editable entry: key, label, group, kind (colour / float / vec2), field
  and default. That table drives:
  - JSON reading and writing;
  - the editor rows;
  - Reset.
  Adding a colour later is one line.
- `theme::apply_style()` writes the palette into `ImGuiStyle` every time it changes. The scale is
  applied with `ScaleAllSizes` on a copy of the unscaled style, so scaling twice does not
  compound.
- A pending font request is applied at the frame boundary, before `NewFrame`:
  - the atlas is rebuilt;
  - the DX12 backend font texture is recreated.
- New files:
  - `src/shell/dev/theme_pack.{hpp,cpp}`: pack listing, JSON, defaults table. No ImGui drawing,
    so it is unit-testable.
  - `src/shell/dev/panels/theme.cpp`: the Theme panel.

### The Theme panel (View → Theme)

```
Theme ───────────────────────────────────────────────
 Pack [ Midnight ▼ ]  Duplicate  Rename  Delete  Open folder
 ● unsaved changes     Save   Revert   Reload
 ▾ Fonts   UI [ Inter-Regular.ttf ▼ ] size [15.0]  Japanese [ Yu Gothic ▼ ]  [Apply font]
 ▾ Size    Scale [1.00]  Rounding [3.0]  Padding [6,4]  Spacing [8,4] ...
 ▾ Base    Background ■  Text ■  Button ■  Button hover ■  Header ■  Tab ■ ...
 ▾ States  Playing ■  Pending ■  Target ■  Record ■  Grid ■ ...
 Filter [        ]
```

- Clicking a ■ opens the ImGui colour picker. The change is live.
- Right-clicking an entry offers "Reset to Default".
- Editing the read-only Default pack asks you to duplicate it first ("Save as new pack").
- The panel is added to the workspace presets' panel list and docks like other panels.
- It lives in the existing View menu.

## Tests and checks

- **Unit tests (shell test or a new small test target)** for `theme_pack`:
  - JSON round trip;
  - unknown keys preserved;
  - missing keys take defaults;
  - bad colour strings and bad JSON give errors and do not change the current theme;
  - font lookup order (pack folder, then Windows fonts).
- **In the running app (Release):**
  - duplicate Default, change colours and a font, save;
  - restart: the pack is still active;
  - a broken `theme.json` falls back with a message;
  - screenshot of the VJJJJ window only.
- **Timed run with stats:** confirm no extra slow frames from colour edits, and one at most per
  font apply.

## Docs

- UI_ARCHITECTURE.md (themes section).
- WORKSPACE_SYSTEM.md (the new panel).
- TECHNICAL_DECISIONS.md (ADR-037: theme packs, Accepted).
- KNOWN_LIMITATIONS.md (no image skins, font apply may hitch once).
- ROADMAP.md (a UI-T row and its verification).
- CLAUDE.md (`VJJJJ_THEME_DIR`).

## Calls made by Claude (owner may change)

- **Storage:** packs live under `%LOCALAPPDATA%`, not in the repo or the project file.
- **Default pack:** Default is built in and read-only; editing starts from a duplicate.
- **Edits:** colour and size edits are live. Font edits wait for "Apply font".
- **Saving:** edits are saved only with Save. Switching away from unsaved edits asks.
- **Delete:** deleting a pack moves its folder to the recycle bin.
- **Reload:** hand edits are picked up with Reload, not by watching the file.
- **JSON format:** colour format `#RRGGBBAA`; the JSON groups are `imgui` (ImGui's own colour
  names) and `colors` (VJJJJ states).

## Left to the builder

- **Labels and grouping:** the exact labels and grouping of the ImGui colours.
- **Font texture rebuild:** how to recreate the DX12 font texture in this codebase's backend
  setup.
- **Fonts list:** how to list Windows fonts. Use the directory listing, plus the family name if it
  is cheap to read.
