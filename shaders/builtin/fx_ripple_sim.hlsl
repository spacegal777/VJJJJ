/*@vjjjj
{ "type": "vjjjj.fx.ripple_sim", "name": "Water Ripples", "category": "Simulation", "state": true, "state_scale": 0.5,
  "description": "A water surface over the picture: drops from the pointer, the beat or rain spread as real ripples and refract it",
  "tags": ["water", "ripple", "waves", "drops", "rain", "refraction", "simulation", "pointer", "liquid"],
  "inputs": ["src"],
  "params": [
    { "key": "steps", "type": "float", "default": 2, "min": 0, "max": 8, "label": "speed (steps)", "random": false },
    { "key": "refraction", "type": "float", "default": 0.5, "min": 0, "max": 2 },
    { "key": "damping", "type": "float", "default": 0.985, "min": 0.9, "max": 0.999 },
    { "key": "rain", "type": "float", "default": 2, "min": 0, "max": 30, "label": "rain drops / s" },
    { "key": "beat_drops", "type": "float", "default": 0.5, "min": 0, "max": 1, "label": "drops on the beat" },
    { "key": "origin", "type": "vec2", "default": [0.5, 0.5], "min": 0, "max": 1, "label": "origin (pointer)" },
    { "key": "inject", "type": "bool", "default": false, "label": "touch at origin" },
    { "key": "brush", "type": "float", "default": 0.02, "min": 0.003, "max": 0.1 },
    { "key": "highlight", "type": "float", "default": 0.4, "min": 0, "max": 2 },
    { "key": "tint", "type": "color", "default": [0.85, 0.95, 1.0, 1.0] },
    { "key": "clear", "type": "bool", "default": false, "random": false }
  ] }
*/
// Simulation state (ADR-046): x = height now, y = height one step ago (wave equation).
#include "vj.hlsli"

float rp_h(int2 p, int2 size) { return vj_prev.Load(int3(clamp(p, int2(0, 0), size - 1), 0)).x; }

float drop(float2 uv, float2 at, float radius) {
    float2 d = (uv - at) * float2(vj_res.x / vj_res.y, 1);
    return smoothstep(radius, 0.0, length(d));
}

float4 rp_step(float2 uv, int2 p) {
    if (clear) return 0;
    int2 size = int2(vj_res.xy);
    float4 s = vj_prev.Load(int3(p, 0));
    float n = (rp_h(p + int2(1, 0), size) + rp_h(p - int2(1, 0), size) + rp_h(p + int2(0, 1), size) + rp_h(p - int2(0, 1), size)) * 0.5 - s.y;
    n *= damping;
    if (vj_pass == 0) {
        // rain: hashed drops at a fixed rate of engine time
        float t = vj_time.x * rain;
        float2 at = 0.05 + 0.9 * vj_hash22(float2(floor(t), 9.1));
        if (rain > 0 && frac(t) < vj_time.y * rain * 1.5) n += drop(uv, at, 0.012) * 0.8;
        // the beat: a drop near the middle
        float beat = frac(vj_time.z);
        if (beat_drops > 0 && beat < 0.08) n += drop(uv, 0.5 + 0.3 * (vj_hash22(float2(floor(vj_time.z), 2.3)) - 0.5), 0.03) * beat_drops * 0.5;
    }
    if (inject) n = max(n, drop(uv, origin, brush) * 0.6);
    return float4(clamp(n, -2.0, 2.0), s.x, 0, 0);
}

float4 main(VJ_PSIn i) : SV_Target {
    if (!vj_stage_display) return rp_step(i.uv, int2(i.pos.xy));
    float sw, sh;
    vj_prev.GetDimensions(sw, sh);
    float2 tx = 1.0 / float2(sw, sh);
    float hx = vj_sample(vj_prev, i.uv + float2(tx.x, 0)).x - vj_sample(vj_prev, i.uv - float2(tx.x, 0)).x;
    float hy = vj_sample(vj_prev, i.uv + float2(0, tx.y)).x - vj_sample(vj_prev, i.uv - float2(0, tx.y)).x;
    float4 pic = vj_sample(src, i.uv + float2(hx, hy) * refraction * 0.05);
    float3 n = normalize(float3(-hx * 4.0, -hy * 4.0, 1.0));
    float spec = pow(saturate(dot(reflect(normalize(float3(0.4, 0.5, -0.75)), n), float3(0, 0, 1))), 40.0);
    float3 c = pic.rgb * lerp(float3(1, 1, 1), tint.rgb, saturate(abs(hx + hy) * 20.0)) + spec * highlight;
    return float4(c, max(pic.a, spec * highlight));
}
