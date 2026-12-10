/*@vjjjj
{ "type": "vjjjj.fx.tear", "name": "Tear", "category": "Glitch",
  "description": "Horizontal or vertical tearing bands, scanline displacement, signal corruption",
  "tags": ["tear", "scanline", "glitch", "breakcore", "signal"],
  "inputs": ["src"], "identity": { "amount": 0 },
  "params": [
    { "key": "amount", "type": "float", "default": 0.4, "min": 0, "max": 1 },
    { "key": "direction", "type": "enum", "options": ["Horizontal", "Vertical"], "default": 0 },
    { "key": "bands", "type": "float", "default": 24, "min": 1, "max": 400 },
    { "key": "rate", "type": "float", "default": 12, "min": 0, "max": 60, "label": "changes / s" },
    { "key": "probability", "type": "float", "default": 0.3, "min": 0, "max": 1 },
    { "key": "jitter", "type": "float", "default": 0.3, "min": 0, "max": 1, "label": "line jitter" },
    { "key": "seed", "type": "float", "default": 0, "min": 0, "max": 100, "random": false }
  ] }
*/
#include "vj.hlsli"

float4 main(VJ_PSIn i) : SV_Target {
    float2 uv = i.uv;
    float along = direction == 0 ? uv.y : uv.x;
    float tick = floor(vj_time.x * rate) + seed * 17.0;
    float band = floor(along * bands);
    float r = vj_hash12(float2(band, tick));
    float shift = 0.0;
    if (r < probability) shift = (vj_hash12(float2(band + 7.0, tick)) - 0.5) * 0.5 * amount;
    float line_px = floor(along * (direction == 0 ? vj_res.y : vj_res.x));
    shift += (vj_hash12(float2(line_px, tick)) - 0.5) * 0.02 * jitter * amount;
    if (direction == 0) uv.x += shift; else uv.y += shift;
    float4 c = vj_sample(src, frac(uv));
    if (r < probability * 0.3) c.rgb = c.rgb.brg; // corrupted bands swap channels
    return c;
}
