/*@vjjjj
{ "type": "vjjjj.fx.channel_swap", "name": "Channel Swap", "category": "Glitch",
  "description": "Reorder, invert and offset colour channels",
  "tags": ["channel", "rgb", "glitch", "color"],
  "inputs": ["src"], "identity": { "mix": 0 },
  "params": [
    { "key": "order", "type": "enum", "options": ["RGB", "RBG", "GRB", "GBR", "BRG", "BGR"], "default": 5 },
    { "key": "invert_r", "type": "bool", "default": false },
    { "key": "invert_g", "type": "bool", "default": false },
    { "key": "invert_b", "type": "bool", "default": false },
    { "key": "shift", "type": "vec2", "default": [0, 0], "min": -0.1, "max": 0.1, "label": "shift G/B" },
    { "key": "mix", "type": "float", "default": 1, "min": 0, "max": 1 }
  ] }
*/
float4 main(VJ_PSIn i) : SV_Target {
    float4 c = vj_sample(src, i.uv);
    float3 s = float3(c.r, vj_sample(src, i.uv + shift).g, vj_sample(src, i.uv - shift).b);
    float3 o = s;
    if (order == 1) o = s.rbg; else if (order == 2) o = s.grb; else if (order == 3) o = s.gbr;
    else if (order == 4) o = s.brg; else if (order == 5) o = s.bgr;
    if (invert_r) o.r = c.a - o.r;
    if (invert_g) o.g = c.a - o.g;
    if (invert_b) o.b = c.a - o.b;
    return lerp(c, float4(o, c.a), mix);
}
