/*@vjjjj
{ "type": "vjjjj.fx.double_vision", "name": "Double Vision", "category": "Psychedelic",
  "description": "The eyes stop agreeing: ghost copies of the picture drift apart and back together, a little blurred and out of scale",
  "tags": ["double vision", "diplopia", "ghost", "drunk", "dizzy", "blur", "drift", "psychedelic", "drug movie"],
  "inputs": ["src"], "identity": { "amount": 0 },
  "params": [
    { "key": "amount", "type": "float", "default": 1, "min": 0, "max": 1 },
    { "key": "separation", "type": "float", "default": 0.035, "min": 0, "max": 0.2 },
    { "key": "copies", "type": "int", "default": 2, "min": 2, "max": 4 },
    { "key": "sway", "type": "float", "default": 0.35, "min": 0, "max": 3, "integrate": true, "label": "sway speed" },
    { "key": "focus", "type": "float", "default": 0.5, "min": 0, "max": 1, "label": "drift in and out of focus" },
    { "key": "blur", "type": "float", "default": 0.35, "min": 0, "max": 1 },
    { "key": "scale_diff", "type": "float", "default": 0.015, "min": 0, "max": 0.1, "label": "size difference" },
    { "key": "tint", "type": "float", "default": 0.15, "min": 0, "max": 1, "label": "colour fringe" },
    { "key": "blend", "type": "enum", "options": ["Average", "Lighten", "Screen"], "default": 0 }
  ] }
*/
#include "vj.hlsli"

float4 dv_tap(float2 uv, float r) {
    float2 o = vj_res.zw * r;
    return (vj_sample(src, uv) * 2.0 + vj_sample(src, uv + float2(o.x, 0)) + vj_sample(src, uv - float2(o.x, 0)) +
            vj_sample(src, uv + float2(0, o.y)) + vj_sample(src, uv - float2(0, o.y))) / 6.0;
}

float4 main(VJ_PSIn i) : SV_Target {
    float4 pic = vj_sample(src, i.uv);
    float t = sway_phase;
    // the copies drift together and apart: sometimes almost in focus, sometimes far
    float apart = lerp(1.0, 0.5 + 0.5 * sin(t * VJ_TAU * 0.37), focus);
    float4 acc = 0;
    float4 hi = 0;
    float4 scr = 0;
    [loop] for (int k = 0; k < copies; ++k) {
        float ph = k * VJ_TAU / copies;
        float2 dir = float2(cos(ph + sin(t * VJ_TAU * 0.5) * 0.6), sin(ph + sin(t * VJ_TAU * 0.5) * 0.6) * 0.6);
        float2 off = dir * separation * apart * (0.8 + 0.2 * sin(t * VJ_TAU + k * 2.1));
        float sc = 1.0 + scale_diff * (k - (copies - 1) * 0.5) * apart;
        float2 p = vj_centered(i.uv) / sc - off;
        float4 c = dv_tap(vj_uncentered(p), blur * 6.0 * apart);
        // a faint fringe: each copy leans to its own colour
        float3 lean = vj_hsv2rgb(float3(k / (float)copies, 1, 1));
        c.rgb = lerp(c.rgb, c.rgb * lean * 1.6, tint * apart);
        acc += c;
        hi = max(hi, c);
        scr = scr + c - scr * c;
    }
    float4 o = acc / copies;
    if (blend == 1) o = hi;
    else if (blend == 2) o = scr;
    return lerp(pic, o, amount);
}
