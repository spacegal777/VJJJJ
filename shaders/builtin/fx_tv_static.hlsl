/*@vjjjj
{ "type": "vjjjj.fx.tv_static", "name": "TV Static", "category": "Grain",
  "description": "Analog TV snow, pixel noise or Gaussian noise, over or instead of the picture, with a rolling bar",
  "tags": ["noise", "static", "tv", "glitch"],
  "inputs": ["src"], "identity": { "amount": 0 },
  "params": [
    { "key": "amount", "type": "float", "default": 0.4, "min": 0, "max": 1 },
    { "key": "mode", "type": "enum", "options": ["Overlay", "Replace", "Multiply"], "default": 0 },
    { "key": "kind", "type": "enum", "options": ["Snow", "Pixel", "Gaussian"], "default": 0 },
    { "key": "size", "type": "float", "default": 1, "min": 1, "max": 32, "label": "size (px)" },
    { "key": "fps", "type": "float", "default": 60, "min": 1, "max": 120 },
    { "key": "color", "type": "float", "default": 0, "min": 0, "max": 1, "label": "colour" },
    { "key": "bar", "type": "float", "default": 0.3, "min": 0, "max": 1, "label": "rolling bar" }
  ] }
*/
#include "vj.hlsli"

float4 main(VJ_PSIn i) : SV_Target {
    float4 c = vj_sample(src, i.uv);
    float tick = floor(vj_time.x * fps);
    float2 cell = floor(i.uv * vj_res.xy / size);
    float n;
    if (kind == 0) n = vj_hash12(cell + tick * 17.0) * (0.7 + 0.3 * vj_hash11(cell.y + tick));
    else if (kind == 1) n = step(0.5, vj_hash12(cell * 1.3 + tick * 31.0));
    else n = saturate(0.5 + 0.25 * vj_gauss(cell + tick * 11.0));
    float3 s = lerp(n.xxx, float3(vj_hash12(cell + tick + 1.0), vj_hash12(cell + tick + 2.0), vj_hash12(cell + tick + 3.0)), color);
    float rb = bar * smoothstep(0.0, 0.1, frac(i.uv.y + vj_time.x * 0.37)) * smoothstep(0.25, 0.1, frac(i.uv.y + vj_time.x * 0.37));
    s *= 1.0 - rb * 0.6;
    float4 o;
    if (mode == 0) o = float4(c.rgb + (s - 0.5) * 0.8, c.a);
    else if (mode == 1) o = float4(s, 1.0);
    else o = float4(c.rgb * s * 1.6, c.a);
    return lerp(c, float4(max(o.rgb, 0.0), o.a), amount);
}
