/*@vjjjj
{ "type": "vjjjj.fx.dolly_zoom", "name": "Dolly Zoom (Vertigo)", "category": "Psychedelic",
  "description": "The vertigo shot: the middle stays the same size while everything around it stretches away or rushes in",
  "tags": ["dolly zoom", "vertigo", "zolly", "trombone", "dizzy", "panic", "perspective", "camera", "psychedelic", "drug movie"],
  "inputs": ["src"], "identity": { "amount": 0 },
  "params": [
    { "key": "amount", "type": "float", "default": 1, "min": 0, "max": 1 },
    { "key": "depth", "type": "float", "default": 1, "min": 0, "max": 2, "label": "stretch" },
    { "key": "motion", "type": "enum", "options": ["Push and pull", "On the beat", "Slow push in", "Fixed"], "default": 0 },
    { "key": "speed", "type": "float", "default": 0.2, "min": 0, "max": 2, "integrate": true },
    { "key": "subject", "type": "float", "default": 0.12, "min": 0.01, "max": 0.5, "label": "subject size" },
    { "key": "blur", "type": "float", "default": 0.4, "min": 0, "max": 1, "label": "motion blur" },
    { "key": "center", "type": "vec2", "default": [0, 0], "min": -0.5, "max": 0.5 }
  ] }
*/
#include "vj.hlsli"

float dz_amount() {
    if (motion == 0) return sin(speed_phase * VJ_TAU);
    if (motion == 1) { float b = frac(vj_time.z); return 1.0 - b * b * (3.0 - 2.0 * b) * 2.0; }
    if (motion == 2) return frac(speed_phase * 0.5) * 2.0 - 1.0;
    return 1.0;
}

// The radius in the picture seen at screen radius r: the subject (r < subject) keeps its size,
// the surroundings are magnified (s > 0) or shrunk (s < 0) more and more with distance.
float dz_map(float r, float s) {
    float far = smoothstep(subject, subject + 0.6, r);
    return r * exp(-s * far * (r - subject) * 1.5);
}

float4 main(VJ_PSIn i) : SV_Target {
    float4 pic = vj_sample(src, i.uv);
    float2 p = vj_centered(i.uv) - center;
    float r = max(length(p), 1e-5);
    float s = dz_amount() * depth * 2.0;
    float3 acc = 0;
    float alpha = 0;
    // a short smear along the stretch
    [unroll] for (int k = 0; k < 6; ++k) {
        float sk = s * (1.0 - blur * 0.18 * k / 5.0);
        float2 q = p / r * dz_map(r, sk);
        float4 c = vj_sample(src, vj_mirror(vj_uncentered(q + center)));
        acc += c.rgb;
        alpha += c.a;
    }
    return lerp(pic, float4(acc / 6.0, alpha / 6.0), amount);
}
