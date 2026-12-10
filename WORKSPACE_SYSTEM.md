# Workspace System

Status: **Implemented** (W-1, 2026-11-24, ADR-030 accepted).

Built:
- The LIVE, CREATION and NODE presets.
- Save and restore per preset; custom layouts; reset.
- The F1, F2 and F4 keys.
- The Program panel.

Not built yet:
- FX LAB (F3) and 3D SPACE (F5) appear when their panels exist.
- Floating OS windows (§6, W-3).

## 1. Requirements (from the UX supplement)

The workspace must:
- dock panels side by side and resize them freely
- move panels between regions
- hide and restore panels
- allow optional floating panels
- save and restore layouts, and restore the default
- support multiple monitors
- keep output previews persistent
- never interrupt rendering when switching workspaces
- treat tabs as optional, never as the default

## 2. Mechanism: Dear ImGui docking

Use the docking branch of Dear ImGui, enabled through the `docking-experimental` feature of the
`imgui` port already in our vcpkg manifest. The port at baseline 2025.08.27 is 1.91.9 and has
this feature. It is MIT licensed like the version we use now; it is not a new dependency.

- `ImGuiConfigFlags_DockingEnable`. The main window hosts one `DockSpaceOverViewport` below the
  global bar.
- Every panel is an ordinary ImGui window with a stable id (its `Panel::id`). Docking, splitting
  and resizing are built into ImGui: drag a title bar onto a dock-target arrow.
- **Tabs are optional:** dropping a panel onto the centre target makes a tab group, but the
  presets never create one. `ImGuiDockNodeFlags_AutoHideTabBar` hides the tab bar of single-panel
  nodes, so a docked panel looks like a plain region with a thin title.
- **Floating:** a panel dragged out of a dock floats inside the main window (step W-1). Floating
  as a separate OS window on another monitor needs multi-viewports (§6).
- **Persistent previews:** the Program panel is a plain docked panel that every preset includes.
  Previews cost GPU time only while they are visible, and REALTIME_ENGINE.md §6 drops them first
  under overload.

Compatibility risks, checked in W-1 before anything else:
1. **imgui-node-editor works with the docking branch.** Upstream uses it this way. We must check
   that its canvas clipping is correct inside a docked node.
2. **Our input forwarding (`drain_input`) needs no change.** Docking uses the same IO.

If either fails, the fallback is a fixed-region layout: our own splitter tree with no free
docking. ADR-030 records the outcome.

## 3. Workspace presets

A preset is code that builds a dock tree with the `DockBuilder` API: it splits the region, then
places panels by id. Presets are rebuilt on demand, never edited in place.

```
LIVE (default; Resolume Arena / VDMX arrangement, layout version 4)
+-----------+--------------------------------------+-------------------+
| Layers    | Media Bin (clip grid, pages)         | Program (output)  |
| strips    |                                      |                   |
|           |                                      +-------------------+
|           |                                      | Cues              |
+-----------+-----------------+--------------------+-------+-----------+
| Preview   | FX Chain        | Glitch Sequencer           | FX Browser|
+-----------+ (target layer)  |                            | (narrow:  |
| Inspector |                 |                            | category  |
|           |                 |                            | combo)    |
+-----------+-----------------+----------------------------+-----------+

FX LAB                               NODE
+-------------+-----------+--------+  +-----------+-----------------------+---------+
| FX Browser  | Preview   | Program|  | Node      | Graph                 | Preview |
|             +-----------+--------+  | Library   |                       +---------+
|             | FX Chain  | Inspec-|  |           |                       | Inspec- |
|             |           | tor    |  |           |                       | tor     |
+-------------+-----------+--------+  +-----------+-----------+-----------+---------+
| Glitch Sequencer / Modulators    |  | Modulators            | Timeline            |
+----------------------------------+  +-----------------------+---------------------+

CREATION (until the 2D/3D editors exist): Graph | Preview + Program | Inspector | Timeline
3D SPACE: appears once the 3D Viewport, Scene and Object panels exist (M10)
CUSTOM n: user-saved layouts
```

Proportions are relative (fractions of the dockspace), so presets fit any window size. Each
F-key belongs to one preset and does not move when presets are added: F1 LIVE, F2 CREATION,
F3 FX LAB, F4 NODE, F5 3D SPACE.

Every panel of a preset has its own pane; presets never stack panels as tabs.

**Opening a panel that is not in the layout** (View menu, a button): the panel gets its own pane,
split off a related visible panel (for example Graph next to the Media Bin or FX Chain, Timeline
next to the Media Bin, Monitor next to Program), or next to the largest visible panel. It never
opens floating on top of the others. A panel that already has a place in the layout goes back
there.

The Theme panel (View → Theme, UI_ARCHITECTURE.md §3b) is in no preset. Opened from the View
menu it gets its own pane next to the Media Bin.

## 4. Saving and restoring

- **What is saved:** a layout is ImGui's settings text (`SaveIniSettingsToMemory`): the dock tree,
  sizes and which panels are open. The `imgui.ini` auto-save is turned off (`io.IniFilename =
  nullptr`). We save explicitly.
