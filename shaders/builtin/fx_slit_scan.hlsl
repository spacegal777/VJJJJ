/*@vjjjj
{ "type": "vjjjj.fx.slit_scan", "name": "Slit Scan", "category": "Time", "history": 48, "history_scale": 0.4,
  "description": "Each row, column or ring of the picture shows a different moment of the last frames: rubbery, melting time smears",
  "tags": ["slit-scan", "time", "smear", "melt", "drug", "history"],
  "inputs": ["src"], "identity": { "span": 0 },
  "params": [
    { "key": "span", "type": "float", "default": 30, "min": 0, "max": 47, "label": "span (1/60 s)" },
    { "key": "direction", "type": "enum", "options": ["Top to bottom", "Left to right", "Radial", "Noise"], "default": 0 },
    { "key": "invert", "type": "bool", "default": false },
    { "key": "shape", "type": "float", "default": 1, "min": 0.25, "max": 4, "label": "curve" },
    { "key": "noise_scale", "type": "float", "default": 3, "min": 0.5, "max": 20 }
  ] }
*/
#include "vj.hlsli"

float4 main(VJ_PSIn i) : SV_Target {
    float t;
    if (direction == 0) t = i.uv.y;
    else if (direction == 1) t = i.uv.x;
    else if (direction == 2) t = saturate(length(vj_centered(i.uv)) * 1.4);
    else t = vj_fbm(i.uv * noise_scale + vj_time.x * 0.05, 3);
    if (invert) t = 1.0 - t;
    float age = pow(saturate(t), shape) * span;
    // The newest slice uses the full-resolution input, older ones the ring.
    return age < 0.5 ? vj_sample(src, i.uv) : vj_history_frame(i.uv, age);
}
