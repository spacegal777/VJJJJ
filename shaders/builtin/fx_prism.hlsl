/*@vjjjj
{ "type": "vjjjj.fx.prism", "name": "Prism", "category": "Psychedelic",
  "description": "Light split into a spectrum: every edge grows rainbow fringes, outwards from the centre, along the shapes or in a spin",
  "tags": ["prism", "spectrum", "rainbow", "dispersion", "chromatic aberration", "refraction", "psychedelic", "drug movie"],
  "inputs": ["src"], "identity": { "amount": 0 },
  "params": [
    { "key": "amount", "type": "float", "default": 1, "min": 0, "max": 1 },
    { "key": "spread", "type": "float", "default": 0.035, "min": 0, "max": 0.15 },
    { "key": "direction", "type": "enum", "options": ["Outwards", "Along the shapes", "Sideways", "Spin"], "default": 0 },
    { "key": "samples", "type": "int", "default": 10, "min": 3, "max": 24, "label": "spectrum steps" },
    { "key": "wobble", "type": "float", "default": 0.3, "min": 0, "max": 3, "integrate": true },
    { "key": "vividness", "type": "float", "default": 1.3, "min": 0, "max": 3, "label": "saturation" },
    { "key": "center", "type": "vec2", "default": [0, 0], "min": -0.5, "max": 0.5 }
  ] }
*/
#include "vj.hlsli"

// Weights of one wavelength (0 = red end, 1 = violet end) on red, green and blue.
float3 pr_band(float t) {
    return saturate(float3(1.0 - abs(t - 0.05) * 3.0, 1.0 - abs(t - 0.45) * 3.0, 1.0 - abs(t - 0.85) * 3.0)) + float3(0.15 * saturate(1.0 - abs(t - 0.95) * 6.0), 0, 0);
}

float4 main(VJ_PSIn i) : SV_Target {
    float4 pic = vj_sample(src, i.uv);
    float2 p = vj_centered(i.uv) - center;
    float2 dir;
    if (direction == 0) dir = p;
    else if (direction == 2) dir = float2(1, 0);
    else if (direction == 3) dir = float2(-p.y, p.x);
    else {
        float2 e = vj_res.zw * 2.0;
        dir = float2(vj_luma(vj_sample(src, i.uv + float2(e.x, 0)).rgb) - vj_luma(vj_sample(src, i.uv - float2(e.x, 0)).rgb),
                     vj_luma(vj_sample(src, i.uv + float2(0, e.y)).rgb) - vj_luma(vj_sample(src, i.uv - float2(0, e.y)).rgb));
        dir = dir / max(length(dir), 0.05);
    }
    dir *= spread * (1.0 + 0.3 * sin(wobble_phase * VJ_TAU));
    float3 acc = 0, wsum = 0;
    [loop] for (int k = 0; k < samples; ++k) {
        float t = k / max(samples - 1.0, 1.0);
        float3 w = pr_band(t);
        float2 q = p + dir * (t - 0.5) * 2.0;
        acc += vj_sample(src, vj_mirror(vj_uncentered(q + center))).rgb * w;
        wsum += w;
    }
    float3 o = acc / max(wsum, 1e-4);
    float l = vj_luma(o);
    o = max(lerp(l.xxx, o, vividness), 0);
    return lerp(pic, float4(o, pic.a), amount);
}
