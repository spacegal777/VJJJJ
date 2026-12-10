/*@vjjjj
{ "type": "vjjjj.fx.film_grain", "name": "Film Grain", "category": "Grain",
  "description": "Film / digital grain: size, luma or colour grain, stronger in the shadows or midtones",
  "tags": ["grain", "film", "texture", "analog"],
  "inputs": ["src"], "identity": { "amount": 0 },
  "params": [
    { "key": "amount", "type": "float", "default": 0.25, "min": 0, "max": 1 },
    { "key": "size", "type": "float", "default": 1.5, "min": 1, "max": 12, "label": "size (px)" },
    { "key": "chroma", "type": "float", "default": 0.2, "min": 0, "max": 1, "label": "colour grain" },
    { "key": "response", "type": "enum", "options": ["Even", "Shadows", "Midtones", "Highlights"], "default": 2 },
    { "key": "fps", "type": "float", "default": 24, "min": 0, "max": 120, "label": "grain fps" },
    { "key": "seed", "type": "float", "default": 0, "min": 0, "max": 100, "random": false }
  ] }
*/
#include "vj.hlsli"

float4 main(VJ_PSIn i) : SV_Target {
    float4 c = vj_sample(src, i.uv);
    float tick = fps > 0.0 ? floor(vj_time.x * fps) : 0.0;
    float2 cell = floor(i.uv * vj_res.xy / max(size, 1.0)) + seed * 13.0;
    float g = vj_gauss(cell + tick * 7.31);
    float3 gc = float3(vj_gauss(cell + tick * 3.1 + 101.0), vj_gauss(cell + tick * 5.7 + 202.0), vj_gauss(cell + tick * 1.3 + 303.0));
    float3 grain = lerp(g.xxx, gc, chroma);
    float l = vj_luma(c.rgb / max(c.a, 1e-4));
    float w = 1.0;
    if (response == 1) w = 1.0 - l;
    else if (response == 2) w = 1.0 - abs(l - 0.5) * 2.0;
    else if (response == 3) w = l;
    c.rgb += grain * amount * (0.25 + 0.75 * saturate(w)) * max(c.a, 0.25) * 0.5;
    return float4(max(c.rgb, 0.0), c.a);
}
