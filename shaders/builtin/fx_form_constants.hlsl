/*@vjjjj
{ "type": "vjjjj.fx.form_constants", "name": "Form Constants", "category": "Psychedelic",
  "description": "The geometry of hallucinations: honeycombs, lattices, spirals, tunnels and cobwebs that breathe over the picture and bend it",
  "tags": ["hallucination", "form constants", "honeycomb", "lattice", "spiral", "tunnel", "cobweb", "geometry", "psychedelic", "drug movie", "trip"],
  "inputs": ["src"], "identity": { "amount": 0 },
  "params": [
    { "key": "amount", "type": "float", "default": 0.85, "min": 0, "max": 1 },
    { "key": "pattern", "type": "enum", "options": ["Honeycomb", "Lattice", "Spiral", "Tunnel", "Cobweb", "Checker (conformal)", "Cycle on the beat"], "default": 0 },
    { "key": "scale", "type": "float", "default": 8, "min": 2, "max": 40 },
    { "key": "speed", "type": "float", "default": 0.15, "min": -2, "max": 2, "integrate": true },
    { "key": "breathe", "type": "float", "default": 0.35, "min": 0, "max": 1 },
    { "key": "line_width", "type": "float", "default": 0.12, "min": 0.02, "max": 0.5 },
    { "key": "where", "type": "enum", "options": ["Everywhere", "Dark areas", "Flat areas", "Bright areas"], "default": 0, "label": "appears in" },
    { "key": "bend", "type": "float", "default": 0.25, "min": 0, "max": 1, "label": "bend the picture" },
    { "key": "hue", "type": "float", "default": 0.8, "min": 0, "max": 1 },
    { "key": "rainbow", "type": "float", "default": 0.5, "min": 0, "max": 1, "label": "rainbow cycling" },
    { "key": "glow", "type": "float", "default": 0.5, "min": 0, "max": 1 },
    { "key": "center", "type": "vec2", "default": [0, 0], "min": -0.5, "max": 0.5 }
  ] }
*/
#include "vj.hlsli"

// Distance to the nearest edge of a hexagon cell (0 on the edge, ~0.5 in the middle).
float fc_hex(float2 q) {
    const float2 k = float2(1.0, 1.7320508);
    float2 a = fmod(abs(q), k) - k * 0.5;
    float2 b = fmod(abs(q - k * 0.5), k) - k * 0.5;
    float2 h = dot(a, a) < dot(b, b) ? a : b;
    h = abs(h);
    return 0.5 - max(dot(h, normalize(k)), h.x);
}

// The pattern as "distance to a line" (0 on a line) and a band index for colouring.
float2 fc_field(int kind, float2 p, float t) {
    float r = max(length(p), 1e-4);
    float a = atan2(p.y, p.x);
    float lr = log(r);
    if (kind == 0) {
        float2 q = vj_rot(p, t * 0.3) * scale;
        return float2(fc_hex(q), floor(q.x) + floor(q.y));
    }
    if (kind == 1) {
        float2 q = vj_rot(p, 0.4 + t * 0.2) * scale;
        float2 f = abs(frac(q) - 0.5);
        return float2(0.5 - max(f.x, f.y), floor(q.x) + floor(q.y) * 3.0);
    }
    if (kind == 2) {
        float v = a / VJ_TAU * 4.0 + lr * scale * 0.35 - t * 2.0;
        return float2(abs(frac(v) - 0.5), floor(v));
    }
    if (kind == 3) {
        float v = lr * scale * 0.3 - t * 3.0;
        float spokes = abs(frac(a / VJ_TAU * scale * 1.5) - 0.5);
        return float2(min(abs(frac(v) - 0.5), spokes * 0.8), floor(v));
    }
    if (kind == 4) {
        float n = max(round(scale * 0.75), 3.0);
        float seg = VJ_TAU / n;
        float aa = fmod(a + VJ_TAU + t * 0.2, seg) - seg * 0.5;
        float poly = r * cos(aa) / cos(seg * 0.5); // rings bent into polygons like a web
        float v = log(max(poly, 1e-4)) * scale * 0.35 - t * 1.5;
        float spoke = abs(aa) * r * scale * 0.6;
        return float2(min(abs(frac(v) - 0.5), spoke), floor(v));
    }
    float2 c = float2(lr * scale * 0.25 - t, a / VJ_TAU * scale * 1.5 + t * 0.5);
    float2 f = abs(frac(c) - 0.5);
    float chk = fmod(floor(c.x) + floor(c.y) + 1000.0, 2.0);
    return float2(min(f.x, f.y), chk);
}

float4 main(VJ_PSIn i) : SV_Target {
    float4 pic = vj_sample(src, i.uv);
    float t = speed_phase;
    int kind = pattern;
    if (pattern == 6) kind = int(fmod(floor(vj_time.z / 4.0), 6.0)); // a new form every bar
    // breathing: the whole pattern swells and shrinks slowly
    float2 p = vj_centered(i.uv) - center;
    float br = 1.0 + breathe * 0.18 * sin(vj_time.x * 0.9) + breathe * 0.06 * sin(vj_time.x * 2.3 + 1.0);
    p /= br;
    float2 f = fc_field(kind, p, t);
    float px = fwidth(f.x) + 1e-4;
    float lines = 1.0 - smoothstep(line_width * 0.5 - px, line_width * 0.5 + px, f.x);
    float halo = exp(-f.x / max(line_width, 0.01) * 2.0) * glow;
    // where the forms appear
    float l = vj_luma(pic.rgb);
    float mask = 1.0;
    if (where == 1) mask = 1.0 - smoothstep(0.05, 0.55, l);
    else if (where == 3) mask = smoothstep(0.35, 0.9, l);
    else if (where == 2) {
        float2 d = vj_res.zw * 2.0;
        float e = abs(vj_luma(vj_sample(src, i.uv + float2(d.x, 0)).rgb) - vj_luma(vj_sample(src, i.uv - float2(d.x, 0)).rgb)) +
                  abs(vj_luma(vj_sample(src, i.uv + float2(0, d.y)).rgb) - vj_luma(vj_sample(src, i.uv - float2(0, d.y)).rgb));
        mask = 1.0 - smoothstep(0.02, 0.2, e);
    }
    // the picture bends along the pattern, as if the lines were ridges under the surface
    float2 dir = normalize(float2(ddx(f.x), ddy(f.x)) + 1e-6);
    float2 uv = i.uv + dir * (0.5 - f.x) * bend * 0.012 * mask;
    float4 bent = vj_sample(src, uv);
    float3 col = vj_palette(hue + f.y * 0.07 * rainbow + t * 0.1 * rainbow, float3(0.55, 0.5, 0.55), float3(0.45, 0.5, 0.45), float3(1, 1, 1), float3(0.0, 0.33, 0.67));
    float glow_mask = saturate(lines + halo) * mask;
    // lines glow on top; the picture dims a little under them so they read on bright images too
    float3 o = bent.rgb * (1.0 - 0.45 * saturate(lines) * mask) + col * glow_mask * 1.4;
    return float4(lerp(pic.rgb, o, amount), lerp(pic.a, max(bent.a, glow_mask), amount));
}
