/*@vjjjj
{ "type": "vjjjj.fx.fractal_zoom", "name": "Fractal Zoom", "category": "Psychedelic",
  "description": "An endless zoom into a Julia set whose orbit traps show the input",
  "tags": ["fractal", "zoom", "julia", "psychedelic", "3d"],
  "inputs": ["src"],
  "params": [
    { "key": "zoom_speed", "type": "float", "default": 0.15, "min": -2, "max": 2, "integrate": true },
    { "key": "julia", "type": "vec2", "default": [-0.745, 0.186], "min": -1.5, "max": 1.5, "label": "julia c" },
    { "key": "iterations", "type": "int", "default": 48, "min": 4, "max": 200 },
    { "key": "trap_scale", "type": "float", "default": 1.5, "min": 0.1, "max": 8 },
    { "key": "spin", "type": "float", "default": 0.02, "min": -1, "max": 1, "integrate": true },
    { "key": "glow", "type": "float", "default": 0.3, "min": 0, "max": 1 },
    { "key": "mix", "type": "float", "default": 1, "min": 0, "max": 1 }
  ] }
*/
#include "vj.hlsli"

float4 main(VJ_PSIn i) : SV_Target {
    float2 p = vj_centered(i.uv) * 3.0;
    // zoom loops every 8x so the picture never runs out of precision
    float z = exp2(-frac(zoom_speed_phase / 3.0) * 3.0);
    p = vj_rot(p, spin_phase * VJ_TAU) * z;
    float2 w = p;
    float trap = 1e9;
    float2 trap_p = 0;
    int it = 0;
    for (it = 0; it < iterations; ++it) {
        w = float2(w.x * w.x - w.y * w.y, 2.0 * w.x * w.y) + julia;
        float d = abs(w.x) + abs(w.y) * 0.5;
        if (d < trap) { trap = d; trap_p = w; }
        if (dot(w, w) > 16.0) break;
    }
    float4 t = vj_sample(src, vj_mirror(trap_p / trap_scale + 0.5));
    float esc = float(it) / max(iterations, 1);
    float4 o = t + glow * esc * esc * float4(t.rgb + 0.3, 1.0) * 0.5;
    float4 s = vj_sample(src, i.uv);
    return lerp(s, o, mix);
}
