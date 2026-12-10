/*@vjjjj
{ "type": "vjjjj.fx.droste", "name": "Droste Spiral", "category": "Psychedelic",
  "description": "The picture inside itself, forever: an endless zoom into a recursive spiral of the same image",
  "tags": ["droste", "recursion", "infinite", "spiral", "zoom", "escher", "picture in picture", "psychedelic", "drug movie"],
  "inputs": ["src"], "identity": { "amount": 0 },
  "params": [
    { "key": "amount", "type": "float", "default": 1, "min": 0, "max": 1 },
    { "key": "ratio", "type": "float", "default": 0.35, "min": 0.1, "max": 0.8, "label": "inner picture size" },
    { "key": "arms", "type": "int", "default": 1, "min": 0, "max": 4, "label": "spiral arms (0: rings)" },
    { "key": "zoom", "type": "float", "default": 0.15, "min": -2, "max": 2, "integrate": true, "label": "zoom speed" },
    { "key": "spin", "type": "float", "default": 0, "min": -1, "max": 1, "integrate": true },
    { "key": "frame", "type": "float", "default": 0.3, "min": 0, "max": 1, "label": "frame between copies" },
    { "key": "center", "type": "vec2", "default": [0, 0], "min": -0.5, "max": 0.5 }
  ] }
*/
// Log-polar Droste: with z = log(r) + i angle, the picture repeats every `period` = log(1 / ratio)
// in log(r). Multiplying z by (1 - i q), q = arms * period / 2pi, makes one turn around the centre
// move exactly `arms` copies inwards, so the repeats join into a seamless spiral.
#include "vj.hlsli"

float4 main(VJ_PSIn i) : SV_Target {
    float4 pic = vj_sample(src, i.uv);
    float2 p = vj_centered(i.uv) - center;
    float r = max(length(p), 1e-5);
    float2 z = float2(log(r), atan2(p.y, p.x));
    float period = log(1.0 / ratio);
    float q = arms * period / VJ_TAU;
    float2 w = float2(z.x + q * z.y, z.y - q * z.x);
    float outer = log(0.5 * length(float2(vj_res.x / vj_res.y, 1.0))); // half the diagonal
    w.x -= zoom_phase * period;
    float k = frac((w.x - outer) / period);   // 0 at the inner edge of a copy, 1 at its outer edge
    float lr = outer - period + k * period;
    float ang = w.y + spin_phase * VJ_TAU;
    float2 sp = exp(lr) * float2(cos(ang), sin(ang));
    float4 o = vj_sample(src, vj_mirror(vj_uncentered(sp + center)));
    // a soft dark seam where one copy meets the next
    float seam = smoothstep(0.0, 0.06, k) * smoothstep(0.0, 0.06, 1.0 - k);
    o.rgb *= lerp(1.0, seam, frame);
    return lerp(pic, o, amount);
}
