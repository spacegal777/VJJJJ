/*@vjjjj
{ "type": "vjjjj.fx.edge", "name": "Edge", "category": "Composite",
  "description": "Sobel edges, neon outlines, emboss or hard threshold",
  "tags": ["edge", "sobel", "neon", "emboss", "threshold"],
  "inputs": ["src"], "identity": { "mix": 0 },
  "params": [
    { "key": "mode", "type": "enum", "options": ["Sobel", "Neon", "Emboss", "Threshold"], "default": 1 },
    { "key": "strength", "type": "float", "default": 2, "min": 0, "max": 10 },
    { "key": "threshold", "type": "float", "default": 0.5, "min": 0, "max": 1 },
    { "key": "width", "type": "float", "default": 1, "min": 0.5, "max": 6, "label": "width (px)" },
    { "key": "color", "type": "color", "default": [0.2, 1, 0.9, 1] },
    { "key": "keep_source", "type": "float", "default": 0.2, "min": 0, "max": 1 },
    { "key": "mix", "type": "float", "default": 1, "min": 0, "max": 1 }
  ] }
*/
#include "vj.hlsli"

float lum(float2 uv) { return vj_luma(vj_sample(src, uv).rgb); }

float4 main(VJ_PSIn i) : SV_Target {
    float4 c = vj_sample(src, i.uv);
    float2 e = vj_res.zw * width;
    float tl = lum(i.uv + float2(-e.x, -e.y)), t = lum(i.uv + float2(0, -e.y)), tr = lum(i.uv + float2(e.x, -e.y));
    float l = lum(i.uv + float2(-e.x, 0)), r = lum(i.uv + float2(e.x, 0));
    float bl = lum(i.uv + float2(-e.x, e.y)), b = lum(i.uv + float2(0, e.y)), br = lum(i.uv + float2(e.x, e.y));
    float gx = -tl - 2.0 * l - bl + tr + 2.0 * r + br;
    float gy = -tl - 2.0 * t - tr + bl + 2.0 * b + br;
    float g = sqrt(gx * gx + gy * gy) * strength;
    float3 o;
    if (mode == 0) o = g.xxx;
    else if (mode == 1) o = c.rgb * keep_source + color.rgb * smoothstep(threshold * 0.5, threshold * 0.5 + 0.2, g) * 1.5 + c.rgb * g * 0.5;
    else if (mode == 2) o = 0.5 + (gx + gy) * strength * 0.25;
    else o = step(threshold, vj_luma(c.rgb)).xxx * color.rgb;
    return lerp(c, float4(saturate(o), max(c.a, saturate(g))), mix);
}
