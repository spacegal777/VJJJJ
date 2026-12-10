# Visual Graph

Status: **Proposed**.

The visual graph is the single way visuals are described in VJJJJ: video playback, generators,
effects, 3D scene rendering, layers and the final output are all nodes.

## 1. Two representations

| | Document graph (`doc`) | Render plan (`engine/graph`) |
|---|---|---|
| Owner | control thread | render thread (immutable) |
| Purpose | editing, undo, saving | execution |
| Contains | nodes, links, parameter definitions, UI positions | ordered passes, resource handles, bound PSOs, parameter slot indices |
| Mutability | mutable via commands | rebuilt (compiled) on structural change |

The compiler turns the Document graph into a render plan. The render plan never points into the
Document; it carries `ObjectId`s for diagnostics and stable keys for persistent node state.

## 2. Node model

```
NodeType (registered by a module, versioned)
  id: "vjjjj.effect.blur", version: 2
  ports: inputs[], outputs[]   (name, PortType, optional?)
  params: ParamDef[]           (see MODULATION_SYSTEM.md)
  flags: scalable, optional, stateful, time-dependent
  factory -> NodeRuntime

NodeInstance (Document)
  id: ObjectId, type id + version, param values, ui position, label, bypass, enabled
```

Port types:

| Type | Meaning | GPU representation |
|---|---|---|
| `Texture` | 2D image | RGBA16F texture (standard), size from upstream or node settings |
| `Signal` | scalar/vector value per frame | resolved on CPU, uploaded as constants |
| `Geometry` | meshes / instance buffers | GPU buffers (later, M7+) |
| `Scene` | 3D scene reference | Document reference (later) |
| `Audio` | audio analysis stream | analysis snapshot reference (M6) |

Signal ports and parameters are the same thing: connecting a signal output to a parameter is a
modulation mapping (MODULATION_SYSTEM.md). This avoids two parallel systems for "control values".

## 3. Evaluation model

- **Pull, per frame, from the outputs.** Only nodes reachable from an active output (main output,
  recorder, Spout sender, or an open preview) are evaluated. Inactive clips cost nothing beyond
  optional warm-keeping.
- **DAG only** for a single frame. Feedback is explicit: a `Feedback` node outputs *last frame's*
  value of its input, which breaks the cycle. The compiler rejects other cycles with a clear error.
- **Texture sizes** are resolved at compile time (propagated from sources or set per node);
  changes in size cause a resource-class change (Class C edit).
- **Bypass** a node: input 0 passes through (type must match). **Disable**: outputs transparent black.

## 4. Compilation

1. Validate (types, required inputs, cycles, missing node types/plugins) → per-node diagnostics.
2. Reachability from active sinks.
3. Topological sort.
4. Resource planning: transient texture lifetimes → pool allocation with aliasing; persistent
   state keyed by `(NodeId, state descriptor)` carried over from the previous plan when compatible.
5. Pipeline resolution: request shaders/PSOs (cache hit → ready; miss → async job).
6. Parameter slot assignment: every parameter used by the plan gets an index in the frame's
   resolved parameter block.
7. Emit the plan + a readiness set. The plan is published when the readiness set is satisfied.

Prototype does full recompilation on every structural edit (expected to be well under 1 ms for
graphs of a few hundred nodes; to be measured). Incremental compilation is an optimisation for later.

## 5. Live modification guarantees

- Adding/removing/connecting nodes never interrupts output; the swap happens at a frame boundary.
- Stateful nodes keep their state across swaps if their identity and state descriptor are unchanged.
- Shader edits: old shader keeps running until the new one compiled successfully.
- Errors are contained: a node that fails at compile time is rendered as *bypass* (or transparent,
  configurable) and flagged; the rest of the graph keeps running.
- GPU-side faults (TDR/device removed) are a separate, catastrophic class: the engine must recreate
  the device and reload resources from the Document. Not in the prototype; logged as known limitation.

## 6. Subgraphs and components

A graph can be used as a node inside another graph ("component"), exposing selected parameters and
ports. Clips are components. Presets are saved components. Prototype: not required; data model
reserves it (graph references are already `ObjectId`s).

## 7. Shader node format (prototype)

A shader node is an HLSL file with a small metadata block declaring parameters and inputs, e.g.:

```hlsl
// @vjjjj { "inputs": ["src"], "params": { "amount": {"type":"float","default":0.5,"min":0,"max":1} } }
float4 main(PSIn i) : SV_Target { ... }
```

The engine generates the binding prelude (constants struct, bindless texture lookups) so authors
write only the effect. Exact syntax: **Open (O-VG-1)** — JSON-in-comment vs. HLSL annotations vs.
side-car JSON file.

## 7a. Effect metadata and chain views (Proposed)

Shader nodes may declare library metadata (FX_LIBRARY.md §1):
- `category`, `tags`, `description`
- `identity`, `scalable`, `flash`
- `history`, `pass_scale`, `pointwise`, `skip_keeps_state`
- `random: false` on individual parameters

The FX Chain panel shows the computed linear run of single-input effect nodes after a host
(FX_PROCESSING_PIPELINE.md §1). It is a view of the graph; its edits are graph commands.

## 7b. Clean up (automatic layout)

Like DaVinci Resolve's "Clean Up Node Graph". Shift+C, the Graph toolbar or the background menu
rearranges the nodes, or only the selection when two or more nodes are selected. It is one undo
step: Ctrl+Z moves the nodes back. Ordinary node moves are still not undo steps.

The layout is `graph::auto_layout`, which is pure CPU and unit-tested:
1. **Columns.** Data flows left to right. A node's column is the longest path from a source; it
   is then pulled right next to its nearest consumer.
2. **Cycles.** Links that would form a cycle are ignored for the ranking (the document already
   rejects cycles).
3. **Order within a column.** Barycentre sweeps, starting from the output side, with input pin
   order as the tie-break, to reduce crossings.
4. **Height.** Each node is placed so that its output lines up with the input it feeds. The node
   feeding input 0 continues the main line straight; side inputs hang below. Overlaps are
   resolved by an order-keeping least-squares packing.
5. **Placement.** Unconnected sub-graphs are stacked in their old order. Nodes without links go
   in rows at the bottom. The old top-left corner and a 10 px grid in x are kept.

Effects can also be dragged from the FX Browser onto a link in the graph. The link lights up and
the effect (or chain preset) is spliced into it. Dropped on the background, it is added where it
was dropped.

## 8. Open questions

- O-VG-1 shader metadata syntax
- O-VG-2 compute-shader nodes in the prototype, or pixel-shader only first? (Proposed: pixel first,
  compute in M8 with particles.)
- O-VG-3 per-node resolution vs. global "canvas" resolution as default
- O-VG-4 Node type versioning policy: in-place upgrade function vs. keeping old implementations
