/*@vjjjj
{ "type": "vjjjj.fx.trails", "name": "Psychedelic Trails", "category": "Psychedelic", "feedback": true,
  "description": "Colour-shifting echoes that zoom, rotate and fade: classic trippy feedback trails",
  "tags": ["trails", "feedback", "echo", "psychedelic", "drug movie"],
  "inputs": ["src"],
  "params": [
    { "key": "decay", "type": "float", "default": 0.92, "min": 0, "max": 0.995 },
    { "key": "zoom", "type": "float", "default": 1.015, "min": 0.9, "max": 1.1 },
    { "key": "rotate", "type": "float", "default": 0.003, "min": -0.05, "max": 0.05 },
    { "key": "hue_step", "type": "float", "default": 0.02, "min": -0.2, "max": 0.2, "label": "hue / frame" },
    { "key": "saturate_boost", "type": "float", "default": 0.05, "min": 0, "max": 0.5, "label": "saturation boost" },
    { "key": "mode", "type": "enum", "options": ["Max", "Add", "Screen", "Behind"], "default": 0 },
    { "key": "drift", "type": "vec2", "default": [0, 0], "min": -0.02, "max": 0.02 }
  ] }
*/
#include "vj.hlsli"

float4 main(VJ_PSIn i) : SV_Target {
    float2 p = vj_centered(i.uv);
    p = vj_rot(p, rotate * VJ_TAU) / max(zoom, 1e-3);
    float2 uv = vj_uncentered(p) - drift;
    float4 prev = (any(uv < 0.0) || any(uv > 1.0)) ? 0 : vj_sample(vj_prev, uv);
    float3 hsv = vj_rgb2hsv(prev.rgb / max(prev.a, 1e-4));
    hsv.x = frac(hsv.x + hue_step);
    hsv.y = saturate(hsv.y + saturate_boost);
    prev = float4(vj_hsv2rgb(hsv) * prev.a, prev.a) * decay;
    float4 s = vj_sample(src, i.uv);
    if (mode == 0) return max(s, prev);
    if (mode == 1) return s + prev;
    if (mode == 2) return s + prev - s * prev;
    return s + prev * (1.0 - s.a);
}
