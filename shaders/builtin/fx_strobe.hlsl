/*@vjjjj
{ "type": "vjjjj.fx.strobe", "name": "Strobe", "category": "Flash", "flash": true,
  "description": "Square-wave strobe, beat-synced or free, with duty cycle and random skips",
  "tags": ["strobe", "flash", "beat"],
  "inputs": ["src"], "identity": { "mix": 0 },
  "params": [
    { "key": "mode", "type": "enum", "options": ["Colour", "Black", "Invert", "Source only"], "default": 0, "random": false },
    { "key": "sync", "type": "bool", "default": true, "random": false },
    { "key": "division", "type": "float", "default": 0.5, "min": 0.0625, "max": 4, "label": "cycle (beats)" },
    { "key": "rate", "type": "float", "default": 8, "min": 0.5, "max": 30, "label": "rate (Hz)" },
    { "key": "duty", "type": "float", "default": 0.5, "min": 0.05, "max": 0.95 },
    { "key": "probability", "type": "float", "default": 1, "min": 0, "max": 1 },
    { "key": "color", "type": "color", "default": [1, 1, 1, 1] },
    { "key": "mix", "type": "float", "default": 1, "min": 0, "max": 1 },
    { "key": "max_rate", "type": "float", "default": 0, "min": 0, "max": 30, "label": "max rate (Hz, 0 = off)", "random": false }
  ] }
*/
#include "vj.hlsli"

float4 main(VJ_PSIn i) : SV_Target {
    float4 c = vj_sample(src, i.uv);
    float bps = max(vj_time.w, 1.0) / 60.0;
    float hz = sync ? bps / max(division, 1e-3) : rate;
    if (max_rate > 0.0) hz = min(hz, max_rate);
    float t = sync ? vj_time.z * (hz / bps) : vj_time.x * hz;
    float n = floor(t);
    bool on = frac(t) < duty && vj_hash11(n * 3.7) < probability;
    if (!on) return mode == 3 ? c * (1.0 - mix) : c;
    float4 o = c;
    if (mode == 0) o = float4(color.rgb * color.a, color.a);
    else if (mode == 1) o = 0;
    else if (mode == 2) o = float4(c.a - c.rgb, c.a);
    return lerp(c, o, mix);
}
