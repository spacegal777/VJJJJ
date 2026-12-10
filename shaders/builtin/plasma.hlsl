/*@vjjjj
{ "type": "vjjjj.gen.plasma", "name": "Plasma", "category": "Generator",
  "params": [
    { "key": "scale", "type": "float", "default": 4, "min": 0.5, "max": 20 },
    { "key": "speed", "type": "float", "default": 0.5, "min": 0, "max": 4, "integrate": true },
    { "key": "hue", "type": "float", "default": 0, "min": 0, "max": 1 },
    { "key": "saturation", "type": "float", "default": 0.8, "min": 0, "max": 1 }
  ] }
*/
float3 hsv2rgb(float3 c) {
    float3 p = abs(frac(c.xxx + float3(0, 2.0 / 3.0, 1.0 / 3.0)) * 6.0 - 3.0);
    return c.z * lerp(1.0.xxx, saturate(p - 1.0), c.y);
}

float4 main(VJ_PSIn i) : SV_Target {
    float2 p = (i.uv - 0.5) * scale;
    p.x *= vj_res.x / vj_res.y;
    float t = speed_phase; // integrated: changing speed never jumps
    float v = sin(p.x + t) + sin((p.y + t) * 0.7) + sin((p.x + p.y + t) * 0.5)
            + sin(length(p + float2(sin(t * 0.3), cos(t * 0.5)) * 2.0) + t);
    return float4(hsv2rgb(float3(frac(v * 0.125 + hue), saturation, 1.0)), 1.0);
}
