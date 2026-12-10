# Plugin System

Status: **Proposed staging; API not designed yet.** Designing a stable native ABI before the engine
exists would be a speculative abstraction, so the plugin system is introduced in stages.

## Stage 1 — Shader plugins (prototype era, M1+)

- An HLSL file with metadata (VISUAL_GRAPH.md §7) becomes a node. Drop it in a shaders folder, it
  appears in the node list and hot-reloads on change.
- Safe: runs in the GPU sandbox of a pixel/compute shader; worst case is a slow or broken shader
  (handled by compile isolation and GPU timing). A pathological infinite loop can still cause a GPU
  timeout (TDR) — documented limitation.
- Covers most "custom effect" needs.

## Stage 2 — Internal module API (M6+)

Engine modules already register node types, modulator types and I/O devices through registries.
Stabilise these interfaces internally first and use them for all built-in features. Only interfaces
proven by several internal users get promoted to a public API.

## Stage 3 — Native plugins (later, Open)

Candidate design:

- DLLs exposing a **C ABI** (`vjjjj_plugin_entry(const VjHostApi*, uint32_t apiVersion)`), with a
  C++ header-only wrapper. C ABI avoids MSVC STL/ABI coupling.
- Plugins declare node types, parameters and GPU work through host-provided interfaces (they
  receive D3D12 command lists and resource handles from the host, never own the device).
- Versioning: semantic versioned API, host supports N-1 major versions.
- Risk: in-process native plugins can crash the live show. Mitigations to evaluate:
  - out-of-process plugins with shared textures (robust, more latency, complex)
  - load-time vetting + crash isolation of non-render plugin work

## Stage 4 — Scripting (Open)

A scripting language (e.g. Lua, JavaScript via QuickJS, or Python) for automation and generators.
Not scheduled. Must not run on the render or audio threads unless it is a strictly bounded
expression subset.

## Interop with other ecosystems (Open)

FFGL (Resolume plugin standard, OpenGL-based) would require GL interop — likely not worth it.
ISF shader import is more attractive (see ADR-004). OpenFX is CPU/offline oriented — not a fit.

## Open questions

- O-PL-1 Is third-party native plugin support a product goal, or is a shader + script ecosystem enough?
- O-PL-2 Out-of-process vs in-process for native plugins.
- O-PL-3 Plugin distribution/signing.
