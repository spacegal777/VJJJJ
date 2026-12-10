/*@vjjjj
{ "type": "vjjjj.fx.bit_paint", "name": "Bit / Paint", "category": "Retro",
  "description": "A digital effects unit's bit and paint modes: the picture reduced to a few bits per channel, flat like a painting",
  "tags": ["bit", "paint", "posterize", "digital effector", "sony", "z10000", "dse", "retro", "flat"],
  "inputs": ["src"], "identity": { "amount": 0 },
  "params": [
    { "key": "amount", "type": "float", "default": 1, "min": 0, "max": 1 },
    { "key": "bits", "type": "int", "default": 2, "min": 1, "max": 6, "label": "bits per channel" },
    { "key": "mode", "type": "enum", "options": ["Bit (RGB)", "Paint (luma steps, keep colour)", "Bit (luma only)"], "default": 0 },
    { "key": "smooth", "type": "float", "default": 0.5, "min": 0, "max": 1, "label": "paint smoothing" },
    { "key": "outline", "type": "float", "default": 0, "min": 0, "max": 1 }
  ] }
*/
#include "vj.hlsli"

float3 quant(float3 c, float levels) { return floor(saturate(c) * levels + 0.5) / levels; }

float4 main(VJ_PSIn i) : SV_Target {
    float4 orig = vj_sample(src, i.uv);
    float3 c = orig.rgb;
    // paint smoothing: a small blur first, so flat areas do not shimmer with noise
    if (smooth > 0) {
        float2 px = vj_res.zw * (1.0 + smooth * 2.0);
        float3 acc = c;
        acc += vj_sample(src, i.uv + float2(px.x, 0)).rgb + vj_sample(src, i.uv - float2(px.x, 0)).rgb;
        acc += vj_sample(src, i.uv + float2(0, px.y)).rgb + vj_sample(src, i.uv - float2(0, px.y)).rgb;
        c = lerp(c, acc / 5.0, smooth);
    }
    float levels = exp2((float)bits) - 1.0;
    float3 o;
    if (mode == 0) {
        o = quant(c, levels);
    } else if (mode == 1) {
        float l = vj_luma(c);
        float ql = floor(l * levels + 0.5) / levels;
        o = c * (ql / max(l, 1e-3));
    } else {
        o = quant(vj_luma(c).xxx, levels);
    }
    if (outline > 0) {
        float2 px = vj_res.zw;
        float e = abs(vj_luma(vj_sample(src, i.uv + float2(px.x, 0)).rgb) - vj_luma(vj_sample(src, i.uv - float2(px.x, 0)).rgb)) +
                  abs(vj_luma(vj_sample(src, i.uv + float2(0, px.y)).rgb) - vj_luma(vj_sample(src, i.uv - float2(0, px.y)).rgb));
        o *= 1.0 - outline * smoothstep(0.1, 0.3, e);
    }
    return lerp(orig, float4(o * orig.a, orig.a), amount);
}
