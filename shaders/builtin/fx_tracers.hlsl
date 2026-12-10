/*@vjjjj
{ "type": "vjjjj.fx.tracers", "name": "Tracers", "category": "Psychedelic", "history": 48, "history_scale": 0.5,
  "description": "Moving things leave a stuttering trail of frozen copies behind them, each one shifted in colour, while still things stay clean",
  "tags": ["tracers", "trails", "strobe trails", "afterimage", "motion", "echo", "lsd", "psychedelic", "drug movie", "history"],
  "inputs": ["src"], "identity": { "amount": 0 },
  "params": [
    { "key": "amount", "type": "float", "default": 1, "min": 0, "max": 1 },
    { "key": "interval", "type": "float", "default": 5, "min": 1, "max": 8, "label": "gap between copies (1/60 s)" },
    { "key": "count", "type": "int", "default": 6, "min": 1, "max": 6, "label": "copies" },
    { "key": "decay", "type": "float", "default": 0.75, "min": 0, "max": 1 },
    { "key": "hue_step", "type": "float", "default": 0.08, "min": -0.5, "max": 0.5, "label": "hue per copy" },
    { "key": "motion_only", "type": "float", "default": 0.8, "min": 0, "max": 1, "label": "only where things move" }
  ] }
*/
#include "vj.hlsli"

float4 main(VJ_PSIn i) : SV_Target {
    float4 now = vj_sample(src, i.uv);
    float3 o = now.rgb;
    float g = 1.0;
    [loop] for (int k = 1; k <= count; ++k) {
        g *= decay;
        float3 h = vj_history_frame(i.uv, k * interval).rgb;
        // copies show only where they differ from now: the trail of what moved
        float diff = saturate(length(h - now.rgb) * 4.0);
        float w = g * lerp(1.0, diff, motion_only);
        o = max(o, vj_hue_rotate(h, hue_step * k) * w);
    }
    return lerp(now, float4(o, max(now.a, vj_luma(o))), amount);
}
