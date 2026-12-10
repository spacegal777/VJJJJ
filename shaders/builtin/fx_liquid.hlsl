/*@vjjjj
{ "type": "vjjjj.fx.liquid", "name": "Liquid / Acid Warp", "category": "Psychedelic", "feedback": true,
  "description": "Liquid melt and acid warp: the picture flows through animated noise and melts into its own trails",
  "tags": ["liquid", "acid", "melt", "psychedelic", "drug movie", "warp"],
  "inputs": ["src"],
  "params": [
    { "key": "amount", "type": "float", "default": 0.04, "min": 0, "max": 0.3, "label": "warp" },
    { "key": "scale", "type": "float", "default": 3, "min": 0.2, "max": 20 },
    { "key": "speed", "type": "float", "default": 0.2, "min": -2, "max": 2, "integrate": true },
    { "key": "melt", "type": "float", "default": 0.6, "min": 0, "max": 0.99, "label": "melt (feedback)" },
    { "key": "drip", "type": "float", "default": 0.002, "min": -0.02, "max": 0.02 },
    { "key": "hue_drift", "type": "float", "default": 0.01, "min": -0.1, "max": 0.1 },
    { "key": "audio", "type": "float", "default": 0, "min": 0, "max": 2, "label": "audio warp" }
  ] }
*/
#include "vj.hlsli"

float2 flow(float2 uv, float t) {
    float2 q = float2(vj_fbm(uv * scale + float2(0.0, t), 4), vj_fbm(uv * scale + float2(5.2, 1.3 - t), 4));
    float2 r = float2(vj_fbm(uv * scale + 4.0 * q + float2(1.7, 9.2) + t * 0.5, 4), vj_fbm(uv * scale + 4.0 * q + float2(8.3, 2.8) - t * 0.5, 4));
    return (r - 0.5) * 2.0;
}

float4 main(VJ_PSIn i) : SV_Target {
    float w = amount * (1.0 + vj_audio.x * audio);
    float2 d = flow(i.uv, speed_phase) * w;
    float4 cur = vj_sample(src, vj_mirror(i.uv + d));
    float4 prev = vj_sample(vj_prev, i.uv + d * 0.5 + float2(0, drip));
    prev.rgb = vj_hue_rotate(prev.rgb, hue_drift);
    // melt: the new picture sinks into what was there, like wet paint
    return lerp(cur, max(cur, prev), melt);
}
