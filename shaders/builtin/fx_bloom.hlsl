/*@vjjjj
{ "type": "vjjjj.fx.bloom", "name": "Bloom / Glow", "category": "Composite", "passes": 3, "scalable": true,
  "description": "Bright parts glow: threshold, wide two-pass blur, added back over the picture",
  "tags": ["bloom", "glow", "light", "blur"],
  "inputs": ["src"], "identity": { "intensity": 0 },
  "params": [
    { "key": "intensity", "type": "float", "default": 1, "min": 0, "max": 4 },
    { "key": "threshold", "type": "float", "default": 0.6, "min": 0, "max": 2 },
    { "key": "radius", "type": "float", "default": 12, "min": 1, "max": 64, "label": "radius (px)" },
    { "key": "tint", "type": "color", "default": [1, 1, 1, 1] }
  ] }
*/
#include "vj.hlsli"

static const float W[7] = { 0.1964825501511404, 0.2969069646728344, 0.09447039785044732, 0.010381362401148057, 0.2969069646728344, 0.09447039785044732, 0.010381362401148057 };

float3 blur(Texture2D t, float2 uv, float2 dir, bool threshold_input) {
    float3 acc = 0;
    for (int k = -6; k <= 6; ++k) {
        float wgt = exp(-float(k * k) / 18.0);
        float3 s = vj_sample(t, uv + dir * k * radius / 6.0).rgb;
        if (threshold_input) s = max(s - threshold, 0.0);
        acc += s * wgt;
    }
    return acc / 7.5199;
}

float4 main(VJ_PSIn i) : SV_Target {
    if (vj_pass == 0) return float4(blur(src, i.uv, float2(vj_res.z, 0), true), 1.0);
    if (vj_pass == 1) return float4(blur(vj_pass_in, i.uv, float2(0, vj_res.w), false), 1.0);
    float4 c = vj_sample(src, i.uv);
    float3 b = vj_sample(vj_pass_in, i.uv).rgb * intensity * tint.rgb;
    return float4(c.rgb + b, max(c.a, saturate(vj_luma(b))));
}
