/*@vjjjj
{ "type": "vjjjj.fx.marble_warp", "name": "Marble Warp", "category": "Psychedelic", "tags": ["marble", "warp", "liquid", "psychedelic"],
  "inputs": ["src"],
  "params": [
    { "key": "amount", "type": "float", "default": 0.08, "min": 0, "max": 0.5 },
    { "key": "scale", "type": "float", "default": 2.0, "min": 0.2, "max": 12 },
    { "key": "swirl", "type": "float", "default": 0.8, "min": 0, "max": 3 },
    { "key": "detail", "type": "int", "default": 4, "min": 1, "max": 8 },
    { "key": "flow", "label": "flow (speed)", "type": "float", "default": 0.1, "min": -1, "max": 1, "integrate": true },
    { "key": "beat_sync", "label": "flow per beat", "type": "bool", "default": false },
    { "key": "tile", "type": "bool", "default": false }
  ] }
*/
// Pushes the input around like ink on water: the sample position is displaced by a two-level
// domain-warped noise field (same field as the Marble generator).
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

float fbm(float3 q, int oct) {
    float v = 0.0, amp = 0.5, norm = 0.0;
    for (int o = 0; o < oct; ++o) {
        v += vnoise(q) * amp;
        norm += amp;
        q = float3(q.y * 1.6 + q.x * 1.2, q.y * 1.2 - q.x * 1.6, q.z * 1.4) + 3.1;
        amp *= 0.5;
    }
    return v / norm;
}

float4 main(VJ_PSIn i) : SV_Target {
    float aspect = vj_res.x / vj_res.y;
    float2 p = (i.uv - 0.5) * float2(aspect, 1.0) * scale;
    float t = beat_sync ? flow_beat_phase : flow_phase;
    float2 q = float2(fbm(float3(p, t), detail), fbm(float3(p + float2(5.2, 1.3), t), detail)) - 0.5;
    float ang = q.x * swirl * 6.2831853;
    q = float2(cos(ang) * q.x - sin(ang) * q.y, sin(ang) * q.x + cos(ang) * q.y);
    float2 r = float2(fbm(float3(p + 2.0 * q + float2(1.7, 9.2), t), detail),
                      fbm(float3(p + 2.0 * q + float2(8.3, 2.8), t), detail)) - 0.5;
    float2 uv = i.uv + r * amount * float2(1.0 / aspect, 1.0) * 2.0;
    if (tile) return src.SampleLevel(vj_wrap, uv, 0);
    return vj_sample(src, uv);
}
