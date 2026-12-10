/*@vjjjj
{ "type": "vjjjj.fx.rgb_split", "name": "RGB Split", "category": "Glitch",
  "description": "Shift the red, green and blue channels apart: linear, radial (chromatic aberration) or beat-jittered",
  "tags": ["rgb", "chromatic", "glitch", "breakcore"],
  "inputs": ["src"], "identity": { "amount": 0 },
  "params": [
    { "key": "amount", "type": "float", "default": 8, "min": 0, "max": 80, "label": "amount (px)" },
    { "key": "mode", "type": "enum", "options": ["Linear", "Radial"], "default": 0 },
    { "key": "angle", "type": "float", "default": 0, "min": 0, "max": 1 },
    { "key": "jitter", "type": "float", "default": 0, "min": 0, "max": 1, "label": "beat jitter" }
  ] }
*/
#include "vj.hlsli"

float4 main(VJ_PSIn i) : SV_Target {
    float a = amount;
    float ang = angle * VJ_TAU;
    if (jitter > 0.0) {
        float n = floor(vj_time.z * 4.0);
        a *= lerp(1.0, vj_hash11(n) * 2.0, jitter);
        ang += (vj_hash11(n + 5.0) - 0.5) * jitter * VJ_TAU;
    }
    float2 dir = mode == 0 ? float2(cos(ang), sin(ang)) * a * vj_res.zw : (i.uv - 0.5) * a * vj_res.zw * 2.0;
    float4 g = vj_sample(src, i.uv);
    float4 r = vj_sample(src, i.uv + dir);
    float4 b = vj_sample(src, i.uv - dir);
    return float4(r.r, g.g, b.b, max(g.a, max(r.a, b.a)));
}
