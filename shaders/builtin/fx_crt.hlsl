/*@vjjjj
{ "type": "vjjjj.fx.crt", "name": "CRT", "category": "Retro",
  "description": "CRT monitor: curved glass, scanlines, phosphor mask, glow, interlace flicker and vignette",
  "tags": ["crt", "scanlines", "retro", "monitor", "phosphor"],
  "inputs": ["src"], "identity": { "amount": 0 },
  "params": [
    { "key": "amount", "type": "float", "default": 1, "min": 0, "max": 1 },
    { "key": "curvature", "type": "float", "default": 0.15, "min": 0, "max": 0.6 },
    { "key": "scanlines", "type": "float", "default": 0.5, "min": 0, "max": 1 },
    { "key": "line_count", "type": "float", "default": 360, "min": 60, "max": 1080, "label": "lines" },
    { "key": "mask", "type": "float", "default": 0.3, "min": 0, "max": 1, "label": "phosphor mask" },
    { "key": "glow", "type": "float", "default": 0.3, "min": 0, "max": 1 },
    { "key": "interlace", "type": "float", "default": 0.1, "min": 0, "max": 1 },
    { "key": "vignette", "type": "float", "default": 0.4, "min": 0, "max": 1 }
  ] }
*/
#include "vj.hlsli"

float4 main(VJ_PSIn i) : SV_Target {
    float2 p = i.uv * 2.0 - 1.0;
    p *= 1.0 + curvature * dot(p.yx, p.yx) * 0.5;
    float2 uv = p * 0.5 + 0.5;
    float4 src_c = vj_sample(src, i.uv);
    if (any(uv < 0.0) || any(uv > 1.0)) return lerp(src_c, float4(0, 0, 0, 1), amount);
    float3 c = vj_sample(src, uv).rgb;
    // glow: a cheap 8-tap blur added on top
    float3 g = 0;
    for (int k = 0; k < 8; ++k) {
        float a = k * VJ_TAU / 8.0;
        g += vj_sample(src, uv + float2(cos(a), sin(a)) * vj_res.zw * 4.0).rgb;
    }
    c += g / 8.0 * glow * 0.6;
    float frame = vj_misc.y;
    float sl = 0.5 + 0.5 * cos((uv.y * line_count + (fmod(frame, 2.0) * interlace)) * VJ_TAU);
    c *= lerp(1.0, 0.35 + 0.65 * sl, scanlines);
    int col = int(i.uv.x * vj_res.x) % 3;
    float3 m = col == 0 ? float3(1, 0.7, 0.7) : col == 1 ? float3(0.7, 1, 0.7) : float3(0.7, 0.7, 1);
    c *= lerp(1.0, m * 1.2, mask);
    c *= 1.0 - vignette * pow(dot(p, p) * 0.5, 1.5);
    c *= 1.0 - interlace * 0.05 * fmod(frame, 2.0);
    return lerp(src_c, float4(saturate(c), 1.0), amount);
}
