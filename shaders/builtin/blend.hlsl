/*@vjjjj
{ "type": "vjjjj.mix.blend", "name": "Blend", "category": "Mix",
  "inputs": ["a", "b"],
  "params": [
    { "key": "mode", "type": "enum", "options": ["Normal", "Add", "Multiply", "Screen", "Difference", "Overlay", "Lighten", "Darken"], "default": 0 },
    { "key": "opacity", "type": "float", "default": 1, "min": 0, "max": 1 }
  ] }
*/
// Layer b over a. Textures are premultiplied alpha.
float3 overlay(float3 x, float3 y) {
    return lerp(2.0 * x * y, 1.0 - 2.0 * (1.0 - x) * (1.0 - y), step(0.5, x));
}

float4 main(VJ_PSIn i) : SV_Target {
    float4 ca = vj_sample(a, i.uv);
    float4 cb = vj_sample(b, i.uv) * opacity;
    float3 bl;
    if (mode == 0) return cb + ca * (1.0 - cb.a);
    if (mode == 1) bl = ca.rgb + cb.rgb;
    else if (mode == 2) bl = ca.rgb * lerp(1.0.xxx, cb.rgb, cb.a);
    else if (mode == 3) bl = 1.0 - (1.0 - ca.rgb) * (1.0 - cb.rgb);
    else if (mode == 4) bl = abs(ca.rgb - cb.rgb);
    else if (mode == 5) bl = lerp(ca.rgb, overlay(ca.rgb, cb.rgb), cb.a);
    else if (mode == 6) bl = max(ca.rgb, cb.rgb);
    else bl = lerp(ca.rgb, min(ca.rgb, cb.rgb), cb.a);
    return float4(bl, max(ca.a, cb.a));
}
