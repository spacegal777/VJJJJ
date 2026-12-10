/*@vjjjj
{ "type": "vjjjj.fx.afterimage", "name": "Afterimage", "category": "Psychedelic", "state": true, "state_scale": 0.5,
  "description": "What you stared at stays burnt in: when the picture changes, its ghost lingers in complementary colours, like eyes adapted to a bright image",
  "tags": ["afterimage", "after image", "burn in", "retina", "complementary", "ghost", "negative", "psychedelic", "drug movie"],
  "inputs": ["src"],
  "params": [
    { "key": "strength", "type": "float", "default": 0.9, "min": 0, "max": 2 },
    { "key": "memory", "type": "float", "default": 1.5, "min": 0.1, "max": 8, "label": "memory (s)" },
    { "key": "mode", "type": "enum", "options": ["Complementary (negative)", "Same colours (positive)", "Both"], "default": 0 },
    { "key": "vividness", "type": "float", "default": 1.3, "min": 0, "max": 3, "label": "saturation" },
    { "key": "drift", "type": "vec2", "default": [0, 0], "min": -0.2, "max": 0.2, "label": "ghost drift" }
  ] }
*/
// Simulation state (ADR-046): rgb = the adapted picture (what the "retina" got used to).
#include "vj.hlsli"

// The complementary colour at the same lightness: red becomes cyan, yellow becomes blue.
float3 ai_complement(float3 c) { return max(c.r, max(c.g, c.b)) + min(c.r, min(c.g, c.b)) - c; }

float4 main(VJ_PSIn i) : SV_Target {
    if (!vj_stage_display) {
        // adapt towards the picture over `memory` seconds of engine time
        float4 s = vj_prev.SampleLevel(vj_clamp, i.uv - drift * vj_time.y, 0);
        float3 now = vj_sample(src, i.uv).rgb;
        float k = 1.0 - exp(-max(vj_time.y, 0.0) / max(memory, 0.05));
        return float4(lerp(s.rgb, now, k), 1);
    }
    float4 pic = vj_sample(src, i.uv);
    float3 adapted = vj_sample(vj_prev, i.uv).rgb;
    // the ghost: what was there and is gone now
    float3 gone = max(adapted - pic.rgb, 0);
    float3 l = vj_luma(gone).xxx;
    gone = max(lerp(l, gone, vividness), 0);
    float3 neg = ai_complement(gone);
    float3 o = pic.rgb;
    if (mode == 0) o += neg * strength;
    else if (mode == 1) o += gone * strength;
    else o += (neg * 0.6 + gone * 0.6) * strength;
    return float4(o, max(pic.a, saturate(vj_luma(o))));
}
