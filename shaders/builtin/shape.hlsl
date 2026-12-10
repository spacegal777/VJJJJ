/*@vjjjj
{ "type": "vjjjj.gen.shape", "name": "Shape", "category": "Generator",
  "params": [
    { "key": "shape", "type": "enum", "options": ["Circle", "Rectangle", "Ring", "Polygon", "Star"], "default": 0 },
    { "key": "size", "type": "float", "default": 0.3, "min": 0, "max": 1.5 },
    { "key": "position", "type": "vec2", "default": [0, 0], "min": -1, "max": 1 },
    { "key": "rotation", "type": "float", "default": 0, "min": -1, "max": 1 },
    { "key": "spin", "label": "spin (turns/s)", "type": "float", "default": 0, "min": -2, "max": 2, "integrate": true },
    { "key": "beat_sync", "label": "spin per beat", "type": "bool", "default": false },
    { "key": "sides", "type": "int", "default": 5, "min": 3, "max": 12 },
    { "key": "thickness", "type": "float", "default": 0.05, "min": 0.001, "max": 0.5 },
    { "key": "softness", "type": "float", "default": 0.005, "min": 0, "max": 0.3 },
    { "key": "color", "type": "color", "default": [1, 1, 1, 1] },
    { "key": "background", "type": "color", "default": [0, 0, 0, 0] }
  ] }
*/
float sd_polygon(float2 p, float r, int n) {
    float a = atan2(p.x, p.y) + 3.14159265;
    float seg = 6.2831853 / n;
    return cos(floor(0.5 + a / seg) * seg - a) * length(p) - r * cos(seg * 0.5);
}

float4 main(VJ_PSIn i) : SV_Target {
    float2 p = i.uv * 2.0 - 1.0;
    p.x *= vj_res.x / vj_res.y;
    p -= position * float2(vj_res.x / vj_res.y, -1.0);
    float a = (rotation + (beat_sync ? spin_beat_phase : spin_phase)) * 6.2831853;
    p = float2(cos(a) * p.x - sin(a) * p.y, sin(a) * p.x + cos(a) * p.y);

    float d;
    if (shape == 0) d = length(p) - size;
    else if (shape == 1) { float2 q = abs(p) - size; d = length(max(q, 0.0)) + min(max(q.x, q.y), 0.0); }
    else if (shape == 2) d = abs(length(p) - size) - thickness;
    else if (shape == 3) d = sd_polygon(p, size, sides);
    else {
        // star: modulate the radius by angle
        float ang = atan2(p.y, p.x);
        float k = cos(ang * sides) * 0.5 + 0.5;
        d = length(p) - size * lerp(0.5, 1.0, k);
    }
    float aa = max(softness, fwidth(d));
    float m = 1.0 - smoothstep(-aa, aa, d);
    return lerp(background, color, m);
}
