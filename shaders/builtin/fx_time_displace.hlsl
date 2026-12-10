/*@vjjjj
{ "type": "vjjjj.fx.time_displace", "name": "Time Displace", "category": "Time", "history": 32, "history_scale": 0.5,
  "description": "Bright (or dark, noisy, mapped) areas lag behind in time: ghostly, liquid motion",
  "tags": ["time", "displace", "lag", "ghost", "drug", "history"],
  "inputs": ["src", "map"], "identity": { "depth": 0 },
  "params": [
    { "key": "depth", "type": "float", "default": 20, "min": 0, "max": 31, "label": "depth (1/60 s)" },
    { "key": "source", "type": "enum", "options": ["Brightness", "Darkness", "Noise", "Map input"], "default": 0 },
    { "key": "noise_scale", "type": "float", "default": 2, "min": 0.5, "max": 20 },
    { "key": "noise_speed", "type": "float", "default": 0.2, "min": 0, "max": 2 }
  ] }
*/
#include "vj.hlsli"

float4 main(VJ_PSIn i) : SV_Target {
    float4 now = vj_sample(src, i.uv);
    float t;
    if (source == 0) t = vj_luma(now.rgb);
    else if (source == 1) t = 1.0 - vj_luma(now.rgb);
    else if (source == 2) t = vj_fbm(i.uv * noise_scale + vj_time.x * noise_speed, 4);
    else t = vj_luma(vj_sample(map, i.uv).rgb);
    float age = saturate(t) * depth;
    return age < 0.5 ? now : vj_history_frame(i.uv, age);
}
