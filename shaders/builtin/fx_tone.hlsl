/*@vjjjj
{ "type": "vjjjj.fx.tone", "name": "Monotone / Sepia / Negative", "category": "Retro",
  "description": "The colour modes of a digital effects unit: monotone, sepia, negative, colour negative, solarize and a tinted monotone",
  "tags": ["monotone", "mono", "black and white", "sepia", "negative", "invert", "solarize", "tint", "sony", "z10000", "dse"],
  "inputs": ["src"], "identity": { "amount": 0 },
  "params": [
    { "key": "amount", "type": "float", "default": 1, "min": 0, "max": 1 },
    { "key": "mode", "type": "enum", "options": ["Monotone", "Sepia", "Negative", "Colour negative", "Solarize", "Tinted monotone", "Neon solarize"], "default": 0 },
    { "key": "tint", "type": "color", "default": [0.4, 0.7, 1.0, 1.0] },
    { "key": "threshold", "type": "float", "default": 0.5, "min": 0, "max": 1, "label": "solarize level" },
    { "key": "contrast", "type": "float", "default": 1, "min": 0.3, "max": 3 }
  ] }
*/
#include "vj.hlsli"

float4 main(VJ_PSIn i) : SV_Target {
    float4 orig = vj_sample(src, i.uv);
    float3 c = orig.a > 0 ? orig.rgb / orig.a : orig.rgb;
    c = saturate((c - 0.5) * contrast + 0.5);
    float l = vj_luma(c);
    float3 o;
    switch (mode) {
    case 0: o = l.xxx; break;
    case 1: o = float3(l * 1.07 + 0.05, l * 0.88 + 0.02, l * 0.62); break;
    case 2: o = (1.0 - l).xxx; break;
    case 3: o = 1.0 - c; break;
    case 4: o = lerp(c, 1.0 - c, step(threshold, c)); break; // Sabattier: invert above the level
    case 5: o = l * tint.rgb * 1.3; break;
    default: {
        float3 s = lerp(c, 1.0 - c, step(threshold, c));
        o = vj_hsv2rgb(float3(frac(vj_luma(s) * 2.0 + vj_time.x * 0.05), 1.0, saturate(vj_luma(s) * 2.0)));
        break;
    }
    }
    return lerp(orig, float4(saturate(o) * orig.a, orig.a), amount);
}
