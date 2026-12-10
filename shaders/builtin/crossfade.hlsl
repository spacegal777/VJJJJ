/*@vjjjj
{ "type": "vjjjj.mix.crossfade", "name": "Crossfade", "category": "Mix",
  "inputs": ["a", "b"],
  "params": [
    { "key": "fade", "type": "float", "default": 0, "min": 0, "max": 1 },
    { "key": "style", "type": "enum", "options": ["Dissolve", "Wipe", "Luma"], "default": 0 },
    { "key": "softness", "type": "float", "default": 0.1, "min": 0.001, "max": 1 }
  ] }
*/
float4 main(VJ_PSIn i) : SV_Target {
    float4 ca = vj_sample(a, i.uv);
    float4 cb = vj_sample(b, i.uv);
    float t = fade;
    if (style == 1) {
        t = smoothstep(i.uv.x - softness, i.uv.x, fade * (1.0 + softness));
    } else if (style == 2) {
        float l = dot(cb.rgb, float3(0.299, 0.587, 0.114));
        t = smoothstep(l - softness, l, fade * (1.0 + softness));
    }
    return lerp(ca, cb, t);
}
