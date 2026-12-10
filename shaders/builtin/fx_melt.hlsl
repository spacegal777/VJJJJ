/*@vjjjj
{ "type": "vjjjj.fx.melt", "name": "Melt / Drip", "category": "Simulation", "state": true, "state_scale": 0.5,
  "description": "The picture melts and drips like hot wax, bright parts first, and slowly pulls itself back together",
  "tags": ["melt", "drip", "wax", "liquid", "gravity", "simulation", "pointer", "psychedelic"],
  "inputs": ["src"],
  "params": [
    { "key": "steps", "type": "float", "default": 1, "min": 0, "max": 4, "label": "speed (steps)", "random": false },
    { "key": "rate", "type": "float", "default": 0.4, "min": 0, "max": 2, "label": "melt speed" },
    { "key": "heat", "type": "float", "default": 0.7, "min": 0, "max": 1, "label": "bright melts first" },
    { "key": "streaks", "type": "float", "default": 40, "min": 4, "max": 300, "label": "drip width" },
    { "key": "recover", "type": "float", "default": 0.1, "min": 0, "max": 1, "label": "pull back" },
    { "key": "angle", "type": "float", "default": 0, "min": -1, "max": 1, "label": "gravity angle" },
    { "key": "origin", "type": "vec2", "default": [0.5, 0.5], "min": 0, "max": 1, "label": "origin (pointer)" },
    { "key": "inject", "type": "bool", "default": false, "label": "heat at origin" },
    { "key": "brush", "type": "float", "default": 0.08, "min": 0.01, "max": 0.4 },
    { "key": "smear", "type": "float", "default": 0.5, "min": 0, "max": 1 },
    { "key": "clear", "type": "bool", "default": false, "random": false }
  ] }
*/
// Simulation state (ADR-046): x = how far this point has dripped (in canvas heights), y = heat.
#include "vj.hlsli"

float2 gravity() { float a = angle * 3.14159265; return float2(sin(a), cos(a)); }

float4 mt_step(float2 uv) {
    if (clear) return 0;
    float4 s = vj_sample(vj_prev, uv);
    float2 g = gravity();
    // the drip front pulls its neighbours along: take the larger of here and just above
    float4 up = vj_sample(vj_prev, uv - g * vj_res.zw * 2.0);
    float dist = max(s.x, up.x * 0.985);
    float luma = vj_luma(vj_sample(src, uv - g * dist).rgb);
    float across = dot(uv, float2(g.y, -g.x));
    float column = 0.3 + 0.7 * vj_vnoise(float2(across * streaks, 0.0));
    float h = s.y * 0.99;
    if (inject) {
        float2 d = (uv - origin) * float2(vj_res.x / vj_res.y, 1);
        h = max(h, smoothstep(brush, 0.0, length(d)));
    }
    float speed = rate * column * lerp(1.0, smoothstep(0.2, 0.9, luma) * 2.0, heat) + h * 2.0;
    dist += speed * 0.002;
    dist -= recover * 0.002 * (1.0 + dist * 4.0);
    return float4(clamp(dist, 0.0, 1.5), h, 0, 0);
}

float4 main(VJ_PSIn i) : SV_Target {
    if (!vj_stage_display) return mt_step(i.uv);
    float2 g = gravity();
    float dist = vj_sample(vj_prev, i.uv).x;
    float4 c = vj_sample(src, i.uv - g * dist);
    // smear: the drip trail is the colour that ran down, averaged along the run
    float4 acc = c;
    [unroll] for (int k = 1; k <= 4; ++k) acc += vj_sample(src, i.uv - g * dist * (1.0 - k * 0.2));
    return lerp(c, acc / 5.0, smear * saturate(dist * 8.0));
}
