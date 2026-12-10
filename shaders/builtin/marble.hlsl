/*@vjjjj
{ "type": "vjjjj.gen.marble", "name": "Marble", "category": "Generator",
  "params": [
    { "key": "scale", "type": "float", "default": 2.5, "min": 0.2, "max": 12 },
    { "key": "warp", "type": "float", "default": 2.2, "min": 0, "max": 6 },
    { "key": "swirl", "type": "float", "default": 0.6, "min": 0, "max": 3 },
    { "key": "detail", "type": "int", "default": 5, "min": 1, "max": 8 },
    { "key": "veins", "type": "float", "default": 4, "min": 0, "max": 30 },
    { "key": "vein_width", "label": "vein width", "type": "float", "default": 0.05, "min": 0.005, "max": 1 },
    { "key": "flow", "label": "flow (speed)", "type": "float", "default": 0.08, "min": -1, "max": 1, "integrate": true },
    { "key": "drift", "type": "vec2", "default": [0.02, 0.0], "min": -0.5, "max": 0.5 },
    { "key": "color_a", "label": "colour A", "type": "color", "default": [0.06, 0.07, 0.16, 1] },
    { "key": "color_b", "label": "colour B", "type": "color", "default": [0.85, 0.32, 0.55, 1] },
    { "key": "color_c", "label": "colour C", "type": "color", "default": [0.25, 0.75, 0.95, 1] },
    { "key": "vein_color", "label": "vein colour", "type": "color", "default": [1, 0.95, 0.85, 1] },
    { "key": "contrast", "type": "float", "default": 1.1, "min": 0.2, "max": 3 }
  ] }
*/
// Marbling by domain warping: fbm(p + warp * fbm(p + fbm(p))) (after Inigo Quilez), plus sine
// veins along the warped field. Animation comes only from integrated parameters (flow, drift
// scaled by flow's phase), so changing speeds live never makes the pattern jump.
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
        q = float3(q.y * 1.6 + q.x * 1.2, q.y * 1.2 - q.x * 1.6, q.z * 1.4) + 3.1; // rotate between octaves
        amp *= 0.5;
    }
    return v / norm;
}

float4 main(VJ_PSIn i) : SV_Target {
    float2 p = i.uv - 0.5;
    p.x *= vj_res.x / vj_res.y;
    p = p * scale + drift * flow_phase * 10.0;
    float t = flow_phase;

    float2 q = float2(fbm(float3(p, t), detail), fbm(float3(p + float2(5.2, 1.3), t * 1.1), detail));
    // swirl: rotate the first warp by its own value, which folds the ink into curls
    float ang = (q.x - 0.5) * swirl * 6.2831853;
    q = float2(cos(ang) * q.x - sin(ang) * q.y, sin(ang) * q.x + cos(ang) * q.y);
    float2 r = float2(fbm(float3(p + warp * q + float2(1.7, 9.2), t * 0.8), detail),
                      fbm(float3(p + warp * q + float2(8.3, 2.8), t * 0.9), detail));
    float f = fbm(float3(p + warp * r, t * 0.7), detail);
    f = saturate((f - 0.5) * contrast + 0.5);

    float3 col = lerp(color_a.rgb, color_b.rgb, saturate(f * f * 2.2));
    col = lerp(col, color_c.rgb, saturate(length(q) * length(r) * 1.6 - 0.35));
    // veins: thin bright lines where the warped field crosses evenly spaced levels
    float level = (f + r.x * 0.5) * veins;
    float line_d = abs(frac(level) - 0.5) * 2.0;     // 0 on a vein, 1 between veins
    float aa = max(fwidth(level) * 2.0, 1e-4);
    float vein = (1.0 - smoothstep(vein_width, vein_width + aa, line_d)) * step(0.001, veins);
    col = lerp(col, vein_color.rgb, vein * vein_color.a);
    return float4(col, 1.0);
}
