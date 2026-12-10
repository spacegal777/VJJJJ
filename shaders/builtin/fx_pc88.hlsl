/*@vjjjj
{ "type": "vjjjj.fx.pc88", "name": "PC-88 Style", "category": "Retro",
  "description": "A Japanese 80s home computer screen: 640 x 200 tall pixels, eight digital colours mixed with tile dithering, line art and scan lines",
  "tags": ["pc-88", "pc88", "pc-8801", "8 colors", "digital rgb", "dither", "tile", "retro", "80s", "japan", "8bit"],
  "inputs": ["src"], "identity": { "amount": 0 },
  "params": [
    { "key": "amount", "type": "float", "default": 1, "min": 0, "max": 1 },
    { "key": "resolution", "type": "enum", "options": ["640 x 200 (tall pixels)", "640 x 400", "320 x 200"], "default": 0 },
    { "key": "palette", "type": "enum", "options": ["Digital 8 colours", "512-colour (3 bits per channel)", "Green monitor", "Amber monitor"], "default": 0 },
    { "key": "dither", "type": "enum", "options": ["None", "2 x 2 tiles", "4 x 4 tiles"], "default": 2 },
    { "key": "dither_strength", "type": "float", "default": 1, "min": 0, "max": 1.5, "label": "tile strength" },
    { "key": "contrast", "type": "float", "default": 1.15, "min": 0.5, "max": 2.5 },
    { "key": "line_art", "type": "float", "default": 0.4, "min": 0, "max": 1, "label": "line art (black outlines)" },
    { "key": "scanlines", "type": "float", "default": 0.35, "min": 0, "max": 1, "label": "scan line gaps" },
    { "key": "glow", "type": "float", "default": 0.2, "min": 0, "max": 1, "label": "monitor glow" }
  ] }
*/
#include "vj.hlsli"

static const float kBayer4[16] = { 0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5 };

float2 pc_grid() {
    if (resolution == 1) return float2(640, 400);
    if (resolution == 2) return float2(320, 200);
    return float2(640, 200);
}

float pc_threshold(int2 cell) {
    if (dither == 1) return ((cell.x & 1) * 2 + ((cell.x ^ cell.y) & 1) + 0.5) / 4.0 - 0.5; // 2x2
    if (dither == 2) return (kBayer4[(cell.y & 3) * 4 + (cell.x & 3)] + 0.5) / 16.0 - 0.5;
    return 0.0;
}

float3 pc_quantise(float3 c, float t) {
    if (palette == 1) return floor(saturate(c + t * dither_strength / 7.0) * 7.0 + 0.5) / 7.0; // 512 colours
    if (palette >= 2) {
        float l = vj_luma(c);
        float lv = floor(saturate(l + t * dither_strength / 3.0) * 3.0 + 0.5) / 3.0; // 4 levels of one phosphor
        return palette == 2 ? lv * float3(0.35, 1.0, 0.45) : lv * float3(1.0, 0.68, 0.2);
    }
    return step(0.5, c + t * dither_strength); // digital RGB: each gun on or off
}

float4 main(VJ_PSIn i) : SV_Target {
    float4 orig = vj_sample(src, i.uv);
    float2 g = pc_grid();
    float2 cellf = floor(i.uv * g);
    int2 cell = int2(cellf);
    float2 cuv = (cellf + 0.5) / g;
    float3 c = vj_sample(src, cuv).rgb;
    c = saturate((c - 0.5) * contrast + 0.5);
    float3 o = pc_quantise(c, pc_threshold(cell));
    // line art: dark outlines where the picture has edges, drawn at the computer's resolution
    if (line_art > 0) {
        float2 px = 1.0 / g;
        float e = abs(vj_luma(vj_sample(src, cuv + float2(px.x, 0)).rgb) - vj_luma(vj_sample(src, cuv - float2(px.x, 0)).rgb)) +
                  abs(vj_luma(vj_sample(src, cuv + float2(0, px.y)).rgb) - vj_luma(vj_sample(src, cuv - float2(0, px.y)).rgb));
        if (e > lerp(0.9, 0.15, line_art)) o = 0;
    }
    // a little phosphor bloom into the neighbouring pixels
    o += glow * 0.15 * (pc_quantise(saturate((vj_sample(src, cuv + float2(1.0 / g.x, 0)).rgb - 0.5) * contrast + 0.5), 0) - o * 0.5);
    // the monitor: a 200-line picture on a 400-line tube leaves a dark gap under every line
    float row = frac(i.uv.y * (resolution == 1 ? 400.0 : 200.0));
    o *= 1.0 - scanlines * smoothstep(0.45, 0.85, row);
    return lerp(orig, float4(saturate(o) * orig.a, orig.a), amount);
}
