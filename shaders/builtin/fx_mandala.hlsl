/*@vjjjj
{ "type": "vjjjj.fx.mandala", "name": "Mandala", "category": "Psychedelic",
  "description": "A flat kaleidoscope that folds the picture into itself again and again: rotating mandalas and fractal flowers that flow outwards",
  "tags": ["mandala", "kaleidoscope", "fractal", "fold", "symmetry", "flower", "sacred geometry", "psychedelic", "drug movie", "trip"],
  "inputs": ["src"], "identity": { "amount": 0 },
  "params": [
    { "key": "amount", "type": "float", "default": 1, "min": 0, "max": 1 },
    { "key": "segments", "type": "int", "default": 8, "min": 2, "max": 24 },
    { "key": "folds", "type": "int", "default": 2, "min": 0, "max": 6, "label": "fractal folds" },
    { "key": "fold_size", "type": "float", "default": 0.3, "min": 0.05, "max": 1, "label": "fold size" },
    { "key": "zoom", "type": "float", "default": 1, "min": 0.2, "max": 4 },
    { "key": "spin", "type": "float", "default": 0.04, "min": -1, "max": 1, "integrate": true },
    { "key": "fold_spin", "type": "float", "default": 0.03, "min": -1, "max": 1, "integrate": true, "label": "fold rotation" },
    { "key": "flow", "type": "float", "default": 0.05, "min": -1, "max": 1, "integrate": true, "label": "flow outwards" },
    { "key": "hue_shift", "type": "float", "default": 0, "min": 0, "max": 1, "label": "colour by ring" },
    { "key": "center", "type": "vec2", "default": [0, 0], "min": -0.5, "max": 0.5 }
  ] }
*/
#include "vj.hlsli"

float4 main(VJ_PSIn i) : SV_Target {
    float4 pic = vj_sample(src, i.uv);
    float2 p = vj_centered(i.uv) - center;
    p = vj_rot(p, spin_phase * VJ_TAU);
    // mirror into one wedge
    float seg = VJ_TAU / segments;
    float r = length(p);
    float a = atan2(p.y, p.x);
    a = abs(fmod(a + VJ_TAU * 8.0, seg) - seg * 0.5);
    p = r * float2(cos(a), sin(a));
    // fractal folds: fold, shift and turn, so the wedge repeats inside itself
    float ring = 0.0;
    [loop] for (int k = 0; k < folds; ++k) {
        p = abs(p) - fold_size * 0.5;
        p = vj_rot(p, fold_spin_phase * VJ_TAU + 0.6);
        ring += step(0.0, p.x);
    }
    float2 q = p / zoom;
    q.x += flow_phase; // the picture streams along the wedge
    float4 o = vj_sample(src, vj_mirror(vj_uncentered(q)));
    o.rgb = vj_hue_rotate(o.rgb, hue_shift * (ring * 0.17 + r * 0.6));
    return lerp(pic, o, amount);
}
