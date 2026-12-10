/*@vjjjj
{ "type": "vjjjj.mix.mask", "name": "Mask", "category": "Mix",
  "inputs": ["a", "b", "mask"],
  "params": [
    { "key": "source", "type": "enum", "options": ["Luma", "Alpha"], "default": 0 },
    { "key": "invert", "type": "bool", "default": false }
  ] }
*/
// Shows b where the mask is white, a elsewhere.
float4 main(VJ_PSIn i) : SV_Target {
    float4 m = vj_sample(mask, i.uv);
    float k = source == 0 ? dot(m.rgb, float3(0.299, 0.587, 0.114)) : m.a;
    if (invert) k = 1.0 - k;
    return lerp(vj_sample(a, i.uv), vj_sample(b, i.uv), saturate(k));
}
