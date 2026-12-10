/*@vjjjj
{ "type": "vjjjj.fx.scan_displace", "name": "Scan Line Displace", "category": "Analog",
  "description": "An analog scan processor: the picture redrawn as glowing raster lines lifted by their own brightness, like a video synthesizer bending the beam",
  "tags": ["scan processor", "raster", "video synth", "analog", "lines", "wireframe", "3d", "beam", "oscilloscope"],
  "inputs": ["src"],
  "params": [
    { "key": "spacing", "type": "float", "default": 8, "min": 2, "max": 40, "label": "line spacing (px)" },
    { "key": "height", "type": "float", "default": 0.12, "min": -0.5, "max": 0.5, "label": "lift" },
    { "key": "thickness", "type": "float", "default": 1.2, "min": 0.3, "max": 6, "label": "beam width (px)" },
    { "key": "glow", "type": "float", "default": 0.6, "min": 0, "max": 2 },
    { "key": "color_mode", "type": "enum", "options": ["Picture colour", "Phosphor green", "White", "Rainbow by height"], "default": 0 },
    { "key": "wave", "type": "float", "default": 0.0, "min": 0, "max": 0.1, "label": "horizontal wave" },
    { "key": "speed", "type": "float", "default": 0.5, "min": -4, "max": 4, "integrate": true },
    { "key": "background", "type": "float", "default": 0.0, "min": 0, "max": 1, "label": "picture behind" }
  ] }
*/
#include "vj.hlsli"

float4 main(VJ_PSIn i) : SV_Target {
    float2 res = vj_res.xy;
    float py = i.uv.y * res.y;
    float lift = height * res.y;
    // the lines that can reach this pixel: from py - |lift| to py + |lift|
    float reach = abs(lift) + thickness * 3.0 + 2.0;
    int first = (int)floor((py - reach) / spacing);
    int last = (int)ceil((py + reach) / spacing);
    last = min(last, first + 160);
    float best = 0;
    float3 col = 0;
    for (int k = first; k <= last; ++k) {
        float ly = k * spacing;
        if (ly < 0 || ly > res.y) continue;
        float2 suv = float2(i.uv.x + sin(ly * 0.05 + speed_phase * 6.0) * wave, ly / res.y);
        float4 s = vj_sample(src, suv);
        float l = vj_luma(s.rgb);
        float y = ly - l * lift;
        float d = abs(py - y);
        float beam = exp(-d * d / max(thickness * thickness, 1e-3)) + glow * 0.25 * exp(-d / max(thickness * 4.0, 1e-3));
        float3 c;
        if (color_mode == 0) c = s.rgb / max(l, 0.05) * 0.8;
        else if (color_mode == 1) c = float3(0.3, 1.0, 0.45);
        else if (color_mode == 2) c = 1;
        else c = vj_hsv2rgb(float3(frac(l * 0.8 + ly / res.y * 0.2), 0.9, 1));
        c *= beam * (0.35 + 0.65 * l);
        col = max(col, c); // later lines draw over earlier ones, like a vector display
        best = max(best, beam);
    }
    float4 pic = vj_sample(src, i.uv) * background;
    return float4(max(pic.rgb, col), max(pic.a, saturate(best)));
}
