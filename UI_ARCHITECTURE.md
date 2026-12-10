# UI Architecture

Status: **Proposed** (2026-11-23). This design comes from the UX & Visual FX supplement and from
the owner's request: overlapping windows and stacked tabs get in the way, and the layout should
learn from VDMX and Resolume Arena. Nothing here is implemented yet unless marked so.
Workspaces and docking are specified in WORKSPACE_SYSTEM.md.

## 1. Principles

1. **See everything you perform with at once.** The controls used every second must all be
   visible together in the default workspace, side by side and never stacked behind tabs:
   - clip grid
   - layers
   - FX of the target layer
   - preview and program output
   - tempo

   Tabs exist only as an optional grouping that the user creates.
2. **Separate the workflow from the skin.** We study the workflows, not the looks:
   - VDMX: the media bin is separate from the layers, and a bin sends clips to a target layer;
     the interface is built from modules.
   - Arena: a deck grid of clips, layer rows with their own FX, a composition, and FX browsers
     that you drag effects out of.

   The owner will design the final appearance. The UI therefore keeps all styling in one theme
   module (colours, spacing, fonts, corner radii); panels never hard-code colours. The current
   dark ImGui look is a placeholder skin, not a design decision.
3. **One document, many views** (ARCHITECTURE.md §1). Every panel is a view of the single
   Document plus read-only runtime state, so the same data looks the same in every panel:
   - The FX chain panel shows nodes of the graph.
   - The Layers panel shows decks and the Layer Mix.
   - The Media Bin shows `bins`.

   No panel keeps its own copy of content.
4. **Live output never waits for the UI** (REALTIME_ENGINE.md). Changing the layout, switching
   workspaces or opening and closing panels changes only the GUI draw lists; the graph and the
   output are untouched.
5. **No placeholder panels** (CLAUDE.md). A workspace preset lists only panels that exist. The
   3D SPACE preset appears once the scene hierarchy and 3D viewport exist (M10).

## 2. Layers of the UI code

```
shell/dev (ImGui + Win32)
  theme        colours, metrics, fonts          (one place; the owner's design goes here)
  workspace    dockspace, presets, layout save/restore, panel registry   (WORKSPACE_SYSTEM.md)
  panels/      one file per panel: draw(app, ctx) + its own transient UI state
  widgets      fine_drag, thumbnail cell, layer strip, knob, step grid, meters
app  (commands in, read-only views out)
```

Implemented in W-1 (2026-11-24), as a mechanical move with no behaviour change:

| File | Content |
|---|---|
| `gui.cpp` | Set-up, frame, global keys, menus, tempo bar |
| `workspace.cpp` | Dockspace, presets, layouts |
| `theme.hpp` / `theme.cpp` | Every colour and size |
| `gui_common.hpp` | Shared helpers such as `fine_drag` |
| `panels/graph.cpp` | Graph |
| `panels/inspector.cpp` | Inspector and Modulators |
| `panels/output.cpp` | Program, Preview, Monitor, Settings, Log, Shortcuts |
| `panels/timeline_cues.cpp` | Timeline and Cues |
| `panels/clips.cpp` | Media Bin and Layers |

Panels are `Gui` member functions listed in a registry table (`Gui::panels()`: window name and
visibility flag). The sketch below was the original plan.

```cpp
struct Panel {
    const char* id;        // stable ImGui window name, used by saved layouts ("Media Bin")
    const char* title;     // shown in menus and tabs
    bool visible;
    virtual void draw(app::App&, realtime::FrameContext&) = 0;
};
```

## 3. Panel catalogue

| Panel | Exists | Content | Main interactions |
|---|---|---|---|
| Program | yes (W-1) | Final output, always live, with flash-guard and overload indicators | Click: fullscreen on a chosen monitor |
| Preview | yes | Output of the selected node, layer or FX step | Pin to a node |
| Layers | yes | Layer stack with live thumbnails, opacity, blend, A/B, transition; crossfader, master | Click a layer: bin target and FX Chain target; drop clips, FX or files |
| Media Bin | yes | Clip pages, grid, triggers | Click, keys, MIDI/OSC; drag to a layer |
| FX Chain | new (FX-1) | Ordered effects of the target layer, the composition or the output (FX_PROCESSING_PIPELINE.md) | Reorder, bypass, solo, collapse, presets, randomise |
| FX Browser | new (FX-1) | Search, categories, tags, favourites, recent, presets (FX_LIBRARY.md §4) | Drag onto a layer, chain slot, link or node |
| Glitch Sequencer | new (GS-1) | Step lanes driving effects (GLITCH_SEQUENCER.md) | Paint steps, probability, patterns |
| Inspector | yes | Parameters of the selected node, with MIDI/OSC learn and modulation | Fine drag, type in, right-click to map |
| Graph | yes | Node editor (Blender / Node Wrangler style) | See README |
| Modulators | yes | LFO, random, MIDI, OSC and audio sources, plus mappings | Learn, edit |
| Timeline | yes | Beat-based automation | Keys, recording |
| Cues | yes | Parameter scenes | Launch, learn |
| Monitor | yes | Frame timing, GPU time, memory | — |
| Log | yes | Log history | — |
| Theme | yes (UI-T) | Theme packs: every colour, size and font of the GUI, edited live (ADR-037) | Pick a pack, duplicate, edit, save; right-click an entry to reset |
| Node Library | new (W-2) | Node types by category; a dockable version of the Shift+A menu | Drag into the graph |
| 3D Viewport, Scene, Object | later (M10) | — | — |

