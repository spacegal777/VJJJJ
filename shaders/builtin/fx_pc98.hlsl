/*@vjjjj
{ "type": "vjjjj.fx.pc98", "name": "PC-98 Style", "category": "Retro",
  "description": "A Japanese 90s home computer screen: 640 x 400 pixels, 16 colours picked from 4096, checker dithering and clean outlines",
  "tags": ["pc-98", "pc98", "pc-9801", "16 colors", "4096 colors", "dither", "checker", "retro", "90s", "japan", "anime", "8bit"],
  "inputs": ["src"], "identity": { "amount": 0 },
  "params": [
    { "key": "amount", "type": "float", "default": 1, "min": 0, "max": 1 },
    { "key": "resolution", "type": "enum", "options": ["640 x 400", "640 x 200 (tall pixels)", "320 x 200"], "default": 0 },
    { "key": "palette", "type": "enum", "options": ["Warm 16", "Night 16", "Pastel 16", "Sepia 16", "Twilight 16", "4096 colours (4 bits per channel)", "Digital 8"], "default": 0 },
    { "key": "dither", "type": "enum", "options": ["None", "Checker (2 x 2)", "4 x 4 tiles"], "default": 1 },
    { "key": "dither_strength", "type": "float", "default": 1, "min": 0, "max": 2, "label": "dither strength" },
    { "key": "contrast", "type": "float", "default": 1.1, "min": 0.5, "max": 2.5 },
    { "key": "vividness", "type": "float", "default": 1.2, "min": 0, "max": 2.5, "label": "saturation" },
    { "key": "line_art", "type": "float", "default": 0.35, "min": 0, "max": 1, "label": "line art (dark outlines)" },
    { "key": "scanlines", "type": "float", "default": 0.12, "min": 0, "max": 1, "label": "scan line gaps" },
    { "key": "glow", "type": "float", "default": 0.15, "min": 0, "max": 1, "label": "monitor glow" }
  ] }
*/
// The PC-98 showed 16 colours at once, each chosen from 4096 (4 bits per channel). These palettes
// are original 16-colour sets in that 4-bit space, not copied from any game.
#include "vj.hlsli"

static const float kP98Bayer4[16] = { 0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5 };

static const float3 kP98Warm[16] = {
    float3(0, 0, 0), float3(4, 2, 1), float3(8, 4, 2), float3(12, 8, 5), float3(15, 12, 9), float3(15, 15, 12),
    float3(8, 1, 2), float3(13, 3, 3), float3(15, 8, 2), float3(15, 13, 4), float3(2, 5, 3), float3(5, 10, 4),
    float3(2, 2, 7), float3(4, 6, 12), float3(9, 12, 15), float3(15, 15, 15) };
static const float3 kP98Night[16] = {
    float3(0, 0, 0), float3(1, 1, 4), float3(2, 2, 8), float3(3, 5, 12), float3(6, 9, 15), float3(11, 13, 15),
    float3(15, 15, 15), float3(5, 2, 8), float3(9, 4, 12), float3(14, 7, 13), float3(1, 6, 7), float3(3, 10, 10),
    float3(8, 14, 13), float3(4, 4, 5), float3(8, 8, 10), float3(15, 12, 6) };
static const float3 kP98Pastel[16] = {
    float3(2, 1, 3), float3(6, 4, 8), float3(11, 8, 13), float3(15, 13, 15), float3(15, 9, 11), float3(15, 6, 8),
    float3(10, 4, 6), float3(15, 12, 8), float3(15, 15, 11), float3(9, 13, 9), float3(5, 10, 8), float3(8, 13, 15),
    float3(5, 8, 13), float3(12, 14, 15), float3(15, 15, 15), float3(9, 9, 11) };
