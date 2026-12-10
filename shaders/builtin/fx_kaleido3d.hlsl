/*@vjjjj
{ "type": "vjjjj.fx.kaleido3d", "name": "3D Kaleidoscope", "category": "3D Space",
  "description": "Kaleidoscopic planes stacked in depth: the camera flies through mirrored copies of the input",
  "tags": ["kaleidoscope", "3d", "mirror", "psychedelic", "space"],
  "inputs": ["src"],
  "params": [
    { "key": "segments", "type": "int", "default": 6, "min": 2, "max": 24 },
    { "key": "layers", "type": "int", "default": 6, "min": 1, "max": 12 },
    { "key": "spacing", "type": "float", "default": 1, "min": 0.2, "max": 4 },
    { "key": "speed", "type": "float", "default": 0.5, "min": -4, "max": 4, "integrate": true, "label": "fly speed" },
    { "key": "spin", "type": "float", "default": 0.05, "min": -2, "max": 2, "integrate": true },
    { "key": "tile", "type": "float", "default": 1.5, "min": 0.2, "max": 8 },
    { "key": "tilt", "type": "vec2", "default": [0.1, 0.05], "min": -1, "max": 1 },
    { "key": "fog", "type": "float", "default": 0.5, "min": 0, "max": 1 }
  ] }
*/
#include "vj.hlsli"

float2 fold(float2 p, float n) {
    float a = atan2(p.y, p.x), r = length(p);
    float seg = VJ_TAU / n;
    a = abs(fmod(abs(a), seg) - seg * 0.5);
    return float2(cos(a), sin(a)) * r;
}

float4 main(VJ_PSIn i) : SV_Target {
    float2 p = vj_centered(i.uv);
    float3 ro = float3(0, 0, 0);
    float3 rd = normalize(float3(p, 1.2));
    rd.yz = vj_rot(rd.yz, tilt.y * sin(vj_time.x * 0.3));
    rd.xz = vj_rot(rd.xz, tilt.x * cos(vj_time.x * 0.23));
    float travel = frac(speed_phase / spacing) * spacing;
    float4 acc = 0;
    float n = max(layers, 1);
    for (int k = 0; k < layers; ++k) {
        float z = spacing * (k + 1) - travel;          // planes move toward the camera
        float t = z / rd.z;
        float2 q = (ro + rd * t).xy;
        // each plane is a rotated, offset copy, so the layers read as separate sheets in depth
        float id = floor(speed_phase / spacing) + k;
        q = vj_rot(q, spin_phase * VJ_TAU + id * 0.7);
        q = fold(q, max(segments, 2)) + float2(vj_hash11(id) - 0.5, vj_hash11(id + 3.0) - 0.5) * 0.6;
        float4 c = vj_sample(src, vj_mirror(q / tile + 0.5));
        // fade in when a plane appears far away, out as it passes the camera, and with fog
        float life = saturate(z / (spacing * 0.5)) * saturate((spacing * n - z) / spacing);
        float f = exp(-z * fog * 0.5) * life;
        acc += c * f * (2.0 / n);                       // light-like, additive sheets
    }
    return float4(acc.rgb, saturate(acc.a));
}
