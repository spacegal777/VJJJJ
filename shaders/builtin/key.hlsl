/*@vjjjj
{ "type": "vjjjj.fx.key", "name": "Key", "category": "Composite", "tags": ["key", "chroma key", "luma key", "alpha"],
  "inputs": ["src"],
  "params": [
    { "key": "mode", "type": "enum", "options": ["Luma", "Chroma"], "default": 0 },
    { "key": "key_color", "type": "color", "default": [0, 1, 0, 1] },
    { "key": "threshold", "type": "float", "default": 0.3, "min": 0, "max": 1 },
    { "key": "softness", "type": "float", "default": 0.1, "min": 0, "max": 1 },
    { "key": "invert", "type": "bool", "default": false }
  ] }
*/
float4 main(VJ_PSIn i) : SV_Target {
    float4 c = vj_sample(src, i.uv);
    float d;
    if (mode == 0) d = dot(c.rgb, float3(0.2126, 0.7152, 0.0722));
    else d = distance(c.rgb, key_color.rgb);
    float a = smoothstep(threshold, threshold + softness + 1e-4, d);
    if (invert) a = 1.0 - a;
    return c * a; // premultiplied
}