static const float3 kP98Twilight[16] = {
    float3(0, 0, 1), float3(2, 1, 4), float3(4, 2, 7), float3(7, 3, 9), float3(11, 4, 10), float3(15, 6, 9),
    float3(15, 9, 7), float3(15, 12, 7), float3(15, 15, 11), float3(1, 3, 6), float3(2, 6, 10), float3(5, 10, 14),
    float3(10, 14, 15), float3(3, 2, 3), float3(7, 6, 8), float3(15, 15, 15) };

float2 p98_grid() {
    if (resolution == 1) return float2(640, 200);
    if (resolution == 2) return float2(320, 200);
    return float2(640, 400);
}

// Ordered-dither threshold in -0.5..0.5.
float p98_threshold(int2 cell) {
    if (dither == 1) return (((cell.x ^ cell.y) & 1) - 0.5) * 0.5; // the PC-98 checker: two colours woven
    if (dither == 2) return (kP98Bayer4[(cell.y & 3) * 4 + (cell.x & 3)] + 0.5) / 16.0 - 0.5;
    return 0.0;
}

float3 p98_entry(int k) {
    if (palette == 1) return kP98Night[k] / 15.0;
    if (palette == 2) return kP98Pastel[k] / 15.0;
    if (palette == 4) return kP98Twilight[k] / 15.0;
    if (palette == 3) { // sepia: one warm ramp in 16 steps of the 4-bit space
        float t = k / 15.0;
        return floor(float3(t, pow(t, 1.15) * 0.92, pow(t, 1.5) * 0.72) * 15.0 + 0.5) / 15.0;
    }
    return kP98Warm[k] / 15.0;
}

float3 p98_nearest(float3 c) {
    float best = 1e9;
    float3 o = 0;
    [loop] for (int k = 0; k < 16; ++k) {
        float3 e = p98_entry(k);
        float3 d = (c - e) * float3(0.75, 1.0, 0.55); // eyes care most about green, least about blue
        float m = dot(d, d);
        if (m < best) { best = m; o = e; }
    }
    return o;
}

float3 p98_quantise(float3 c, float t) {
    if (palette == 5) return floor(saturate(c + t * dither_strength / 15.0) * 15.0 + 0.5) / 15.0;
    if (palette == 6) return step(0.5, c + t * dither_strength * 0.9);
    return p98_nearest(saturate(c + t * dither_strength * 0.22));
}

float3 p98_prepare(float3 c) {
    c = saturate((c - 0.5) * contrast + 0.5);
    float l = vj_luma(c);
    return saturate(lerp(l.xxx, c, vividness));
}

float4 main(VJ_PSIn i) : SV_Target {
    float4 orig = vj_sample(src, i.uv);
    float2 g = p98_grid();
    float2 cellf = floor(i.uv * g);
    int2 cell = int2(cellf);
    float2 cuv = (cellf + 0.5) / g;
    float3 o = p98_quantise(p98_prepare(vj_sample(src, cuv).rgb), p98_threshold(cell));
    // outlines, like hand-drawn line art around shapes
    if (line_art > 0) {
        float2 px = 1.0 / g;
        float e = abs(vj_luma(vj_sample(src, cuv + float2(px.x, 0)).rgb) - vj_luma(vj_sample(src, cuv - float2(px.x, 0)).rgb)) +
                  abs(vj_luma(vj_sample(src, cuv + float2(0, px.y)).rgb) - vj_luma(vj_sample(src, cuv - float2(0, px.y)).rgb));
        if (e > lerp(0.9, 0.15, line_art)) o = p98_quantise(0.02, 0);
    }
    // a little phosphor bloom from the next pixel
    o += glow * 0.12 * (p98_quantise(p98_prepare(vj_sample(src, cuv + float2(1.0 / g.x, 0)).rgb), 0) - o * 0.5);
    // a 400-line picture barely shows gaps; 200-line modes show them clearly
    float row = frac(i.uv.y * g.y);
    o *= 1.0 - scanlines * smoothstep(0.5, 0.9, row);
    return lerp(orig, float4(saturate(o) * orig.a, orig.a), amount);
}
