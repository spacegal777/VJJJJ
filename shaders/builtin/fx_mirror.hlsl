/*@vjjjj
{ "type": "vjjjj.fx.mirror", "name": "Mirror", "category": "Composite",
  "description": "Mirror halves or quarters, or tile the picture with mirrored repeats",
  "tags": ["mirror", "symmetry", "tile", "kaleidoscope"],
  "inputs": ["src"],
  "params": [
    { "key": "mode", "type": "enum", "options": ["Left to right", "Right to left", "Top to bottom", "Bottom to top", "Quad", "Tiles"], "default": 4 },
    { "key": "tiles", "type": "float", "default": 3, "min": 1, "max": 16 },
    { "key": "offset", "type": "vec2", "default": [0, 0], "min": -0.5, "max": 0.5 },
    { "key": "scroll", "type": "vec2", "default": [0, 0], "min": -1, "max": 1, "label": "scroll (tiles / s)" }
  ] }
*/
#include "vj.hlsli"

float4 main(VJ_PSIn i) : SV_Target {
    float2 uv = i.uv;
    float2 o = 0.5 + offset;
    if (mode == 0) uv.x = uv.x > o.x ? 2.0 * o.x - uv.x : uv.x;
    else if (mode == 1) uv.x = uv.x < o.x ? 2.0 * o.x - uv.x : uv.x;
    else if (mode == 2) uv.y = uv.y > o.y ? 2.0 * o.y - uv.y : uv.y;
    else if (mode == 3) uv.y = uv.y < o.y ? 2.0 * o.y - uv.y : uv.y;
    else if (mode == 4) uv = o - abs(uv - o);
    else uv = vj_mirror((uv - 0.5) * tiles + 0.5 + scroll * vj_time.x);
    return vj_sample(src, saturate(uv));
}
