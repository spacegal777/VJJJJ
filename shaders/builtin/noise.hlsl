/*@vjjjj
{ "type": "vjjjj.gen.noise", "name": "Noise", "category": "Generator",
  "params": [
    { "key": "scale", "type": "float", "default": 3, "min": 0.1, "max": 30 },
    { "key": "speed", "type": "float", "default": 0.2, "min": 0, "max": 4, "integrate": true },
    { "key": "octaves", "type": "int", "default": 4, "min": 1, "max": 8 },
    { "key": "contrast", "type": "float", "default": 1.2, "min": 0, "max": 4 },
    { "key": "color", "type": "color", "default": [1, 1, 1, 1] }
  ] }
*/
float hash3(float3 p) {
    p = frac(p * 0.3183099 + 0.1);
    p *= 17.0;
    return frac(p.x * p.y * p.z * (p.x + p.y + p.z));
}

float vnoise(float3 x) {
    float3 i = floor(x);
    float3 f = frac(x);
    f = f * f * (3.0 - 2.0 * f);
    return lerp(lerp(lerp(hash3(i + float3(0, 0, 0)), hash3(i + float3(1, 0, 0)), f.x),
                     lerp(hash3(i + float3(0, 1, 0)), hash3(i + float3(1, 1, 0)), f.x), f.y),
                lerp(lerp(hash3(i + float3(0, 0, 1)), hash3(i + float3(1, 0, 1)), f.x),
                     lerp(hash3(i + float3(0, 1, 1)), hash3(i + float3(1, 1, 1)), f.x), f.y), f.z);
}

float4 main(VJ_PSIn i) : SV_Target {
    float2 p = i.uv;
    p.x *= vj_res.x / vj_res.y;
    float3 q = float3(p * scale, speed_phase);
    float v = 0.0, amp = 0.5, norm = 0.0;
    for (int o = 0; o < octaves; ++o) {
        v += vnoise(q) * amp;
        norm += amp;
        q *= 2.03;
        amp *= 0.5;
    }
    v = saturate((v / norm - 0.5) * contrast + 0.5);
    return float4(color.rgb * v, color.a);
}
