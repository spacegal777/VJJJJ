/*@vjjjj
{ "type": "vjjjj.gen.scope", "name": "Oscilloscope", "category": "Generator", "feedback": true,
  "description": "An X-Y oscilloscope drawing Lissajous figures with a glowing phosphor trace; the music bends the frequencies",
  "tags": ["oscilloscope", "lissajous", "scope", "vector", "analog", "phosphor", "beam", "generator"],
  "params": [
    { "key": "freq_x", "type": "float", "default": 3, "min": 1, "max": 12, "label": "X frequency" },
    { "key": "freq_y", "type": "float", "default": 2, "min": 1, "max": 12, "label": "Y frequency" },
    { "key": "detune", "type": "float", "default": 0.05, "min": -1, "max": 1, "label": "phase drift", "integrate": true },
    { "key": "size", "type": "float", "default": 0.8, "min": 0.1, "max": 1 },
    { "key": "audio", "type": "float", "default": 0.5, "min": 0, "max": 2, "label": "audio bend" },
    { "key": "beam", "type": "float", "default": 1.5, "min": 0.5, "max": 6, "label": "beam width (px)" },
    { "key": "persistence", "type": "float", "default": 0.85, "min": 0, "max": 0.98, "label": "phosphor" },
    { "key": "color", "type": "color", "default": [0.35, 1.0, 0.55, 1.0] },
    { "key": "graticule", "type": "float", "default": 0.15, "min": 0, "max": 1 }
  ] }
*/
#include "vj.hlsli"

float2 trace(float s) {
    float a = s * VJ_TAU;
    float fx = freq_x + vj_audio.x * audio, fy = freq_y + vj_audio.z * audio;
    return float2(sin(a * fx + detune_phase * VJ_TAU), sin(a * fy)) * size * 0.5;
}

float seg_dist(float2 p, float2 a, float2 b) {
    float2 pa = p - a, ba = b - a;
    float h = saturate(dot(pa, ba) / max(dot(ba, ba), 1e-9));
    return length(pa - ba * h);
}

float4 main(VJ_PSIn i) : SV_Target {
    float2 p = vj_centered(i.uv);
    float px = vj_res.w; // one pixel in centred units
    const int N = 160;
    float d = 1e9;
    float2 prev = trace(0.0);
    for (int k = 1; k <= N; ++k) {
        float2 cur = trace(k / (float)N);
        d = min(d, seg_dist(p, prev, cur));
        prev = cur;
    }
    float w = beam * px;
    float b = exp(-d * d / (w * w)) + 0.15 * exp(-d / (w * 6.0));
    float3 c = color.rgb * b;
    // graticule: the screen's grid
    float2 g = abs(frac(p * 5.0 + 0.5) - 0.5) / 5.0;
    float grid = (1.0 - smoothstep(0.0, px * 1.2, min(g.x, g.y))) * graticule * 0.3;
    float3 phos = vj_sample(vj_prev, i.uv).rgb * persistence;
    return float4(max(c + grid * color.rgb * 0.5, phos), 1.0);
}
