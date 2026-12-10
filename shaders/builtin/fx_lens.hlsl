/*@vjjjj
{ "type": "vjjjj.fx.lens", "name": "Lens / Camera", "category": "3D Space",
  "description": "Fisheye and spherical warp, perspective tilt, camera shake, roll and zoom",
  "tags": ["fisheye", "camera", "shake", "lens", "3d"],
  "inputs": ["src"],
  "params": [
    { "key": "distortion", "type": "float", "default": 0.3, "min": -1, "max": 2, "label": "fisheye" },
    { "key": "spherical", "type": "bool", "default": false },
    { "key": "tilt_x", "type": "float", "default": 0, "min": -1, "max": 1 },
    { "key": "tilt_y", "type": "float", "default": 0, "min": -1, "max": 1 },
    { "key": "shake", "type": "float", "default": 0, "min": 0, "max": 1 },
    { "key": "shake_beat", "type": "bool", "default": true, "label": "shake on beat" },
    { "key": "roll", "type": "float", "default": 0, "min": -0.5, "max": 0.5 },
    { "key": "roll_speed", "type": "float", "default": 0, "min": -2, "max": 2, "integrate": true },
    { "key": "zoom", "type": "float", "default": 1, "min": 0.25, "max": 4 },
    { "key": "seed", "type": "float", "default": 0, "min": 0, "max": 100, "random": false }
  ] }
*/
#include "vj.hlsli"

float4 main(VJ_PSIn i) : SV_Target {
    float2 p = vj_centered(i.uv);
    // camera shake: smooth noise, kicked on every beat when shake_beat is set
    float kick = shake_beat ? exp(-frac(vj_time.z) * 6.0) : 1.0;
    float2 sh = float2(vj_vnoise(float2(vj_time.x * 9.0, seed)), vj_vnoise(float2(seed + 7.0, vj_time.x * 9.0))) - 0.5;
    p += sh * shake * 0.12 * kick;
    p = vj_rot(p, (roll + roll_speed_phase) * VJ_TAU + (sh.x * shake * 0.2 * kick));
    p /= max(zoom, 1e-3);
    // perspective tilt: project onto a tilted plane
    float w = 1.0 + p.x * tilt_x + p.y * tilt_y;
    p /= max(w, 0.05);
    float r = length(p);
    if (spherical) {
        float k = saturate(r / 0.75);
        p = r > 1e-5 ? p / r * asin(min(k, 1.0)) * 0.75 * (2.0 / VJ_PI) * (1.0 + distortion) : p;
    } else {
        p *= 1.0 + distortion * r * r;
    }
    float2 uv = vj_uncentered(p);
    if (any(uv < 0.0) || any(uv > 1.0)) return 0;
    return vj_sample(src, uv);
}
