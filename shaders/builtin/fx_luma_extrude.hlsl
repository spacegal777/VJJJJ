/*@vjjjj
{ "type": "vjjjj.fx.luma_extrude", "name": "Luma Extrude", "category": "3D Space", "pipeline": "mesh",
  "description": "Real 3D: a grid mesh pushed out by the input's brightness, as a surface, wireframe or point cloud, with an orbiting camera",
  "tags": ["3d", "depth", "point cloud", "wireframe", "displacement"],
  "inputs": ["tex"],
  "params": [
    { "key": "segments", "type": "int", "default": 160, "min": 8, "max": 256, "label": "resolution" },
    { "key": "height", "type": "float", "default": 0.4, "min": -2, "max": 2 },
    { "key": "style", "type": "enum", "options": ["Surface", "Wireframe", "Points"], "default": 2 },
    { "key": "point_size", "type": "float", "default": 0.9, "min": 0.05, "max": 3 },
    { "key": "orbit", "type": "float", "default": 0.1, "min": -2, "max": 2, "integrate": true, "label": "sway speed" },
    { "key": "swing", "type": "float", "default": 0.25, "min": 0, "max": 1, "label": "sway (0..1 = 0..180°)" },
    { "key": "pitch", "type": "float", "default": 0.18, "min": -0.5, "max": 0.5 },
    { "key": "camera_distance", "type": "float", "default": 2.6, "min": 0.8, "max": 10 },
    { "key": "fov", "type": "float", "default": 50, "min": 10, "max": 120 },
    { "key": "audio", "type": "float", "default": 0, "min": 0, "max": 2, "label": "audio push" },
    { "key": "background", "type": "color", "default": [0, 0, 0, 1] }
  ] }
*/
#include "vj.hlsli"

struct VSOut {
    float4 pos : SV_Position;
    float2 uv : TEXCOORD0;
    float3 bary : TEXCOORD1;
    float2 local : TEXCOORD2;
};

VSOut vs_main(uint vid : SV_VertexID) {
    static const float2 quad[6] = { float2(0, 0), float2(1, 0), float2(1, 1), float2(0, 0), float2(1, 1), float2(0, 1) };
    static const float3 barys[3] = { float3(1, 0, 0), float3(0, 1, 0), float3(0, 0, 1) };
    uint segs = (uint)segments;
    uint cell = vid / 6;
    float2 corner = quad[vid % 6];
    float2 cellpos = float2(cell % segs, cell / segs);
    float2 uv;
    float2 local = corner * 2.0 - 1.0;
    if (style == 2) uv = (cellpos + 0.5) / segs;          // points: one sample per cell
    else uv = (cellpos + corner) / segs;
    float aspect = vj_res.x / vj_res.y;
    float4 t = tex.SampleLevel(vj_clamp, float2(uv.x, 1.0 - uv.y), 0);
    float l = vj_luma(t.rgb);
    float3 p = float3((uv.x - 0.5) * 2.0 * aspect, (uv.y - 0.5) * 2.0, -(l * height + l * vj_audio.x * audio * 0.5));
    if (style == 2) p.xy += local * point_size / segs * float2(aspect, 1.0);
    // orbit camera
    float yaw = sin(orbit_phase * VJ_TAU) * swing * VJ_PI * 0.5;
    p.xz = vj_rot(p.xz, yaw);
    p.yz = vj_rot(p.yz, pitch * VJ_PI);
    float3 view = p - float3(0, 0, -camera_distance);
    float f = 1.0 / tan(radians(fov) * 0.5);
    const float zn = 0.05, zf = 100.0;
    VSOut o;
    o.pos = float4(view.x * f / aspect, view.y * f, view.z * zf / (zf - zn) - zn * zf / (zf - zn), view.z);
    o.uv = float2(uv.x, 1.0 - uv.y);
    o.bary = barys[vid % 3];
    o.local = local;
    return o;
}

float4 ps_main(VSOut i) : SV_Target {
    float4 c = tex.SampleLevel(vj_clamp, i.uv, 0);
    if (style == 1) {
        float e = min(i.bary.x, min(i.bary.y, i.bary.z));
        float edge = 1.0 - smoothstep(0.0, fwidth(e) * 1.5, e);
        if (edge < 0.05) discard;
        return float4(c.rgb * edge * 1.4, edge);
    }
    if (style == 2) {
        float d = length(i.local);
        if (d > 1.0) discard;
        return float4(c.rgb * (1.3 - 0.5 * d * d), 1.0);
    }
    return float4(c.rgb, 1.0);
}
