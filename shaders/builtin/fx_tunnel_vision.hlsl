/*@vjjjj
{ "type": "vjjjj.fx.tunnel_vision", "name": "Tunnel Vision", "category": "Psychedelic",
  "description": "The edges of sight close in: a blurred, dark, colour-fringed rim that pulses with the beat, a heartbeat or slow breathing",
  "tags": ["tunnel vision", "vignette", "heartbeat", "pulse", "panic", "faint", "blur", "psychedelic", "drug movie"],
  "inputs": ["src"], "identity": { "amount": 0 },
  "params": [
    { "key": "amount", "type": "float", "default": 1, "min": 0, "max": 1 },
    { "key": "radius", "type": "float", "default": 0.42, "min": 0.05, "max": 1.2, "label": "clear area" },
    { "key": "softness", "type": "float", "default": 0.35, "min": 0.02, "max": 1 },
    { "key": "rhythm", "type": "enum", "options": ["Beat", "Heartbeat (lub-dub)", "Slow breathing", "Steady"], "default": 1 },
    { "key": "pulse", "type": "float", "default": 0.5, "min": 0, "max": 1, "label": "pulse strength" },
    { "key": "zoom_pulse", "type": "float", "default": 0.025, "min": 0, "max": 0.15, "label": "zoom on pulse" },
    { "key": "blur", "type": "float", "default": 0.6, "min": 0, "max": 1, "label": "edge blur" },
    { "key": "darken", "type": "float", "default": 0.85, "min": 0, "max": 1 },
    { "key": "fringe", "type": "float", "default": 0.4, "min": 0, "max": 1, "label": "colour fringe" },
    { "key": "tint", "type": "color", "default": [0.18, 0.0, 0.04, 1.0], "label": "edge colour" },
    { "key": "center", "type": "vec2", "default": [0, 0], "min": -0.5, "max": 0.5 }
  ] }
*/
#include "vj.hlsli"

float tv_pulse() {
    float b = frac(vj_time.z);
    if (rhythm == 0) return exp(-b * 6.0);
    if (rhythm == 1) return exp(-b * 9.0) + (b > 0.22 ? 0.65 * exp(-(b - 0.22) * 9.0) : 0.0); // lub ... dub
    if (rhythm == 2) return 0.5 + 0.5 * sin(vj_time.x * VJ_TAU / 5.0);
    return 0.0;
}

float4 main(VJ_PSIn i) : SV_Target {
    float4 pic = vj_sample(src, i.uv);
    float pv = tv_pulse() * pulse;
    float2 p = vj_centered(i.uv) - center;
    p /= 1.0 + zoom_pulse * pv;                       // the world lurches closer on each pulse
    float r = length(p);
    float rad = radius * (1.0 - 0.35 * pv);           // and the rim closes in
    float m = smoothstep(rad, rad + softness, r);     // 0 in the clear centre, 1 at the rim
    // radial blur towards the rim, with red and blue pulled apart
    float2 dir = p * 0.04 * blur * m;
    float3 acc = 0;
    [unroll] for (int k = 0; k < 8; ++k) {
        float f = k / 7.0;
        float2 q = p - dir * f;
        acc.r += vj_sample(src, vj_uncentered(q * (1.0 + fringe * 0.02 * m) + center)).r;
        acc.g += vj_sample(src, vj_uncentered(q + center)).g;
        acc.b += vj_sample(src, vj_uncentered(q * (1.0 - fringe * 0.02 * m) + center)).b;
    }
    float3 o = acc / 8.0;
    o = lerp(o, tint.rgb, m * darken);
    return lerp(pic, float4(o, max(pic.a, m * darken)), amount);
}
