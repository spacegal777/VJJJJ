/*@vjjjj
{ "type": "vjjjj.fx.film_damage", "name": "Dust, Scratches & Burn", "category": "Grain",
  "description": "Old film: dust specks, vertical scratches, gate weave and film-burn flares",
  "tags": ["film", "dust", "scratches", "burn", "analog"],
  "inputs": ["src"], "identity": { "dust": 0, "scratches": 0, "burn": 0, "weave": 0 },
  "params": [
    { "key": "dust", "type": "float", "default": 0.3, "min": 0, "max": 1 },
    { "key": "scratches", "type": "float", "default": 0.3, "min": 0, "max": 1 },
    { "key": "burn", "type": "float", "default": 0, "min": 0, "max": 1 },
    { "key": "weave", "type": "float", "default": 0.2, "min": 0, "max": 1, "label": "gate weave" },
    { "key": "fps", "type": "float", "default": 18, "min": 1, "max": 60 },
    { "key": "seed", "type": "float", "default": 0, "min": 0, "max": 100, "random": false }
  ] }
*/
#include "vj.hlsli"

float4 main(VJ_PSIn i) : SV_Target {
    float tick = floor(vj_time.x * fps) + seed * 31.0;
    float2 uv = i.uv + (float2(vj_hash11(tick), vj_hash11(tick + 9.0)) - 0.5) * weave * 0.006;
    float4 c = vj_sample(src, uv);
    // dust: sparse dark/bright specks
    float2 cell = floor(i.uv * vj_res.xy / 3.0);
    float d = vj_hash12(cell + tick * 13.1);
    float speck = step(1.0 - dust * 0.004, d);
    c.rgb = lerp(c.rgb, vj_hash11(d * 91.0 + tick) < 0.7 ? 0.05 : 0.9, speck);
    // scratches: a few thin vertical lines that live for some frames
    for (int k = 0; k < 3; ++k) {
        float life = floor(tick / 7.0 + k * 3.3);
        if (vj_hash11(life * 1.7 + k) > scratches) continue;
        float x = vj_hash11(life * 5.3 + k * 11.0) + sin(i.uv.y * 9.0 + life) * 0.002;
        float w = (0.4 + vj_hash11(life + k)) * vj_res.z;
        float line_v = 1.0 - smoothstep(0.0, w, abs(i.uv.x - x));
        c.rgb = lerp(c.rgb, 0.85, line_v * 0.6 * (0.5 + 0.5 * vj_vnoise(float2(i.uv.y * 30.0, life))));
    }
    // burn: hot orange flares from the edges
    if (burn > 0.0) {
        float b = vj_fbm(i.uv * 3.0 + float2(tick * 0.05, 0.0), 4);
        float edge = pow(max(abs(i.uv.x - 0.5), abs(i.uv.y - 0.5)) * 2.0, 3.0);
        float flare = saturate((b + edge * 0.8 - 1.0 + burn * 1.2) * 3.0);
        c.rgb = lerp(c.rgb, float3(1.0, 0.55, 0.15) * (1.5 + b), flare);
        c.a = max(c.a, flare);
    }
    return c;
}