## 3b. Themes (UI-T, implemented 2026-11-24)

- **Theme values:** every GUI colour, size and font comes from the active theme pack.
  - Panels read `theme::c().<colour>` (`src/shell/dev/theme.hpp`); there are no colour literals in
    panel code.
  - Layout widths that are not part of the look (FX Browser columns) stay constants in
    `theme.hpp`.
- **Packs:** a pack is a folder `%LOCALAPPDATA%\VJJJJ\themes\<name>\` holding `theme.json` and any
  font files it uses (`VJJJJ_THEME_DIR` moves the root).
  - "Default" is built in and read-only.
  - The active pack's name is in `themes\active.txt`.
- **`theme.json`:**
  - `scale`, `fonts.ui{file,size}`, `fonts.japanese{file}`;
  - `style` (ImGuiStyle sizes and `CellRounding`);
  - `imgui` (ImGui colour names);
  - `colors` (VJJJJ colours).
  Colours are `#RRGGBB` or `#RRGGBBAA`. Missing keys take Default values. Unknown keys are kept
  on save. A bad value refuses the whole file, naming the key, and the previous look stays.
- **The Theme panel (View → Theme):**
  - Colour and size edits apply live: they are copied into ImGuiStyle at the next frame boundary.
  - A font, font size or scale change rebuilds the font atlas at the frame boundary. It is applied
    when a font is picked or a slider is released.
  - Edits are saved only with Save. Switching packs with unsaved edits asks first.
  - Delete moves the pack folder to the recycle bin.
- **Code:** `theme_pack.{hpp,cpp}` (library `vjjjj_theme`, unit-tested in `tests/shell`) and
  `panels/theme.cpp`.

## 4. The global bar

The menu bar row stays fixed above the dockspace and holds:
- the menus
- the workspace switcher (LIVE, CREATION, FX LAB, NODE, plus custom ones)
- the tempo controls (implemented)
- the flash-guard state (FX_LIBRARY.md §6)
- the fps and overload readout

Switching workspace is one click or one of F1–F5. Those keys are free today: the cues use 1–9,
the bin uses letters while it has focus, and F11 toggles fullscreen.

## 5. Interaction rules shared by all panels

- **Drag and drop types:**

  | Payload | Content |
  |---|---|
  | `VJ_BIN_SLOT` | Exists |
  | `VJ_FX_TYPE` | Node type id, plus an optional preset |
  | `VJ_FX_PRESET` | Preset file |
  | `VJ_NODE` | Node id |

  Every drop target highlights while a compatible payload hovers over it.
- **Right-click** always opens the context menu of the thing under the mouse. It never starts an
  action on its own. The exceptions are the Alt+RMB and Ctrl+RMB gestures in the graph.
- **Undo:** every edit is a document command, so Ctrl+Z works the same way in every panel.
- **Number fields:** `fine_drag` everywhere (Shift for 0.1×, Shift+Alt for 0.01×, click to
  type).
- **Keyboard focus:** letter keys belong to the focused panel (the bin's slot keys, the graph's
  shortcuts). Global keys are Tab, F1–F5, F11, Ctrl+Z/Y/S and the cue keys 1–9. The cue keys are
  turned off while a panel that uses digits has focus.

## 6. Open questions

- **O-UI-1** (existing): the final UI toolkit. This design keeps Dear ImGui and isolates the
  theme. A later switch (for example Qt) would replace `shell/` only.
- **O-UI-2**: floating panels on other monitors as real OS windows, which needs ImGui
  multi-viewports. See WORKSPACE_SYSTEM.md §6.
- **O-UI-3**: touch-screen or tablet control surfaces (an OSC layout export?). Not in scope yet.
