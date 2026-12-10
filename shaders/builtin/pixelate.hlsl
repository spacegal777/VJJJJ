/*@vjjjj
{ "type": "vjjjj.fx.pixelate", "name": "Pixelate", "category": "Retro", "tags": ["pixel", "mosaic", "lofi", "retro"],
  "inputs": ["src"],
  "params": [
    { "key": "cell", "type": "float", "default": 16, "min": 1, "max": 256 },
    { "key": "levels", "type": "int", "default": 0, "min": 0, "max": 16 }
  ] }
*/
float4 main(VJ_PSIn i) : SV_Target {
    float2 cells = vj_res.xy / max(cell, 1.0);
    float2 uv = (floor(i.uv * cells) + 0.5) / cells;
    float4 c = vj_sample(src, uv);
    if (levels > 1) c.rgb = floor(c.rgb * levels + 0.5) / levels;
    return c;
}
