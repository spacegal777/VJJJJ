/*@vjjjj
{ "type": "vjjjj.fx.breathing", "name": "Breathing Surfaces", "category": "Psychedelic",
  "description": "Walls and faces slowly swell and shrink as if breathing, and fine textures crawl and flow",
  "tags": ["breathing", "breathe", "swell", "crawl", "texture drift", "warp", "organic", "psychedelic", "drug movie", "trip"],
  "inputs": ["src"], "identity": { "amount": 0 },
  "params": [
    { "key": "amount", "type": "float", "default": 0.9, "min": 0, "max": 2 },
    { "key": "size", "type": "float", "default": 2.5, "min": 0.5, "max": 10, "label": "breathing areas (count)" },
    { "key": "speed", "type": "float", "default": 0.25, "min": 0, "max": 2, "integrate": true, "label": "breaths / s" },
    { "key": "beat", "type": "float", "default": 0, "min": 0, "max": 1, "label": "breathe on the beat" },
    { "key": "crawl", "type": "float", "default": 0.35, "min": 0, "max": 1, "label": "texture crawl" },
    { "key": "crawl_scale", "type": "float", "default": 14, "min": 4, "max": 60, "label": "crawl detail" },
    { "key": "crawl_speed", "type": "float", "default": 0.4, "min": 0, "max": 3, "integrate": true },
    { "key": "shimmer", "type": "float", "default": 0.2, "min": 0, "max": 1, "label": "colour shimmer" }
  ] }
*/
#include "vj.hlsli"

// A smooth field of "lungs": each blob of noise swells while its neighbours shrink.
float br_field(float2 p, float t) {
    return vj_vnoise(p + float2(0.0, t * 0.05)) * sin(t * VJ_TAU + vj_vnoise(p * 0.7 + 9.1) * VJ_TAU);
}

float4 main(VJ_PSIn i) : SV_Target {
    float4 pic = vj_sample(src, i.uv);
    float2 p = vj_centered(i.uv);
    float t = speed_phase + beat * 0.5 * (1.0 - frac(vj_time.z)) * (1.0 - frac(vj_time.z));
    // the gradient of the lung field pushes the picture out of swelling areas (they grow)
    float2 q = p * size;
    float e = 0.05;
    float f0 = br_field(q, t);
    float2 grad = float2(br_field(q + float2(e, 0), t) - f0, br_field(q + float2(0, e), t) - f0) / e;
    float2 d = -grad * 0.012 * amount / size;
    // crawl: small, fast flow in the fine detail
    float2 c = p * crawl_scale;
    float2 flow = float2(vj_fbm(c + float2(crawl_speed_phase, 0.0), 3), vj_fbm(c + float2(5.2, -crawl_speed_phase), 3)) - 0.5;
    d += flow * crawl * 0.004 * min(amount, 1.0) * 2.0;
    float2 uv = vj_mirror(i.uv + float2(d.x * vj_res.y / vj_res.x, d.y));
    float4 o = vj_sample(src, uv);
    // a faint colour shimmer where the surface moves
    float m = saturate(length(d) * 120.0);
    o.rgb = lerp(o.rgb, vj_hue_rotate(o.rgb, (f0 * 0.25 + flow.x) * shimmer), saturate(m + shimmer * 0.3) * min(amount, 1.0));
    return o;
}
