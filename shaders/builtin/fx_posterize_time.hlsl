/*@vjjjj
{ "type": "vjjjj.fx.posterize_time", "name": "Posterize Time", "category": "Time", "feedback": true,
  "description": "Plays the input at a lower frame rate (like After Effects' Posterize Time): each new picture is held until the next step, in frames per second or in beats",
  "tags": ["posterize time", "frame rate", "fps", "choppy", "stop motion", "hold", "after effects", "time"],
  "inputs": ["src"], "identity": { "amount": 0 },
  "params": [
    { "key": "rate", "type": "enum", "options": ["Frames per second", "Beat division"], "default": 0, "random": false },
    { "key": "fps", "type": "float", "default": 12, "min": 1, "max": 60, "label": "frame rate (fps)" },
    { "key": "division", "type": "float", "default": 0.25, "min": 0.03125, "max": 4, "label": "step (beats)" },
    { "key": "amount", "type": "float", "default": 1, "min": 0, "max": 1 }
  ] }
*/
#include "vj.hlsli"

// A new picture is taken when engine time (or beat time) crosses a step boundary during this
// frame; otherwise the last output (vj_prev) is held. Uses engine time only (offline-render safe).
float4 main(VJ_PSIn i) : SV_Target {
    float4 cur = vj_sample(src, i.uv);
    float4 prev = vj_sample(vj_prev, i.uv);
    const float dt = vj_time.y;
    bool take;
    if (rate == 0) {
        const float t = vj_time.x;
        take = floor(t * fps) != floor((t - dt) * fps);
    } else {
        const float step_beats = max(division, 1e-3);
        const float b = vj_time.z;
        const float db = dt * vj_time.w / 60.0;
        take = floor(b / step_beats) != floor((b - db) / step_beats);
    }
    if (prev.a <= 0.0 && all(prev.rgb <= 0.0)) take = true; // nothing captured yet
    return lerp(cur, take ? cur : prev, amount);
}
