/*@vjjjj
{ "type": "vjjjj.fx.transform", "name": "Transform", "category": "Composite", "tags": ["transform", "move", "rotate", "scale"],
  "inputs": ["src"],
  "params": [
    { "key": "translate", "type": "vec2", "default": [0, 0], "min": -1, "max": 1 },
    { "key": "scale", "type": "float", "default": 1, "min": 0.01, "max": 8 },
    { "key": "rotation", "type": "float", "default": 0, "min": -1, "max": 1 },
    { "key": "spin", "label": "spin (turns/s)", "type": "float", "default": 0, "min": -2, "max": 2, "integrate": true },
    { "key": "beat_sync", "label": "spin per beat", "type": "bool", "default": false },
    { "key": "tile", "type": "bool", "default": false }
  ] }
*/
float4 main(VJ_PSIn i) : SV_Target {
    float aspect = vj_res.x / vj_res.y;
    float2 p = i.uv - 0.5 - translate * float2(0.5, -0.5);
    p.x *= aspect;
    float a = -(rotation + (beat_sync ? spin_beat_phase : spin_phase)) * 6.2831853;
    p = float2(cos(a) * p.x - sin(a) * p.y, sin(a) * p.x + cos(a) * p.y) / max(scale, 1e-4);
    p.x /= aspect;
    float2 uv = p + 0.5;
    if (tile) return src.SampleLevel(vj_wrap, uv, 0);
    if (any(uv < 0.0) || any(uv > 1.0)) return 0;
    return vj_sample(src, uv);
}
