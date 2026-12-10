/*@vjjjj
{ "type": "vjjjj.fx.feedback", "name": "Feedback", "category": "Time", "tags": ["feedback", "trails", "echo"],
  "inputs": ["src"], "feedback": true,
  "params": [
    { "key": "amount", "type": "float", "default": 0.9, "min": 0, "max": 1 },
    { "key": "zoom", "type": "float", "default": 1.01, "min": 0.8, "max": 1.2 },
    { "key": "rotate", "type": "float", "default": 0.002, "min": -0.05, "max": 0.05 },
    { "key": "offset", "type": "vec2", "default": [0, 0], "min": -0.05, "max": 0.05 },
    { "key": "hue_drift", "type": "float", "default": 0, "min": -0.1, "max": 0.1 },
    { "key": "mode", "type": "enum", "options": ["Max", "Add", "Mix"], "default": 0 }
  ] }
*/
float3 hue_rotate(float3 c, float h) {
    float a = h * 6.2831853;
    float3 k = float3(0.57735, 0.57735, 0.57735);
    float ca = cos(a);
    return c * ca + cross(k, c) * sin(a) + k * dot(k, c) * (1.0 - ca);
}

float4 main(VJ_PSIn i) : SV_Target {
    float aspect = vj_res.x / vj_res.y;
    float2 p = i.uv - 0.5;
    p.x *= aspect;
    float a = rotate * 6.2831853;
    p = float2(cos(a) * p.x - sin(a) * p.y, sin(a) * p.x + cos(a) * p.y) / max(zoom, 1e-4);
    p.x /= aspect;
    float2 uv = p + 0.5 - offset;

    float4 prev = vj_sample(vj_prev, uv);
    if (any(uv < 0.0) || any(uv > 1.0)) prev = 0;
    prev.rgb = hue_rotate(prev.rgb, hue_drift);
    prev *= amount;

    float4 s = vj_sample(src, i.uv);
    if (mode == 0) return max(s, prev);
    if (mode == 1) return s + prev;
    return lerp(s, prev, amount);
}
