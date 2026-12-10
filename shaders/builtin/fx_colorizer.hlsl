/*@vjjjj
{ "type": "vjjjj.fx.colorizer", "name": "Analog Colorizer", "category": "Analog",
  "description": "A video colorizer from the 70s video-art studio: brightness levels sliced into bands, each with its own colour, slowly drifting",
  "tags": ["colorizer", "analog", "video art", "video synth", "posterize", "false colour", "psychedelic", "bands"],
  "inputs": ["src"], "identity": { "amount": 0 },
  "params": [
    { "key": "amount", "type": "float", "default": 1, "min": 0, "max": 1 },
    { "key": "bands", "type": "int", "default": 6, "min": 2, "max": 16 },
    { "key": "softness", "type": "float", "default": 0.15, "min": 0, "max": 1, "label": "band edges" },
    { "key": "spread", "type": "float", "default": 0.7, "min": 0, "max": 2, "label": "hue spread" },
    { "key": "hue", "type": "float", "default": 0.0, "min": 0, "max": 1 },
    { "key": "drift", "type": "float", "default": 0.05, "min": -1, "max": 1, "label": "drift (turns / s)", "integrate": true },
    { "key": "saturation", "type": "float", "default": 0.9, "min": 0, "max": 1 },
    { "key": "keep_luma", "type": "float", "default": 0.6, "min": 0, "max": 1, "label": "keep brightness" },
    { "key": "edge_glow", "type": "float", "default": 0.3, "min": 0, "max": 2, "label": "band edge glow" }
  ] }
*/
#include "vj.hlsli"

float4 main(VJ_PSIn i) : SV_Target {
    float4 c = vj_sample(src, i.uv);
    float l = vj_luma(c.rgb);
    float n = (float)bands;
    float x = l * n;
    float band = floor(x);
    float f = frac(x);
    // soft band edges: blend into the next band over the last part of each step
    float blend = softness > 0 ? smoothstep(1.0 - softness, 1.0, f) : 0.0;
    float h0 = hue + drift_phase + band / n * spread;
    float h1 = hue + drift_phase + (band + 1.0) / n * spread;
    float lv = lerp(1.0, (band + 0.5) / n * 1.4 + 0.2, 1.0 - keep_luma);
    float v = lerp(lv, l * 1.2 + 0.1, keep_luma);
    float3 a = vj_hsv2rgb(float3(frac(h0), saturation, v));
    float3 b = vj_hsv2rgb(float3(frac(h1), saturation, v));
    float3 col = lerp(a, b, blend);
    // a bright line where one band meets the next, like the colorizer's comparator switching
    float edge = 1.0 - smoothstep(0.0, 0.06, min(f, 1.0 - f));
    col += edge * edge_glow * 0.5;
    return lerp(c, float4(saturate(col) * c.a, c.a), amount);
}
