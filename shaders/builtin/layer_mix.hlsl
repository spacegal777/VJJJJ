/*@vjjjj
{ "type": "vjjjj.mix.layers", "name": "Layer Mix", "category": "Mix",
  "inputs": ["layer1", "layer2", "layer3", "layer4", "layer5", "layer6"],
  "params": [
    { "key": "crossfader", "label": "crossfader A-B", "type": "float", "default": 0.5, "min": 0, "max": 1 },
    { "key": "master", "type": "float", "default": 1, "min": 0, "max": 1 },
    { "key": "opacity1", "label": "opacity 1", "type": "float", "default": 1, "min": 0, "max": 1 },
    { "key": "mode1", "label": "blend 1", "type": "enum", "options": ["Normal", "Add", "Screen", "Multiply", "Overlay", "Difference", "Lighten", "Darken"], "default": 0 },
    { "key": "side1", "label": "side 1", "type": "enum", "options": ["A+B", "A", "B"], "default": 0 },
    { "key": "opacity2", "label": "opacity 2", "type": "float", "default": 1, "min": 0, "max": 1 },
    { "key": "mode2", "label": "blend 2", "type": "enum", "options": ["Normal", "Add", "Screen", "Multiply", "Overlay", "Difference", "Lighten", "Darken"], "default": 0 },
    { "key": "side2", "label": "side 2", "type": "enum", "options": ["A+B", "A", "B"], "default": 0 },
    { "key": "opacity3", "label": "opacity 3", "type": "float", "default": 1, "min": 0, "max": 1 },
    { "key": "mode3", "label": "blend 3", "type": "enum", "options": ["Normal", "Add", "Screen", "Multiply", "Overlay", "Difference", "Lighten", "Darken"], "default": 0 },
    { "key": "side3", "label": "side 3", "type": "enum", "options": ["A+B", "A", "B"], "default": 0 },
    { "key": "opacity4", "label": "opacity 4", "type": "float", "default": 1, "min": 0, "max": 1 },
    { "key": "mode4", "label": "blend 4", "type": "enum", "options": ["Normal", "Add", "Screen", "Multiply", "Overlay", "Difference", "Lighten", "Darken"], "default": 0 },
    { "key": "side4", "label": "side 4", "type": "enum", "options": ["A+B", "A", "B"], "default": 0 },
    { "key": "opacity5", "label": "opacity 5", "type": "float", "default": 1, "min": 0, "max": 1 },
    { "key": "mode5", "label": "blend 5", "type": "enum", "options": ["Normal", "Add", "Screen", "Multiply", "Overlay", "Difference", "Lighten", "Darken"], "default": 0 },
    { "key": "side5", "label": "side 5", "type": "enum", "options": ["A+B", "A", "B"], "default": 0 },
    { "key": "opacity6", "label": "opacity 6", "type": "float", "default": 1, "min": 0, "max": 1 },
    { "key": "mode6", "label": "blend 6", "type": "enum", "options": ["Normal", "Add", "Screen", "Multiply", "Overlay", "Difference", "Lighten", "Darken"], "default": 0 },
    { "key": "side6", "label": "side 6", "type": "enum", "options": ["A+B", "A", "B"], "default": 0 },
    { "key": "background", "type": "color", "default": [0, 0, 0, 1] },
    { "key": "fader_mode", "label": "crossfader", "type": "enum", "options": ["Fade", "Wipe"], "default": 0 },
    { "key": "wipe", "label": "wipe pattern", "type": "enum", "options": ["Left to right", "Right to left", "Top to bottom", "Bottom to top", "Diagonal", "Diagonal (other way)", "Barn door (sideways)", "Barn door (up and down)", "Box", "Iris (circle)", "Diamond", "Cross", "Star", "Heart", "Clock", "Fan", "Spiral", "Rays", "Rings", "Blinds (horizontal)", "Blinds (vertical)", "Diagonal stripes", "Checkerboard", "Random blocks", "Pixel dissolve", "Zigzag", "Wave", "Noise curtain", "Rain", "Corners"], "default": 0 },
    { "key": "wipe_softness", "label": "wipe softness", "type": "float", "default": 0.03, "min": 0, "max": 0.5 }
  ] }
*/
// Composites up to six layers bottom (layer1) to top (layer6), like a VJ mixer: per-layer opacity
// and blend mode, and an A/B crossfader that fades layers assigned to side A or B. Colours are
// premultiplied; unconnected layers are transparent and change nothing.
float3 blend_rgb(int m, float3 b, float3 s) {
    if (m == 1) return b + s;                                   // add
    if (m == 2) return 1.0 - (1.0 - b) * (1.0 - s);             // screen
    if (m == 3) return b * s;                                   // multiply
    if (m == 4) return lerp(2.0 * b * s, 1.0 - 2.0 * (1.0 - b) * (1.0 - s), step(0.5, b)); // overlay
    if (m == 5) return abs(b - s);                              // difference
    if (m == 6) return max(b, s);                               // lighten
    if (m == 7) return min(b, s);                               // darken
    return s;                                                   // normal
}

#include "vj.hlsli"
#include "vj_wipe.hlsli"

static float g_wipe = 0; // crossfader in Wipe mode: share of side B at this pixel (ADR-046)

float side_gain(int sd) {
    if (fader_mode == 1) {
        if (sd == 1) return 1.0 - g_wipe;
        if (sd == 2) return g_wipe;
        return 1.0;
    }
    // Arena-style crossfader: 0 = full A, 1 = full B, both full in the middle.
    if (sd == 1) return saturate(2.0 - 2.0 * crossfader);
    if (sd == 2) return saturate(2.0 * crossfader);
    return 1.0;
}

float4 layer(float4 dst, float4 src, float op, int m, int sd) {
    float a = src.a * op * side_gain(sd);
    if (a <= 0.0) return dst;
    float3 s = src.rgb / max(src.a, 1e-5);                       // un-premultiply the layer
    float3 mixed = blend_rgb(m, dst.rgb, s);
    // normal over-blend for alpha; the blend mode decides the colour where the layer covers
    return float4(lerp(dst.rgb, mixed, a), dst.a + a * (1.0 - dst.a));
}

float4 main(VJ_PSIn i) : SV_Target {
    float4 c = float4(background.rgb * background.a, background.a);
    if (fader_mode == 1) g_wipe = vj_wipe_mask(vj_wipe_field(i.uv, wipe, float2(0.5, 0.5), 8.0), crossfader, wipe_softness);
    c = layer(c, vj_sample(layer1, i.uv), opacity1, mode1, side1);
    c = layer(c, vj_sample(layer2, i.uv), opacity2, mode2, side2);
    c = layer(c, vj_sample(layer3, i.uv), opacity3, mode3, side3);
    c = layer(c, vj_sample(layer4, i.uv), opacity4, mode4, side4);
    c = layer(c, vj_sample(layer5, i.uv), opacity5, mode5, side5);
    c = layer(c, vj_sample(layer6, i.uv), opacity6, mode6, side6);
    return c * master;
}
