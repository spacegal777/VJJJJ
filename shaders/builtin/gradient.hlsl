/*@vjjjj
{ "type": "vjjjj.gen.gradient", "name": "Gradient", "category": "Generator",
  "params": [
    { "key": "color_a", "type": "color", "default": [0.05, 0.1, 0.4, 1] },
    { "key": "color_b", "type": "color", "default": [0.9, 0.2, 0.5, 1] },
    { "key": "angle", "type": "float", "default": 0.25, "min": 0, "max": 1 },
    { "key": "radial", "type": "bool", "default": false },
    { "key": "speed", "type": "float", "default": 0.1, "min": -2, "max": 2, "integrate": true }
  ] }
*/
float4 main(VJ_PSIn i) : SV_Target {
    float2 p = i.uv - 0.5;
    p.x *= vj_res.x / vj_res.y;
    float t;
    if (radial) {
        t = length(p) * 1.4;
    } else {
        float a = angle * 6.2831853;
        t = dot(p, float2(cos(a), sin(a))) + 0.5;
    }
    t = frac(t + speed_phase);
    t = abs(t * 2.0 - 1.0); // ping-pong so the scroll has no seam
    return lerp(color_a, color_b, smoothstep(0.0, 1.0, t));
}
