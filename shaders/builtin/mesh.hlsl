/*@vjjjj
{ "type": "vjjjj.3d.primitive", "name": "3D Primitive", "category": "3D", "pipeline": "mesh",
  "inputs": ["tex"],
  "params": [
    { "key": "shape", "type": "enum", "options": ["Sphere", "Torus", "Cube", "Plane", "Cylinder"], "default": 1 },
    { "key": "segments", "type": "int", "default": 64, "min": 4, "max": 256 },
    { "key": "grid", "type": "int", "default": 1, "min": 1, "max": 24 },
    { "key": "spacing", "type": "float", "default": 2.5, "min": 0.5, "max": 8 },
    { "key": "rotation", "type": "vec2", "default": [0.15, 0.1], "min": -1, "max": 1 },
    { "key": "spin", "type": "vec2", "default": [0.05, 0.11], "min": -1, "max": 1 },
    { "key": "scale", "type": "float", "default": 1, "min": 0.05, "max": 4 },
    { "key": "twist", "type": "float", "default": 0, "min": -4, "max": 4 },
    { "key": "displace", "type": "float", "default": 0, "min": 0, "max": 1 },
    { "key": "camera_distance", "type": "float", "default": 4, "min": 1, "max": 60 },
    { "key": "fov", "type": "float", "default": 50, "min": 10, "max": 120 },
    { "key": "color", "type": "color", "default": [0.9, 0.9, 1, 1] },
    { "key": "texture_mix", "type": "float", "default": 1, "min": 0, "max": 1 },
    { "key": "light_dir", "type": "vec2", "default": [0.3, 0.6], "min": -1, "max": 1 },
    { "key": "ambient", "type": "float", "default": 0.15, "min": 0, "max": 1 },
    { "key": "specular", "type": "float", "default": 0.5, "min": 0, "max": 2 },
    { "key": "wire", "type": "float", "default": 0, "min": 0, "max": 1 },
    { "key": "background", "type": "color", "default": [0, 0, 0, 0] }
  ] }
*/
// Procedural 3D primitives rendered with depth and lighting. Geometry is generated from
// SV_VertexID (segments x segments quads, 6 vertices each), so no mesh upload is needed;
// SV_InstanceID lays out grid x grid copies. The "tex" input is mapped with the surface UVs,
// so video and generated textures can be wrapped around 3D shapes.
struct VSOut {
    float4 pos : SV_Position;
    float3 normal : NORMAL;
    float3 world : POSITION;
    float2 uv : TEXCOORD0;
    float3 bary : TEXCOORD1;
};

float3x3 rot_xyz(float3 a) {
    float3 c = cos(a), s = sin(a);
    float3x3 rx = float3x3(1, 0, 0, 0, c.x, -s.x, 0, s.x, c.x);
    float3x3 ry = float3x3(c.y, 0, s.y, 0, 1, 0, -s.y, 0, c.y);
    float3x3 rz = float3x3(c.z, -s.z, 0, s.z, c.z, 0, 0, 0, 1);
    return mul(rz, mul(ry, rx));
}

// Surface point and normal for parameters (u, v) in [0, 1]^2.
void surface(float2 uv, out float3 p, out float3 n) {
    const float PI = 3.14159265;
    float u = uv.x * 2.0 * PI, v = uv.y;
    if (shape == 0) { // sphere
        float th = v * PI;
        n = float3(sin(th) * cos(u), cos(th), sin(th) * sin(u));
        p = n;
    } else if (shape == 1) { // torus
        float w = v * 2.0 * PI;
        float3 c = float3(cos(u), 0, sin(u));
        n = c * cos(w) + float3(0, sin(w), 0);
        p = c * 0.75 + n * 0.3;
    } else if (shape == 2) { // cube: 6 faces packed along u
        int face = min((int)(uv.x * 6.0), 5);
        float2 f = float2(frac(uv.x * 6.0), v) * 2.0 - 1.0;
        float3 axes[6] = { float3(1, 0, 0), float3(-1, 0, 0), float3(0, 1, 0), float3(0, -1, 0), float3(0, 0, 1), float3(0, 0, -1) };
        float3 nn = axes[face];
        float3 t = abs(nn.y) > 0.5 ? float3(1, 0, 0) : float3(0, 1, 0);
        float3 b = cross(nn, t);
        n = nn;
        p = (nn + t * f.x + b * f.y) * 0.7;
    } else if (shape == 3) { // plane
        n = float3(0, 1, 0);
        p = float3(uv.x * 2.0 - 1.0, 0, v * 2.0 - 1.0) * 1.2;
    } else { // cylinder
        n = float3(cos(u), 0, sin(u));
        p = n * 0.6 + float3(0, v * 2.0 - 1.0, 0);
    }
}

