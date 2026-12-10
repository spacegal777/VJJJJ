/*@vjjjj
{ "type": "vjjjj.fx.halftone", "name": "Halftone / Dither", "category": "Grain",
  "description": "Print halftone dots or lines, ordered (Bayer) dither, posterize / colour quantisation",
  "tags": ["halftone", "dither", "posterize", "print", "lofi"],
  "inputs": ["src"], "identity": { "mix": 0 },
  "params": [
    { "key": "mode", "type": "enum", "options": ["Dots", "Lines", "Ordered dither", "Posterize"], "default": 0 },
    { "key": "size", "type": "float", "default": 8, "min": 2, "max": 64, "label": "cell (px)" },
    { "key": "angle", "type": "float", "default": 0.25, "min": 0, "max": 1 },
    { "key": "levels", "type": "int", "default": 4, "min": 2, "max": 32 },
    { "key": "colored", "type": "bool", "default": true, "label": "per channel" },
    { "key": "mix", "type": "float", "default": 1, "min": 0, "max": 1 }
  ] }
*/
#include "vj.hlsli"

static const float bayer4[16] = { 0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5 };

float4 main(VJ_PSIn i) : SV_Target {
    float4 c = vj_sample(src, i.uv);
    float3 rgb = c.rgb / max(c.a, 1e-4);
    float3 o;
    float2 px = i.uv * vj_res.xy;
    if (mode <= 1) {
        float2 p = vj_rot(px, angle * VJ_PI);
        float2 cell = frac(p / size) - 0.5;
        float d = mode == 0 ? length(cell) * 2.0 : abs(cell.y) * 2.0;
        float3 v = colored ? rgb : vj_luma(rgb).xxx;
        float3 r = mode == 0 ? sqrt(saturate(v)) : saturate(v);
        float aa = 1.5 / size;
        o = smoothstep(d - aa, d + aa, r);
    } else if (mode == 2) {
        int2 q = int2(px / max(size / 4.0, 1.0)) & 3;
        float th = (bayer4[q.y * 4 + q.x] + 0.5) / 16.0;
        float lv = max(levels - 1, 1);
        float3 v = colored ? rgb : vj_luma(rgb).xxx;
        o = floor(v * lv + th) / lv;
    } else {
        float lv = max(levels - 1, 1);
        float3 v = colored ? rgb : vj_luma(rgb).xxx;
        o = round(v * lv) / lv;
    }
    return lerp(c, float4(saturate(o) * c.a, c.a), mix);
}
