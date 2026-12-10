# Writing VJJJJ shaders

Every effect, generator and mixer in VJJJJ is an HLSL pixel shader with a metadata block. Your own
shaders work the same way: add a **Shader File** node, choose your `.hlsl` file, and edit it while the
show runs. Saving the file recompiles it in the background; if it fails to compile, the error is
shown on the node and the last working version keeps running.

## Minimal example

```hlsl
/*@vjjjj
{ "name": "Ripple", "inputs": ["src"],
  "params": [
    { "key": "strength", "type": "float", "default": 0.02, "min": 0, "max": 0.2 },
    { "key": "tint", "type": "color", "default": [1, 1, 1, 1] }
  ] }
*/
float4 main(VJ_PSIn i) : SV_Target {
    float2 d = i.uv - 0.5;
    float2 uv = i.uv + normalize(d) * sin(length(d) * 40.0 - vj_time.x * 4.0) * strength;
    return vj_sample(src, uv) * tint;
}
```

## Metadata

| Field | Meaning |
|---|---|
| `name`, `category` | Shown in the editor |
| `inputs` | Texture inputs, in order (max 6). Each becomes a `Texture2D` with that name |
| `params` | Parameters (max 32). Each becomes a macro with its `key` as the name |
| `passes` | Run the shader N times; pass `vj_pass` reads the previous pass from `vj_pass_in` |
| `feedback` | `true`: `vj_prev` holds this node's output from the previous frame |
| `format` | `"rgba16f"` (default) or `"rgba8"` |
| `category` | FX library category: `Flash`, `Grain`, `Glitch`, `3D Space`, `Psychedelic`, `Retro`, `Time`, `Composite` (these appear in the FX Browser and FX Chain) |
| `tags`, `description` | Search words and a one-line description for the FX Browser |
| `identity` | Parameter values at which the effect returns its input unchanged, e.g. `{"amount": 0}`: the engine then skips it (no GPU work). Ignored for feedback shaders |
| `flash` | `true` if the effect can flash rapidly (marked in the browser; see the flash guard) |
| `scalable` | May run at reduced resolution under load (reserved) |
| `history`, `history_scale` | Keep the last N (max 64) frames of input 0, recorded 60 times per second of engine time at `history_scale` of the canvas (default 0.5, RGBA8). Read them with `vj_history_frame(uv, age)` (see below). Single-pass pixel shaders only, not with `feedback` |
| `state`, `state_scale` | `true`: a simulation effect with a persistent RGBA16F state at `state_scale` (0.1–1) of the canvas (ADR-046). Each frame the shader runs as N simulation steps (`vj_stage_display` false; `vj_prev` = the state after the previous step, `vj_pass` = step index, return the new state) and then once as the display pass (`vj_stage_display` true; `vj_prev` = the final state, return the picture). A float parameter named `steps` sets steps per 1/60 s of engine time (max 48 per frame); without it, one step per frame. State starts at zero. Single-pass pixel shaders only, not with `feedback` or `history` |

Per parameter, `"random": false` keeps it out of Randomise.

**Wipes:** `#include "vj_wipe.hlsli"` gives the 30 wipe patterns used by the Wipe node, clip deck
transitions and the Layer Mix crossfader: `vj_wipe_field(uv, pattern, center, count)`, then
`vj_wipe_mask(field, progress, softness)` and `vj_wipe_border(...)`. Its identifiers start with
`w_` so they never clash with parameter macros.

**Shared code:** `#include "vj.hlsli"` pulls in `shaders/lib/vj.hlsli`. It has hashes,
value noise, fbm, colour conversions, the cosine palette, rotation, mirrored repeat and centred
coordinates; every name starts with `vj_`. Editing a file in `shaders/lib` rebuilds the shaders
that include it.

Parameter types: `float`, `int`, `bool`, `color` (float4), `vec2`, `enum` (with `"options"`).

**Speeds that can change live without jumps:** add `"integrate": true` to a `float` parameter.
The engine then accumulates it over time and your shader gets `<key>_phase` (the integral over
seconds) and `<key>_beat_phase` (over beats) besides `<key>` itself. Use `spin_phase` instead of
`vj_time.x * spin`: with `vj_time.x * spin`, every change of `spin` makes the animation jump,
because the whole elapsed time is multiplied by the new speed.

```hlsl
{ "key": "spin", "type": "float", "default": 0.1, "min": -2, "max": 2, "integrate": true }
...
float a = spin_phase * 6.2831853;   // turns per second, smooth when spin changes
```
Every parameter can be animated by modulators, MIDI and OSC (right-click it in the Inspector).

## Built-in values

| Name | Content |
|---|---|
| `vj_res` | xy = output size in pixels, zw = 1 / size |
| `vj_time` | x = seconds, y = frame delta, z = beats, w = BPM |
| `vj_audio` | x = low, y = mid, z = high, w = level (from the audio analysis) |
| `vj_misc` | x = pass index, y = frame number (z, w: used by history shaders) |
| `vj_history_frame(uv, age)` | history shaders: input 0 as it was `age` sixtieths of a second ago (fractional ages blend two frames; age 0 is the newest recorded frame, so use the input itself for the sharpest present) |
| `vj_clamp`, `vj_wrap` | linear samplers |
| `vj_sample(tex, uv)` | sample with clamping |

Unconnected inputs read as transparent black. Colours are premultiplied alpha.
Parameter names must not collide with HLSL keywords or intrinsics (`line`, `step`, `length`, ...),
**or with any other identifier in your shader** (struct fields, locals), because they are
implemented as macros.

## Particle and mesh pipelines

`"pipeline": "particles"`: write `cs_main` (`[numthreads(256,1,1)]`, updates
`RWStructuredBuffer<YourParticle> vj_buffer : register(u0)`), plus `vs_main(uint vid : SV_VertexID,
uint iid : SV_InstanceID)` and `ps_main`, which draw 6 vertices per particle additively and read
`StructuredBuffer<YourParticle> vj_particles : register(t6)`. A `count` parameter sets the number of
particles (the buffer starts zero-filled). See `builtin/particles.hlsl`.

`"pipeline": "mesh"`: `vs_main`/`ps_main` with a depth buffer; geometry comes from `SV_VertexID`
(a `segments` parameter gives segments² quads) and `SV_InstanceID` (a `grid` parameter gives
grid² instances). See `builtin/mesh.hlsl`.

`"pipeline": "compute2d"`: for effects that rearrange whole lines, such as pixel sorting. Write
`cs_main` with `[numthreads(1024,1,1)]`; it is dispatched as `(ceil(L / 2048), L, 1)` groups with
`L = max(width, height)` (return early for lines you do not need). It writes one `uint` per canvas
pixel to `RWStructuredBuffer<uint> vj_buf_out` (u0). Then the full-screen pixel shader `main` runs
and reads the same buffer as `StructuredBuffer<uint> vj_buf` (t6). Inputs are available to both
as usual. See `builtin/fx_pixel_sort.hlsl`.

`builtin/` holds the shaders that make up VJJJJ's standard node library; `examples/` holds samples.
