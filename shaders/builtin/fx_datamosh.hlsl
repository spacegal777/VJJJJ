/*@vjjjj
{ "type": "vjjjj.fx.datamosh", "name": "Datamosh", "category": "Glitch", "feedback": true,
  "description": "Datamosh-like smear: blocks keep the previous frame and drift along the picture's motion; refresh brings blocks back",
  "tags": ["datamosh", "glitch", "breakcore", "smear", "feedback"],
  "inputs": ["src"],
  "params": [
    { "key": "amount", "type": "float", "default": 0.8, "min": 0, "max": 1 },
    { "key": "block", "type": "float", "default": 16, "min": 2, "max": 128, "label": "block (px)" },
    { "key": "flow", "type": "float", "default": 1, "min": 0, "max": 8, "label": "drift" },
    { "key": "refresh", "type": "float", "default": 0.04, "min": 0, "max": 1, "label": "refresh / frame" },
    { "key": "threshold", "type": "float", "default": 0.08, "min": 0, "max": 1, "label": "change threshold" },
    { "key": "bloom", "type": "float", "default": 0, "min": 0, "max": 1, "label": "bloom (I-frame drop)" }
  ] }
*/
#include "vj.hlsli"

float4 main(VJ_PSIn i) : SV_Target {
    float4 cur = vj_sample(src, i.uv);
    float2 px = i.uv * vj_res.xy;
    float2 b = floor(px / block);
    float2 bc = (b + 0.5) * block / vj_res.xy;
    // block "motion vector": luminance gradient of the current frame at the block centre
    float2 e = vj_res.zw * block * 0.5;
    float gx = vj_luma(vj_sample(src, bc + float2(e.x, 0)).rgb) - vj_luma(vj_sample(src, bc - float2(e.x, 0)).rgb);
    float gy = vj_luma(vj_sample(src, bc + float2(0, e.y)).rgb) - vj_luma(vj_sample(src, bc - float2(0, e.y)).rgb);
    float2 mv = float2(gx, gy) * flow * block * vj_res.zw;
    float4 prev = vj_sample(vj_prev, i.uv - mv);
    if (prev.a <= 0.0 && all(prev.rgb <= 0.0)) return cur; // first frame
    float diff = abs(vj_luma(vj_sample(src, bc).rgb) - vj_luma(vj_sample(vj_prev, bc).rgb));
    float r = vj_hash13(float3(b, vj_misc.y));
    bool keep_prev = r >= refresh && (diff > threshold || bloom > r);
    float4 o = keep_prev ? prev : cur;
    return lerp(cur, o, amount);
}
