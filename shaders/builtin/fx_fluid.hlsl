/*@vjjjj
{ "type": "vjjjj.fx.fluid", "name": "Fluid", "category": "Simulation", "state": true, "state_scale": 0.5,
  "description": "A swirling fluid: the picture is pushed around by currents, stirred by the pointer, the music and its own brightness",
  "tags": ["fluid", "liquid", "smoke", "ink", "swirl", "simulation", "pointer", "water"],
  "inputs": ["src"],
  "params": [
    { "key": "steps", "type": "float", "default": 2, "min": 0, "max": 8, "label": "speed (steps)", "random": false },
    { "key": "warp", "type": "float", "default": 0.4, "min": 0, "max": 2, "label": "picture warp" },
    { "key": "turbulence", "type": "float", "default": 0.3, "min": 0, "max": 2 },
    { "key": "scale", "type": "float", "default": 3, "min": 0.5, "max": 12, "label": "eddy size" },
    { "key": "image_force", "type": "float", "default": 0.3, "min": 0, "max": 2, "label": "picture pushes" },
    { "key": "audio", "type": "float", "default": 0.5, "min": 0, "max": 3, "label": "audio stir" },
    { "key": "curl", "type": "float", "default": 0.3, "min": 0, "max": 1, "label": "vorticity" },
    { "key": "viscosity", "type": "float", "default": 0.02, "min": 0, "max": 0.3 },
    { "key": "origin", "type": "vec2", "default": [0.5, 0.5], "min": 0, "max": 1, "label": "origin (pointer)" },
    { "key": "inject", "type": "bool", "default": false, "label": "stir at origin" },
    { "key": "brush", "type": "float", "default": 0.06, "min": 0.01, "max": 0.3 },
    { "key": "dye", "type": "float", "default": 0.4, "min": 0, "max": 1, "label": "dye" },
    { "key": "dye_fade", "type": "float", "default": 0.01, "min": 0, "max": 0.1 },
    { "key": "hue", "type": "float", "default": 0.6, "min": 0, "max": 1 },
    { "key": "clear", "type": "bool", "default": false, "random": false }
  ] }
*/
// Simulation state (ADR-046): xy = velocity in state pixels per step, z = pressure, w = dye.
// One Jacobi pressure iteration per step keeps the flow close to divergence-free.
#include "vj.hlsli"

float4 fl_load(int2 p, int2 size) { return vj_prev.Load(int3(clamp(p, int2(0, 0), size - 1), 0)); }

float4 fl_step(float2 uv, int2 p) {
    if (clear) return 0;
    int2 size = int2(vj_res.xy);
    float4 s = fl_load(p, size);
    // advect velocity and dye backwards along the flow
    float4 a = vj_prev.SampleLevel(vj_clamp, uv - s.xy * vj_res.zw, 0);
    float4 l = fl_load(p - int2(1, 0), size), r = fl_load(p + int2(1, 0), size);
    float4 d = fl_load(p - int2(0, 1), size), u = fl_load(p + int2(0, 1), size);
    float2 vel = a.xy;
    // pressure: one Jacobi iteration on the divergence, then subtract its gradient
    float div = 0.5 * (r.x - l.x + u.y - d.y);
    float pr = (l.z + r.z + u.z + d.z - div) * 0.25;
    vel -= 0.5 * float2(r.z - l.z, u.z - d.z);
    // vorticity confinement keeps small eddies alive
    float cl = (fl_load(p + int2(1, 0), size).y - fl_load(p - int2(1, 0), size).y) - (fl_load(p + int2(0, 1), size).x - fl_load(p - int2(0, 1), size).x);
    float cr = abs((fl_load(p + int2(2, 0), size).y - s.y) - (fl_load(p + int2(1, 1), size).x - fl_load(p + int2(1, -1), size).x));
    float cu = abs((fl_load(p + int2(1, 1), size).y - fl_load(p + int2(-1, 1), size).y) - (fl_load(p + int2(0, 2), size).x - s.x));
    float2 g = float2(cr - abs(cl), cu - abs(cl));
    if (dot(g, g) > 1e-8) vel += curl * 0.3 * normalize(g) * float2(1, -1) * cl;
    // forces: turbulent noise (audio makes it stronger), the picture's brightness gradient, the pointer
    float t = vj_time.x * 0.15;
    float2 q = uv * scale;
    float2 n = float2(vj_vnoise(q + float2(t, 1.7)) - 0.5, vj_vnoise(q + float2(4.1, -t)) - 0.5);
    vel += n * turbulence * 0.08 * (1.0 + audio * (vj_audio.x * 2.0 + vj_audio.w));
    float2 pt = 1.0 / vj_res.xy * 4.0;
    float lx = vj_luma(vj_sample(src, uv + float2(pt.x, 0)).rgb) - vj_luma(vj_sample(src, uv - float2(pt.x, 0)).rgb);
    float ly = vj_luma(vj_sample(src, uv + float2(0, pt.y)).rgb) - vj_luma(vj_sample(src, uv - float2(0, pt.y)).rgb);
    vel += float2(lx, ly) * image_force * 0.5;
    float w = a.w * (1.0 - dye_fade);
    w += dye * 0.02 * vj_luma(vj_sample(src, uv).rgb);
    if (inject) {
        float aspect = vj_res.x / vj_res.y;
        float2 o = (uv - origin) * float2(aspect, 1);
        float k = exp(-dot(o, o) / max(brush * brush, 1e-6));
        // a swirl plus a gentle outward push, and dye where it is stirred
        vel += (float2(-o.y, o.x) * 30.0 + o * 8.0) * k * 0.15;
        w += k * 0.5;
    }
    vel *= 1.0 - viscosity * 0.2;
    vel = clamp(vel, -6.0, 6.0);
    return float4(vel, pr, saturate(w));
}

float4 main(VJ_PSIn i) : SV_Target {
    if (!vj_stage_display) return fl_step(i.uv, int2(i.pos.xy));
    float sw, sh;
    vj_prev.GetDimensions(sw, sh);
    float4 s = vj_sample(vj_prev, i.uv);
    float2 off = s.xy / float2(sw, sh) * warp * 6.0;
    float4 pic = vj_sample(src, i.uv - off);
    float3 ink = vj_palette(hue + s.w * 0.5 + length(s.xy) * 0.1, float3(0.5, 0.5, 0.5), float3(0.5, 0.5, 0.5), float3(1, 1, 1), float3(0.0, 0.33, 0.67));
    float k = saturate(s.w * 1.5) * dye;
    return float4(lerp(pic.rgb, ink, k), max(pic.a, k));
}
