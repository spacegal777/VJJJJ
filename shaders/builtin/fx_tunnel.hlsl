/*@vjjjj
{ "type": "vjjjj.fx.tunnel", "name": "Infinite Tunnel", "category": "3D Space",
  "description": "Fly through an endless tunnel whose walls show the input (round, square or hexagonal), with twist and fog",
  "tags": ["tunnel", "3d", "space", "warp", "psychedelic"],
  "inputs": ["src"],
  "params": [
    { "key": "speed", "type": "float", "default": 0.4, "min": -4, "max": 4, "integrate": true },
    { "key": "spin", "type": "float", "default": 0.05, "min": -2, "max": 2, "integrate": true },
    { "key": "shape", "type": "enum", "options": ["Round", "Square", "Hexagon"], "default": 0 },
    { "key": "twist", "type": "float", "default": 0.3, "min": -4, "max": 4 },
    { "key": "repeat", "type": "float", "default": 2, "min": 1, "max": 12, "label": "around" },
    { "key": "depth_scale", "type": "float", "default": 1, "min": 0.1, "max": 8, "label": "texture depth" },
    { "key": "fog", "type": "float", "default": 0.6, "min": 0, "max": 1 },
    { "key": "center", "type": "vec2", "default": [0, 0], "min": -0.5, "max": 0.5 },
    { "key": "wobble", "type": "float", "default": 0.1, "min": 0, "max": 1 }
  ] }
*/
#include "vj.hlsli"

float4 main(VJ_PSIn i) : SV_Target {
    float2 p = vj_centered(i.uv) - center;
    p += float2(sin(vj_time.x * 0.7), cos(vj_time.x * 0.53)) * wobble * 0.08;
    float r;
    if (shape == 0) r = length(p);
    else if (shape == 1) r = max(abs(p.x), abs(p.y));
    else { float2 q = abs(p); r = max(q.x * 0.866 + q.y * 0.5, q.y); }
    r = max(r, 1e-3);
    float depth = 0.25 / r;                          // distance along the tunnel
    float ang = atan2(p.y, p.x) / VJ_TAU + spin_phase + twist * depth * 0.1;
    float2 uv = float2(ang * repeat, depth * depth_scale + speed_phase);
    float4 c = vj_sample(src, vj_mirror(uv));
    float shade = lerp(1.0, saturate(r * 3.0), fog);  // far = dark
    return c * shade;
}
