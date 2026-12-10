/*@vjjjj
{ "type": "vjjjj.fx.contours", "name": "Acid Contours", "category": "Psychedelic",
  "description": "The picture turns into a flowing contour map: rainbow lines and bands follow its brightness and crawl over it",
  "tags": ["contours", "isolines", "topographic", "bands", "rainbow", "acid", "thermal", "psychedelic", "drug movie"],
  "inputs": ["src"], "identity": { "amount": 0 },
  "params": [
    { "key": "amount", "type": "float", "default": 1, "min": 0, "max": 1 },
    { "key": "bands", "type": "float", "default": 10, "min": 2, "max": 60 },
    { "key": "flow", "type": "float", "default": 0.3, "min": -3, "max": 3, "integrate": true, "label": "flow speed" },
    { "key": "look", "type": "enum", "options": ["Lines over the picture", "Rainbow bands", "Lines on black", "Thermal"], "default": 0 },
    { "key": "line_width", "type": "float", "default": 1.5, "min": 0.5, "max": 8, "label": "line width (px)" },
    { "key": "smoothing", "type": "float", "default": 2, "min": 0, "max": 8 },
    { "key": "hue", "type": "float", "default": 0, "min": 0, "max": 1 },
    { "key": "glow", "type": "float", "default": 0.4, "min": 0, "max": 1 }
  ] }
*/
#include "vj.hlsli"

float ct_level(float2 uv) {
    float2 o = vj_res.zw * smoothing;
    float l = vj_luma(vj_sample(src, uv).rgb) * 2.0;
    l += vj_luma(vj_sample(src, uv + float2(o.x, 0)).rgb) + vj_luma(vj_sample(src, uv - float2(o.x, 0)).rgb);
    l += vj_luma(vj_sample(src, uv + float2(0, o.y)).rgb) + vj_luma(vj_sample(src, uv - float2(0, o.y)).rgb);
    return l / 6.0;
}

float4 main(VJ_PSIn i) : SV_Target {
    float4 pic = vj_sample(src, i.uv);
    float v = ct_level(i.uv) * bands - flow_phase;
    float band = frac(v);
    float dist = min(band, 1.0 - band) / max(fwidth(v), 1e-4); // pixels to the nearest contour line
    float lines = 1.0 - smoothstep(line_width * 0.5, line_width * 0.5 + 1.0, dist);
    float halo = exp(-dist / max(line_width * 3.0, 1.0)) * glow;
    float3 col = vj_palette(hue + floor(v) / bands * 1.5 + flow_phase * 0.05, float3(0.5, 0.5, 0.5), float3(0.5, 0.5, 0.5), float3(1, 1, 1), float3(0.0, 0.33, 0.67));
    float3 o;
    if (look == 0) o = lerp(pic.rgb, col, saturate(lines + halo * 0.5));
    else if (look == 1) o = col * (0.75 + 0.25 * band) * (1.0 - lines * 0.6);
    else if (look == 2) o = col * saturate(lines + halo);
    else {
        float l = saturate(ct_level(i.uv));
        float3 heat = saturate(float3(l * 3.0 - 1.0, l * 3.0 - 2.0 + sin(l * 9.0) * 0.2, 1.0 - abs(l * 3.0 - 0.8)));
        o = vj_hue_rotate(heat, hue + flow_phase * 0.05) * (1.0 - lines * 0.5);
    }
    return lerp(pic, float4(o, look == 0 ? pic.a : 1.0), amount);
}
