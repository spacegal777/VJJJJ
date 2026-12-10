/*@vjjjj
{ "type": "vjjjj.fx.stutter", "name": "Stutter / Freeze", "category": "Time", "feedback": true,
  "description": "Freeze the frame, stutter on a beat division, or skip frames (low frame rate look)",
  "tags": ["stutter", "freeze", "repeat", "skip", "breakcore", "time"],
  "inputs": ["src"],
  "params": [
    { "key": "mode", "type": "enum", "options": ["Freeze", "Stutter", "Skip"], "default": 1, "random": false },
    { "key": "hold", "type": "float", "default": 0, "min": 0, "max": 1, "label": "freeze (> 0.5)" },
    { "key": "division", "type": "float", "default": 0.25, "min": 0.03125, "max": 4, "label": "stutter (beats)" },
    { "key": "gate", "type": "float", "default": 0.5, "min": 0, "max": 1, "label": "held part" },
    { "key": "skip", "type": "int", "default": 4, "min": 1, "max": 30, "label": "keep 1 of N frames" },
    { "key": "amount", "type": "float", "default": 1, "min": 0, "max": 1 }
  ] }
*/
float4 main(VJ_PSIn i) : SV_Target {
    float4 cur = vj_sample(src, i.uv);
    float4 prev = vj_sample(vj_prev, i.uv);
    bool held;
    if (mode == 0) held = hold > 0.5;
    else if (mode == 1) held = frac(vj_time.z / max(division, 1e-3)) > (1.0 - gate) || hold > 0.5;
    else held = (uint(vj_misc.y) % uint(max(skip, 1))) != 0 || hold > 0.5;
    if (prev.a <= 0.0 && all(prev.rgb <= 0.0)) held = false; // nothing captured yet
    return held ? lerp(cur, prev, amount) : cur;
}
