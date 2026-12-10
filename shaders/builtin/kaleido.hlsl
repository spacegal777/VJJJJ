/*@vjjjj
{ "type": "vjjjj.fx.kaleido", "name": "Kaleidoscope", "category": "Psychedelic", "tags": ["kaleidoscope", "mirror", "symmetry", "psychedelic"],
  "inputs": ["src"],
  "params": [
    { "key": "segments", "type": "int", "default": 6, "min": 1, "max": 24 },
    { "key": "rotation", "type": "float", "default": 0, "min": -1, "max": 1 },
    { "key": "spin", "label": "spin (turns/s)", "type": "float", "default": 0, "min": -2, "max": 2, "integrate": true },
    { "key": "beat_sync", "label": "spin per beat", "type": "bool", "default": false },
    { "key": "zoom_speed", "label": "zoom flow", "type": "float", "default": 0, "min": -2, "max": 2, "integrate": true },
    { "key": "zoom", "type": "float", "default": 1, "min": 0.1, "max": 4 },
    { "key": "center", "type": "vec2", "default": [0.5, 0.5], "min": 0, "max": 1 }
  ] }
*/
float4 main(VJ_PSIn i) : SV_Target {
    float aspect = vj_res.x / vj_res.y;
    float2 p = i.uv - 0.5;
    p.x *= aspect;
    float turns = rotation + (beat_sync ? spin_beat_phase : spin_phase);
    float r = length(p) / zoom;
    // zoom flow: the pattern streams outwards (or inwards); the wrap sampler keeps it seamless
    r += (beat_sync ? zoom_speed_beat_phase : zoom_speed_phase) * 0.25;
    float a = atan2(p.y, p.x) + turns * 6.2831853;
    float seg = 6.2831853 / max(segments, 1);
    a = abs(fmod(a + 100.0 * seg, seg) - seg * 0.5);
    float2 q = float2(cos(a), sin(a)) * r;
    q.x /= aspect;
    // mirrored repeat: outside 0..1 the image is reflected, so there is no seam when zoomed out or flowing
    float2 uv = q + center;
    uv = 1.0 - abs(1.0 - 2.0 * frac(uv * 0.5));
    return vj_sample(src, uv);
}
