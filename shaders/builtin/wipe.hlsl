/*@vjjjj
{ "type": "vjjjj.mix.wipe", "name": "Wipe", "category": "Mix",
  "description": "A wipe from picture A to picture B in 30 patterns (bars, iris, clock, star, heart, blinds, checkerboard, blocks, dissolve ...), with a soft edge and a coloured border",
  "tags": ["wipe", "transition", "iris", "clock", "blinds", "checker", "dissolve", "switcher", "dve", "z10000"],
  "inputs": ["a", "b"],
  "params": [
    { "key": "progress", "type": "float", "default": 0.5, "min": 0, "max": 1 },
    { "key": "pattern", "type": "enum", "options": ["Left to right", "Right to left", "Top to bottom", "Bottom to top", "Diagonal", "Diagonal (other way)", "Barn door (sideways)", "Barn door (up and down)", "Box", "Iris (circle)", "Diamond", "Cross", "Star", "Heart", "Clock", "Fan", "Spiral", "Rays", "Rings", "Blinds (horizontal)", "Blinds (vertical)", "Diagonal stripes", "Checkerboard", "Random blocks", "Pixel dissolve", "Zigzag", "Wave", "Noise curtain", "Rain", "Corners"], "default": 0 },
    { "key": "softness", "type": "float", "default": 0.03, "min": 0, "max": 0.5 },
    { "key": "count", "type": "float", "default": 8, "min": 1, "max": 40, "label": "count (bars, blocks, rays)" },
    { "key": "center", "type": "vec2", "default": [0.5, 0.5], "min": 0, "max": 1, "label": "centre (pointer)" },
    { "key": "reverse", "type": "bool", "default": false },
    { "key": "border", "type": "float", "default": 0, "min": 0, "max": 0.1, "label": "border width" },
    { "key": "border_color", "type": "color", "default": [1, 1, 1, 1] }
  ] }
*/
// Wipe patterns: shaders/lib/vj_wipe.hlsli (ADR-046).
#include "vj.hlsli"
#include "vj_wipe.hlsli"

float4 main(VJ_PSIn i) : SV_Target {
    float f = vj_wipe_field(i.uv, pattern, center, count);
    if (reverse) f = 1.0 - f;
    float m = vj_wipe_mask(f, progress, softness);
    float4 c = lerp(vj_sample(a, i.uv), vj_sample(b, i.uv), m);
    float br = vj_wipe_border(f, progress, softness, border);
    return lerp(c, border_color * float4(1, 1, 1, 1), br * border_color.a);
}
