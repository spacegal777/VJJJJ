/*@vjjjj
{ "type": "vjjjj.fx.block_glitch", "name": "Block Glitch", "category": "Glitch",
  "description": "Macroblock corruption: displaced blocks, bit-crushed colour, blocky pixel displacement",
  "tags": ["macroblock", "bitcrush", "glitch", "breakcore", "digital"],
  "inputs": ["src"], "identity": { "amount": 0 },
  "params": [
    { "key": "amount", "type": "float", "default": 0.4, "min": 0, "max": 1 },
    { "key": "block", "type": "float", "default": 32, "min": 4, "max": 256, "label": "block (px)" },
    { "key": "rate", "type": "float", "default": 10, "min": 0, "max": 60, "label": "changes / s" },
    { "key": "displace", "type": "float", "default": 0.5, "min": 0, "max": 1 },
    { "key": "crush", "type": "int", "default": 6, "min": 1, "max": 32, "label": "bitcrush levels" },
    { "key": "color_noise", "type": "float", "default": 0.3, "min": 0, "max": 1 },
    { "key": "seed", "type": "float", "default": 0, "min": 0, "max": 100, "random": false }
  ] }
*/
#include "vj.hlsli"

float4 main(VJ_PSIn i) : SV_Target {
    float tick = floor(vj_time.x * rate) + seed * 23.0;
    float2 px = i.uv * vj_res.xy;
    float2 b = floor(px / block);
    // big blocks and small sub-blocks
    float r1 = vj_hash12(b + tick * 1.3);
    float2 sb = floor(px / max(block * 0.25, 2.0));
    float r2 = vj_hash12(sb + tick * 2.1);
    float4 c = vj_sample(src, i.uv);
    if (r1 < amount * 0.5) {
        float2 off = (vj_hash22(b + tick) - 0.5) * displace * 0.25;
        float2 uv = (b * block + block * 0.5) / vj_res.xy;               // block-quantised sample
        uv = lerp(i.uv, uv, r2 < 0.5 ? 1.0 : 0.0) + off;
        c = vj_sample(src, frac(uv));
        float lv = max(crush, 1);
        c.rgb = floor(c.rgb * lv) / lv;
        if (vj_hash11(r1 * 77.0) < color_noise) c.rgb = vj_hsv2rgb(float3(r2, 0.8, max(c.r, max(c.g, c.b))));
    } else if (r2 < amount * 0.1) {
        c.rgb = c.gbr;
    }
    return c;
}
