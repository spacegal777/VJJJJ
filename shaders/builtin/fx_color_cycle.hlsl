/*@vjjjj
{ "type": "vjjjj.fx.color_cycle", "name": "Color Cycle", "category": "Psychedelic",
  "description": "Hue rotation, cycling cosine palettes mapped from brightness, or posterised hue bands",
  "tags": ["hue", "color", "palette", "cycle", "psychedelic", "drug movie"],
  "inputs": ["src"], "identity": { "mix": 0 },
  "params": [
    { "key": "mode", "type": "enum", "options": ["Hue rotate", "Palette map", "Hue bands"], "default": 1 },
    { "key": "speed", "type": "float", "default": 0.2, "min": -4, "max": 4, "integrate": true, "label": "cycle speed" },
    { "key": "offset", "type": "float", "default": 0, "min": 0, "max": 1 },
    { "key": "palette", "type": "enum", "options": ["Rainbow", "Acid", "Sunset", "Ice", "Toxic"], "default": 1 },
    { "key": "spread", "type": "float", "default": 1, "min": 0.1, "max": 8, "label": "palette repeat" },
    { "key": "bands", "type": "int", "default": 6, "min": 2, "max": 32 },
    { "key": "beat_sync", "type": "bool", "default": false, "label": "cycle in beats" },
    { "key": "mix", "type": "float", "default": 1, "min": 0, "max": 1 }
  ] }
*/
#include "vj.hlsli"

float3 pal(float t) {
    if (palette == 0) return vj_palette(t, 0.5, 0.5, 1.0, float3(0.0, 0.33, 0.67));
    if (palette == 1) return vj_palette(t, 0.5, 0.5, float3(1.0, 1.0, 0.5), float3(0.8, 0.9, 0.3));
    if (palette == 2) return vj_palette(t, float3(0.5, 0.3, 0.3), float3(0.5, 0.3, 0.3), 1.0, float3(0.0, 0.1, 0.2));
    if (palette == 3) return vj_palette(t, float3(0.4, 0.6, 0.8), 0.3, 1.0, float3(0.6, 0.65, 0.7));
    return vj_palette(t, float3(0.4, 0.7, 0.2), float3(0.5, 0.5, 0.3), float3(2.0, 1.0, 0.5), float3(0.5, 0.2, 0.25));
}

float4 main(VJ_PSIn i) : SV_Target {
    float4 c = vj_sample(src, i.uv);
    float3 rgb = c.rgb / max(c.a, 1e-4);
    float ph = (beat_sync ? speed_beat_phase : speed_phase) + offset;
    float3 o;
    if (mode == 0) o = vj_hue_rotate(rgb, ph);
    else if (mode == 1) o = pal(vj_luma(rgb) * spread + ph);
    else {
        float3 hsv = vj_rgb2hsv(rgb);
        hsv.x = frac(floor(hsv.x * bands) / bands + ph);
        hsv.y = max(hsv.y, 0.6);
        o = vj_hsv2rgb(hsv);
    }
    return lerp(c, float4(saturate(o) * c.a, c.a), mix);
}