VSOut vs_main(uint vid : SV_VertexID, uint iid : SV_InstanceID) {
    static const float2 quad[6] = { float2(0, 0), float2(1, 0), float2(1, 1), float2(0, 0), float2(1, 1), float2(0, 1) };
    static const float3 barys[3] = { float3(1, 0, 0), float3(0, 1, 0), float3(0, 0, 1) };
    uint segs = (uint)segments;
    uint cell = vid / 6;
    float2 uv = (float2(cell % segs, cell / segs) + quad[vid % 6]) / segs;

    float3 p, n;
    surface(uv, p, n);
    // Twist around Y and audio displacement along the normal.
    float tw = twist * p.y;
    float2x2 r2 = float2x2(cos(tw), -sin(tw), sin(tw), cos(tw));
    p.xz = mul(r2, p.xz);
    n.xz = mul(r2, n.xz);
    p += n * displace * (vj_audio.x * 0.5 + 0.1 * sin(uv.x * 40.0 + vj_time.x * 3.0));

    uint g = (uint)grid;
    float2 cellpos = (float2(iid % g, iid / g) - (g - 1) * 0.5) * spacing;
    float3 angles = float3(rotation.x, rotation.y, 0) * 6.2831853 + float3(spin.x, spin.y, 0) * vj_time.x * 6.2831853
                  + float3(iid * 0.37, iid * 0.61, 0);
    float3x3 R = rot_xyz(angles);
    float3 world = mul(R, p * scale) + float3(cellpos.x, cellpos.y, 0);
    float3 wn = mul(R, n);

    float dist = camera_distance * max(1.0, g * spacing * 0.35);
    float3 view = world - float3(0, 0, -dist);
    float f = 1.0 / tan(radians(fov) * 0.5);
    float aspect = vj_res.x / vj_res.y;
    const float zn = 0.05, zf = 500.0;
    VSOut o;
    o.pos = float4(view.x * f / aspect, view.y * f, view.z * zf / (zf - zn) - zn * zf / (zf - zn), view.z);
    o.normal = wn;
    o.world = world;
    o.uv = float2(uv.x, 1.0 - uv.y);
    o.bary = barys[vid % 3];
    return o;
}

float4 ps_main(VSOut i, bool front : SV_IsFrontFace) : SV_Target {
    float3 n = normalize(i.normal) * (front ? 1.0 : -1.0);
    float3 l = normalize(float3(light_dir.x, light_dir.y, -0.6));
    float diff = saturate(dot(n, l));
    float3 h = normalize(l - normalize(i.world - float3(0, 0, -10)));
    float spec = pow(saturate(dot(n, h)), 32.0) * specular;
    float4 albedo = lerp(color, color * tex.SampleLevel(vj_wrap, i.uv, 0), texture_mix);
    float3 rgb = albedo.rgb * (ambient + diff * (1.0 - ambient)) + spec;
    if (wire > 0.0) {
        float e = min(i.bary.x, min(i.bary.y, i.bary.z));
        float line_w = fwidth(e) * 1.5;
        float edge = 1.0 - smoothstep(0.0, line_w, e);
        rgb = lerp(rgb, rgb * (1.0 - wire) + edge * wire * albedo.rgb * 2.0, wire);
        if (wire >= 0.999 && edge < 0.01) discard;
    }
    return float4(rgb * albedo.a, albedo.a);
}
