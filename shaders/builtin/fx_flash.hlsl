/*@vjjjj
{ "type": "vjjjj.fx.flash", "name": "Flash", "category": "Flash", "flash": true,
  "description": "White / black / invert / RGB / exposure flashes on the beat, at a rate, or hit by hand or a sequencer",
  "tags": ["flash", "beat", "strobe", "breakcore"],
  "inputs": ["src"], "identity": { "intensity": 0 },
  "params": [
    { "key": "mode", "type": "enum", "options": ["White", "Black", "Invert", "RGB", "Exposure"], "default": 0, "random": false },
    { "key": "trigger", "type": "enum", "options": ["Beat", "Rate", "Manual"], "default": 0, "random": false },
    { "key": "every", "type": "float", "default": 1, "min": 0.125, "max": 8, "label": "every (beats)" },
    { "key": "rate", "type": "float", "default": 4, "min": 0.1, "max": 30, "label": "rate (Hz)" },
    { "key": "hit", "type": "float", "default": 0, "min": 0, "max": 1, "label": "manual hit" },
    { "key": "probability", "type": "float", "default": 1, "min": 0, "max": 1 },
    { "key": "intensity", "type": "float", "default": 1, "min": 0, "max": 1 },
    { "key": "decay", "type": "float", "default": 0.35, "min": 0.01, "max": 1, "label": "decay (of interval)" },
    { "key": "max_rate", "type": "float", "default": 0, "min": 0, "max": 30, "label": "max rate (Hz, 0 = off)", "random": false },
    { "key": "seed", "type": "float", "default": 0, "min": 0, "max": 100, "random": false }
  ] }
*/
#include "vj.hlsli"

float4 main(VJ_PSIn i) : SV_Target {
    float4 c = vj_sample(src, i.uv);
    float env = 0.0, n = 0.0;
    if (trigger == 2) {
        env = hit;
    } else {
        // Event clock: beats or seconds. max_rate (if set) stretches the interval so flashes never
        // come faster than that many per second (FX_LIBRARY.md §6).
        float bps = max(vj_time.w, 1.0) / 60.0;
        float interval = trigger == 0 ? every / bps : 1.0 / max(rate, 0.01); // seconds
        if (max_rate > 0.0) interval = max(interval, 1.0 / max_rate);
        float t = trigger == 0 ? vj_time.z / max(interval * bps, 1e-4) : vj_time.x / interval;
        n = floor(t);
        float f = frac(t);
        env = saturate(1.0 - f / decay);
        env *= env;
        if (vj_hash11(n * 1.618 + seed * 7.1) >= probability) env = 0.0;
    }
    float k = saturate(env * intensity);
    if (mode == 0) { c.rgb = lerp(c.rgb, 1.0, k); c.a = lerp(c.a, 1.0, k); }
    else if (mode == 1) c *= 1.0 - k;
    else if (mode == 2) c.rgb = lerp(c.rgb, c.a - c.rgb, k);
    else if (mode == 3) { float3 col = vj_hsv2rgb(float3(vj_hash11(n + seed * 3.3), 1.0, 1.0)); c.rgb = lerp(c.rgb, col, k); c.a = lerp(c.a, 1.0, k); }
    else c.rgb *= 1.0 + k * 4.0;
    return c;
}
