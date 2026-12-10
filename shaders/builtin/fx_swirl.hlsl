/*@vjjjj
{ "type": "vjjjj.fx.swirl", "name": "Swirl / Wave", "category": "Psychedelic",
  "description": "Swirl around a centre, sine waves or ripples",
  "tags": ["swirl", "wave", "ripple", "warp", "psychedelic"],
  "inputs": ["src"], "identity": { "amount": 0 },
  "params": [
    { "key": "mode", "type": "enum", "options": ["Swirl", "Wave", "Ripple"], "default": 0 },
    { "key": "amount", "type": "float", "default": 1.5, "min": -4, "max": 4 },
    { "key": "radius", "type": "float", "default": 0.5, "min": 0.05, "max": 2 },
    { "key": "frequency", "type": "float", "default": 8, "min": 0.5, "max": 60 },
    { "key": "speed", "type": "float", "default": 0.5, "min": -4, "max": 4, "integrate": true },
    { "key": "center", "type": "vec2", "default": [0, 0], "min": -0.5, "max": 0.5 }
  ] }
*/
#include "vj.hlsli"

float4 main(VJ_PSIn i) : SV_Target {
    float2 p = vj_centered(i.uv) - center;
    float r = length(p);
    if (mode == 0) {
        float k = saturate(1.0 - r / radius);
        p = vj_rot(p, amount * k * k * VJ_PI + sin(speed_phase * VJ_TAU) * amount * 0.2 * k);
    } else if (mode == 1) {
        p += float2(sin(p.y * frequency + speed_phase * VJ_TAU), sin(p.x * frequency * 0.8 + speed_phase * VJ_TAU * 1.3)) * amount * 0.03;
    } else {
        float w = sin(r * frequency * 4.0 - speed_phase * VJ_TAU) * exp(-r / radius);
        p += (r > 1e-5 ? p / r : 0) * w * amount * 0.03;
    }
    return vj_sample(src, vj_mirror(vj_uncentered(p + center)));
}