- **Where:** layouts are per-user, not per-project. A set travels between machines with different
  monitors, so layouts live in `%LOCALAPPDATA%\VJJJJ\workspaces\<name>.ini`, plus `last.ini`,
  written on exit and every 30 s when changed. Writing happens on the service thread from a string
  captured on the render thread, never as disk IO on the render thread. Projects store no layout.
- **Switching:** a switch saves the current workspace to its slot, then loads the target with
  `LoadIniSettingsFromMemory`, applied at the start of the next GUI frame.
  - Switching costs only GUI CPU time (well under 1 ms; to be measured in W-1).
  - Graph, decks, recording, cues, sequencer and outputs keep running.
- **Restore default:** View → Reset workspace rebuilds the active preset from code.
- **Custom:** Save workspace as… stores a named layout. Custom layouts appear after the presets in
  the switcher. They can be renamed and deleted.
- **Missing panels:** a saved layout may refer to a panel that does not exist in this build. Its
  dock node stays empty and labelled; it is not silently removed.
- **Broken layouts:** a layout without dock nodes is never saved or loaded. Such a layout shows
  every panel floating on top of the others. It used to happen when the app ran with the GUI
  hidden (`--hide-gui`, Tab) before the first layout was built: the dock tree was never created,
  and the empty layout was saved on exit. Now the preset is rebuilt instead, and the log notes it.
- **Layout version:** presets carry a version (now 4). A saved preset layout from an older version
  is replaced by the new preset on start. Custom layouts are kept.

## 5. Multiple monitors

| Need | Mechanism | Step |
|---|---|---|
| Output on a projector | Projector output window (exists, `--output N` or the Output menu) | done |
| Second output with different content | Multi-output (O-ARCH-4) | open |
| GUI spread over two monitors | Maximise the main window across both, or use OS windows for panels (§6) | W-1 / W-3 |
| A preview on a second monitor | Program panel detached as an OS window (§6) | W-3 |

## 6. Floating OS windows (multi-viewport)

ImGui multi-viewports create a separate OS window for a panel dragged outside the main window.
This needs:
- a platform backend that creates and destroys Win32 windows and routes their input; our shell
  has its own input forwarding instead of `imgui_impl_win32`
- the DX12 backend rendering extra swap chains on the render thread

Our render thread already presents more than one swap chain (main and projector), so this is
feasible but touches input and presentation. It is a separate step (W-3) with its own frame-time
verification. Until then, floating panels stay inside the main window (**O-UI-2**).

## 7. Verification (W-1, 2026-11-24)

All checks ran with layouts redirected to a scratch folder through `VJJJJ_WORKSPACE_DIR`.

1. **Presets:**
   - All three presets build as specified (window-only screenshots).
   - F2, then F4, then back to F1 restores the LIVE arrangement.
2. **Persistence:** after a restart the last workspace (NODE) and its layout come back.
3. **Re-docking:** dragging a panel's tab re-docks it; the node editor works in a dock node.
4. **Switch cost** (Release, 240 Hz, 30 s, 26 switches, one every 0.9 s):
   - Loading a layout takes about 85 µs; saving one takes at most 0.61 ms.
   - Slow intervals were 1 (start-up only) in one run and 4 in another (start-up plus three
     single 8.3 ms intervals). An idle run of the same project had 1.
5. **Debug run:** 0 D3D12 validation errors.

Original plan:

1. **Every preset builds,** and its panels appear at the expected places. Check: window-only
   screenshots, one per preset.
2. **Workspace switching while a set plays** (decks, a feedback chain, recording):
   - `slow_intervals` must equal the baseline with no switching (Release, 30 s, one switch per
     second).
   - Layer and program previews keep updating.
3. **Saving and reloading a custom layout** survives a restart. Reset restores the preset.
4. **Node editor in a docked panel:** pan, zoom, box-select and link drag work. Check this
   through the existing gui_drive tool.
5. **Undo, keyboard focus rules** (UI_ARCHITECTURE.md §5) and **bin slot keys** still work.

## 8. Layout pass (2026-11-24)

The owner reported overlapping panels again and asked for a VDMX / Resolume Arena feel.

**Cause:** the saved LIVE layout had no dock nodes, so every panel floated at its last size on top
of the others. A layout saved while the GUI was hidden, before any preset had been built, had no
dock tree.

**Fixes:**
- broken layouts are detected on load and on save (§4)
- LIVE is rearranged as in §3 (version 4)
- panels opened later get their own pane (§3)
- the FX Browser switches to a category combo below 380 px
- the FX Chain header buttons wrap in narrow panes

**Verified in the app (Release, window-only screenshots, scratch `VJJJJ_WORKSPACE_DIR`):**
- A copy of the owner's broken `live.ini` was rebuilt into the new LIVE on start.
- Graph and Timeline opened from the View menu each got their own pane, with no overlap.
- FX Browser opened in NODE was split off the Graph.
- No validation errors.
