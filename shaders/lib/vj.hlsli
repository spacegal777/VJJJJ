// Shared helpers for VJJJJ shaders: #include "vj.hlsli" (FX_LIBRARY.md §5).
// Every name starts with vj_ so it cannot collide with parameter macros.

static const float VJ_PI = 3.14159265;
static const float VJ_TAU = 6.2831853;

// --- hashes (deterministic; seed with frame / beat / pixel, never with the wall clock) ---
float vj_hash11(float p) { p = frac(p * 0.1031); p *= p + 33.33; p *= p + p; return frac(p); }
float vj_hash12(float2 p) { float3 p3 = frac(float3(p.xyx) * 0.1031); p3 += dot(p3, p3.yzx + 33.33); return frac((p3.x + p3.y) * p3.z); }
float2 vj_hash22(float2 p) { float3 p3 = frac(float3(p.xyx) * float3(0.1031, 0.1030, 0.0973)); p3 += dot(p3, p3.yzx + 33.33); return frac((p3.xx + p3.yz) * p3.zy); }
float vj_hash13(float3 p3) { p3 = frac(p3 * 0.1031); p3 += dot(p3, p3.zyx + 31.32); return frac((p3.x + p3.y) * p3.z); }

// --- noise ---
float vj_vnoise(float2 p) {
    float2 i = floor(p), f = frac(p);
    float2 u = f * f * (3.0 - 2.0 * f);
    return lerp(lerp(vj_hash12(i), vj_hash12(i + float2(1, 0)), u.x), lerp(vj_hash12(i + float2(0, 1)), vj_hash12(i + float2(1, 1)), u.x), u.y);
}
float vj_fbm(float2 p, int octaves) {
    float v = 0.0, a = 0.5;
    for (int k = 0; k < octaves; ++k) { v += a * vj_vnoise(p); p = p * 2.03 + 17.1; a *= 0.5; }
    return v;
}
// Roughly Gaussian (sum of three uniforms), centred on 0.
float vj_gauss(float2 p) { return (vj_hash12(p) + vj_hash12(p + 19.19) + vj_hash12(p + 47.7)) / 1.5 - 1.0; }

// --- colour ---
float vj_luma(float3 c) { return dot(c, float3(0.2126, 0.7152, 0.0722)); }
float3 vj_hsv2rgb(float3 c) { float3 p = abs(frac(c.xxx + float3(1.0, 2.0 / 3.0, 1.0 / 3.0)) * 6.0 - 3.0); return c.z * lerp(1.0, saturate(p - 1.0), c.y); }
float3 vj_rgb2hsv(float3 c) {
    float4 K = float4(0.0, -1.0 / 3.0, 2.0 / 3.0, -1.0);
    float4 p = lerp(float4(c.bg, K.wz), float4(c.gb, K.xy), step(c.b, c.g));
    float4 q = lerp(float4(p.xyw, c.r), float4(c.r, p.yzx), step(p.x, c.r));
    float d = q.x - min(q.w, q.y);
    return float3(abs(q.z + (q.w - q.y) / (6.0 * d + 1e-10)), d / (q.x + 1e-10), q.x);
}
float3 vj_hue_rotate(float3 c, float turns) {
    float a = turns * VJ_TAU;
    float3 k = float3(0.57735, 0.57735, 0.57735);
    float ca = cos(a);
    return c * ca + cross(k, c) * sin(a) + k * dot(k, c) * (1.0 - ca);
}
// Cosine palette (Inigo Quilez): a + b * cos(2π (c t + d)).
float3 vj_palette(float t, float3 a, float3 b, float3 c, float3 d) { return a + b * cos(VJ_TAU * (c * t + d)); }

// --- geometry ---
float2 vj_rot(float2 p, float a) { float c = cos(a), s = sin(a); return float2(c * p.x - s * p.y, s * p.x + c * p.y); }
// Mirrored repeat into [0, 1]: no seams when a coordinate leaves the frame.
float2 vj_mirror(float2 uv) { return 1.0 - abs(1.0 - 2.0 * frac(uv * 0.5)) ; }
// Centred, aspect-corrected coordinates (x in [-aspect/2, aspect/2], y in [-0.5, 0.5]) and back.
float2 vj_centered(float2 uv) { return float2((uv.x - 0.5) * vj_res.x / vj_res.y, uv.y - 0.5); }
float2 vj_uncentered(float2 p) { return float2(p.x * vj_res.y / vj_res.x + 0.5, p.y + 0.5); }
// Pixel size in uv units.
float2 vj_px() { return vj_res.zw; }
